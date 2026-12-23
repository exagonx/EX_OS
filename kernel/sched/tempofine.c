/* =============================================================================
 * EX-OS -- kernel/sched/tempofine.c
 *
 * THE FINE TIMER (voce 179 J, listabug K8, kernel 0.409)
 *
 * Up to 0.408 every wait of the system ended on a beat of the PIT, 100 a
 * second: usleep(1000) slept 10 to 20 ms, a poll() of 5 ms the same, and a
 * POSIX timer of 50 ms fired after 44 because the beat already half gone was
 * counted whole. Shitty clock, shitty music.
 *
 * Now a deadline is an instant in MICROSECONDS (tempo_us: the ticks plus what
 * the TSC says of the current one, what CLOCK_MONOTONIC answers), and the
 * local APIC of the boot processor is loaded with ONE shot on the nearest one.
 *
 * ! THE PIT STAYS, AND IS THE RESERVE. The shot is armed only for a deadline
 * inside the current tick; the others are looked at when their tick comes. So
 * the shot is never longer than 10 ms, and if it does not come - no APIC, a
 * processor that stops it while asleep - the next beat wakes who is late: the
 * old precision, never a sleeper left behind.
 *
 * ! NEVER EARLY: at the shot the clock is read again; who is not due yet
 * stays, and the timer is armed on what is missing.
 *
 * The clock's interrupts all land on processor 0: a deadline taken on another
 * one is sent there with a message on the same vector (smp_fine_arma).
 * ============================================================================= */

#include "kernel.h"
#include "sched.h"
#include "tsc.h"
#include "tempofine.h"

#define TICK_US 10000u

static uint64_t g_ultimo;       /* the last answer of tempo_us: a floor */
static Process *g_lista;        /* who sleeps with a deadline in us */
static uint64_t g_prossimo;     /* the nearest of the list, 0 = none */
static uint64_t g_armato;       /* what the shot is loaded for, 0 = nothing */

/* =============================================================================
 * THE CLOCK, two ways to keep it
 *
 * ! COUNTING TICKS IS NOT KNOWING WHAT TIME IT IS. A tick says when somebody
 * listened to it, tens of us after it was born; and under a virtual machine on
 * a busy host the lost ones come back in a volley, ten of them in one ms.
 * The clock jumped with them, and an usleep of 10 ms ended after 1.1
 * (tools/prova_sonno.sh). A clock that runs because the kernel is being shot at.
 *
 * FREE: where the TSC counts at one speed whatever the processor does (it says
 * so itself, or a hypervisor answers for it) the TSC is the clock. The ticks
 * only pull it, gently, 500 parts per million at most, so that in the long run
 * it agrees with uptime. No tick can make it jump.
 *
 * ON THE TICKS: an old processor, whose TSC may slow down or stop with it. The
 * base goes on by one period a tick, and only a sixteenth of what the tick
 * says is believed; the TSC measures inside the tick.
 * ============================================================================= */
#define FRAZ          12        /* bits after the us in g_base */
#define TIRO_MAX      4096      /* us of distance the pull looks at: 488 ppm */
#define TIRO_FORZA    23        /* 2^23 us, 8 s, to close it */
#define FUORI_US      2000000   /* this far, the pull would take hours */
#define FINESTRA      1024u     /* ticks for a measure of the TSC's speed */
#define BATTITI_FUORI 5u        /* ON THE TICKS: lost, or gone mad: start again */

static int      g_libero = -1;  /* 1 FREE, 0 ON THE TICKS */
static uint64_t g_ciclo;        /* us per cycle, times 2^32 (tsc_us cuts to whole MHz) */
static uint64_t g_ciclo_ora;    /* the same, pulled */
static uint64_t g_base;         /* FREE: the time at g_tick_tsc, us << FRAZ */
static uint64_t g_battito;      /* the time at the last tick, us */
static uint64_t g_conto_da;     /* ticks before this are forgiven: see FUORI_US */

static uint64_t tick_us(void)
{
    return (((uint64_t)g_ticks_giri << 32) | g_ticks) * TICK_US;
}

/* The boot measured the TSC in 50 ms; a host that looked away made it wrong.
 * Two windows of ten seconds that agree with each other and not with it win. */
static void velocita(uint64_t ora)
{
    static uint64_t da_tsc, prima;
    static uint32_t n;
    uint64_t        k, d;

    if (n++ == 0) { da_tsc = ora; return; }
    if (n <= FINESTRA) return;
    d = (ora - da_tsc) >> 8;
    n = 1;
    da_tsc = ora;
    if (d == 0 || (d >> 32) != 0) return;
    k = tempo_dividi((uint64_t)FINESTRA * TICK_US << 24, (uint32_t)d, NULL);
    if ((k > g_ciclo ? k - g_ciclo : g_ciclo - k) > g_ciclo >> 10 &&
        (k > prima ? k - prima : prima - k) < k >> 11) {
        g_ciclo = k;
        klog(LOG_INFO, "TEMPO: velocita' del TSC corretta, l'avvio l'aveva misurata male");
    }
    prima = k;
}

static void battito_libero(uint64_t ora)
{
    int64_t fuori;

    if (ora > g_tick_tsc) g_base += ((ora - g_tick_tsc) * g_ciclo_ora) >> (32 - FRAZ);
    g_tick_tsc = ora;
    g_battito  = g_base >> FRAZ;
    velocita(ora);
    fuori = (int64_t)(tick_us() - g_conto_da - g_battito);
    if (fuori > FUORI_US) { g_base += (uint64_t)fuori << FRAZ; fuori = 0; }         /* the TSC slept */
    if (fuori < -FUORI_US) { g_conto_da -= (uint64_t)-fuori; fuori = 0; }           /* the ticks did */
    if (fuori > TIRO_MAX)  fuori = TIRO_MAX;
    if (fuori < -TIRO_MAX) fuori = -TIRO_MAX;
    g_ciclo_ora = (uint64_t)((int64_t)g_ciclo + (((int64_t)g_ciclo * fuori) >> TIRO_FORZA));
}

void tempo_battito(void)
{
    uint64_t ora, passo, attesa;

    if (!tsc_c_e()) { g_battito = tick_us(); return; }
    ora = tsc_leggi();
    if (g_libero < 0) {
        g_ciclo    = g_ciclo_ora = tempo_dividi((uint64_t)1000000u << 32, tsc_hz(), NULL);
        g_tick_tsc = ora;
        g_base     = tick_us() << FRAZ;
        g_battito  = tick_us();
        g_libero   = tsc_costante();
        return;
    }
    if (g_libero) { battito_libero(ora); return; }
    passo     = tsc_hz() / 100u;
    attesa    = g_tick_tsc + passo;
    if (ora >= attesa)
        g_tick_tsc = ora - attesa > passo * BATTITI_FUORI ? ora : attesa + ((ora - attesa) >> 4);
    else
        g_tick_tsc = attesa - ora > passo * BATTITI_FUORI ? ora : attesa - ((attesa - ora) >> 4);
    g_battito = tick_us();
}

uint64_t tempo_us(void)
{
    uintptr_t flag = read_eflags();
    uint64_t  t;

    interrupts_disable();
    if (g_libero > 0) {
        uint64_t ora = tsc_leggi();

        t = g_base;
        if (ora > g_tick_tsc) t += ((ora - g_tick_tsc) * g_ciclo_ora) >> (32 - FRAZ);
        t >>= FRAZ;
    } else {
        t = tick_us();
        if (g_libero == 0) {
            uint64_t ora = tsc_leggi(), base = g_tick_tsc;
            uint64_t max = (uint64_t)tsc_hz() / 100u * BATTITI_FUORI;

            /* past the tick too, if it is late: the TSC knows what time it is */
            if (ora > base) t += ((ora - base > max ? max : ora - base) * g_ciclo) >> 32;
        }
    }
    if (t < g_ultimo) t = g_ultimo;
    else              g_ultimo = t;
    if (flag & 0x200u) interrupts_enable();
    return t;
}

uint64_t tempo_fra(uint64_t us)
{
    uint64_t t;

    if (us > 0x3FFFFFFFFFFFFFFFull) us = 0x3FFFFFFFFFFFFFFFull;
    t = tempo_us() + us + (tsc_c_e() ? 0u : TICK_US);
    return t ? t : 1u;
}

uint64_t tempo_dividi(uint64_t n, uint32_t d, uint32_t *resto)
{
    uint32_t hi = (uint32_t)(n >> 32), lo = (uint32_t)n, r = hi % d;

    __asm__ ("divl %4" : "=a"(lo), "=d"(r) : "0"(lo), "1"(r), "rm"(d));
    if (resto) *resto = r;
    return ((uint64_t)(hi / d) << 32) | lo;
}

/* The shot on `scade`, if it falls before the next beat: that one looks by
 * itself. Interrupts off. */
static void arma(uint64_t scade)
{
    uint64_t ora, battito;

    if (scade == 0 || (g_armato != 0 && g_armato <= scade)) return;
    battito = g_battito + TICK_US;
    if (scade >= battito) return;
    ora      = tempo_us();
    g_armato = scade;
    smp_fine_arma(scade > ora ? (uint32_t)(scade - ora) : 1u);
}

void tempo_attende(Process *p)
{
    if (!p->fine_in) {
        p->fine_in   = 1;
        p->fine_prec = NULL;
        p->fine_succ = g_lista;
        if (g_lista != NULL) g_lista->fine_prec = p;
        g_lista = p;
    }
    if (g_prossimo == 0 || p->scade_us < g_prossimo) g_prossimo = p->scade_us;
    arma(p->scade_us);
}

/* g_prossimo may stay on a deadline nobody has any more: one look for
 * nothing, and it is right again. */
void tempo_togli(Process *p)
{
    p->scade_us = 0;
    if (!p->fine_in) return;
    if (p->fine_prec != NULL) p->fine_prec->fine_succ = p->fine_succ;
    else                      g_lista = p->fine_succ;
    if (p->fine_succ != NULL) p->fine_succ->fine_prec = p->fine_prec;
    p->fine_succ = p->fine_prec = NULL;
    p->fine_in   = 0;
}

void tempo_avvisa(uint64_t scade) { arma(scade); }

void tempo_guarda(void)
{
    uint64_t ora, t;

    if (sched_fermo()) return;  /* shutting down: nobody is woken any more */
    ora = tempo_us();
    g_armato = 0;               /* it fired, or a beat went by */
    if (g_prossimo != 0 && ora >= g_prossimo) {
        Process *p, *dopo;

        g_prossimo = 0;
        for (p = g_lista; p != NULL; p = dopo) {
            dopo = p->fine_succ;
            if (ora >= p->scade_us) {
                tempo_togli(p);
                sched_scaduto_locked(p);
            } else if (g_prossimo == 0 || p->scade_us < g_prossimo) {
                g_prossimo = p->scade_us;
            }
        }
    }
    t = segnali_allarmi_guarda(ora);        /* alarm() and the POSIX timers */
    arma(g_prossimo);
    arma(t);
}

int tempo_dormi(uint64_t fino)
{
    Process *io = proc_get_current();

    for (;;) {
        /* ! LOOKED AT WITH INTERRUPTS OFF, and off they stay into
         * sched_block: a kill in between would find nobody asleep. */
        interrupts_disable();
        if (tempo_us() >= fino)     { interrupts_enable(); return 0; }
        if (proc_da_interrompere()) { interrupts_enable(); return 1; }
        io->block_until = 0;
        io->scade_us    = fino;
        sched_block(PROC_BLOCKED);
    }
}
