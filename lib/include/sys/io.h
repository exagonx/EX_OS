/* =============================================================================
 * <sys/io.h> - the I/O ports, as glibc's (voce 173, FreeBASIC's INP/OUT)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ioperm(from, num, on) opens ports for this thread, iopl(3) all of them:
 * root only, as Linux (CAP_SYS_RAWIO). The kernel opens them in the TSS's
 * I/O bitmap (SYS_IOPERM 310), so `in` and `out` run with no system call;
 * a port not opened still faults. iopl gives ports only - no CLI/STI - as
 * Linux emulates it since 5.5. Kept across exec, given to fork's child.
 * Note glibc's argument order: outb(VALUE, PORT).
 * ============================================================================= */
#ifndef EXOS_SYS_IO_H
#define EXOS_SYS_IO_H

#ifdef __cplusplus
extern "C" {
#endif

int ioperm(unsigned long from, unsigned long num, int turn_on);
int iopl(int level);

static __inline__ unsigned char inb(unsigned short port)
{ unsigned char v; __asm__ __volatile__("inb %w1,%0" : "=a"(v) : "Nd"(port)); return v; }
static __inline__ unsigned short inw(unsigned short port)
{ unsigned short v; __asm__ __volatile__("inw %w1,%0" : "=a"(v) : "Nd"(port)); return v; }
static __inline__ unsigned int inl(unsigned short port)
{ unsigned int v; __asm__ __volatile__("inl %w1,%0" : "=a"(v) : "Nd"(port)); return v; }
static __inline__ void outb(unsigned char v, unsigned short port)
{ __asm__ __volatile__("outb %b0,%w1" : : "a"(v), "Nd"(port)); }
static __inline__ void outw(unsigned short v, unsigned short port)
{ __asm__ __volatile__("outw %w0,%w1" : : "a"(v), "Nd"(port)); }
static __inline__ void outl(unsigned int v, unsigned short port)
{ __asm__ __volatile__("outl %0,%w1" : : "a"(v), "Nd"(port)); }

/* the _p forms wait a little after, as glibc's (a write to port 0x80);
 * 0x80 needs ioperm too, as on Linux */
static __inline__ unsigned char inb_p(unsigned short port)
{ unsigned char v = inb(port); outb(0, 0x80); return v; }
static __inline__ unsigned short inw_p(unsigned short port)
{ unsigned short v = inw(port); outb(0, 0x80); return v; }
static __inline__ unsigned int inl_p(unsigned short port)
{ unsigned int v = inl(port); outb(0, 0x80); return v; }
static __inline__ void outb_p(unsigned char v, unsigned short port) { outb(v, port); outb(0, 0x80); }
static __inline__ void outw_p(unsigned short v, unsigned short port) { outw(v, port); outb(0, 0x80); }
static __inline__ void outl_p(unsigned int v, unsigned short port) { outl(v, port); outb(0, 0x80); }

static __inline__ void insb(unsigned short port, void *addr, unsigned long count)
{ __asm__ __volatile__("cld; rep; insb" : "+D"(addr), "+c"(count) : "d"(port) : "memory"); }
static __inline__ void insw(unsigned short port, void *addr, unsigned long count)
{ __asm__ __volatile__("cld; rep; insw" : "+D"(addr), "+c"(count) : "d"(port) : "memory"); }
static __inline__ void insl(unsigned short port, void *addr, unsigned long count)
{ __asm__ __volatile__("cld; rep; insl" : "+D"(addr), "+c"(count) : "d"(port) : "memory"); }
static __inline__ void outsb(unsigned short port, const void *addr, unsigned long count)
{ __asm__ __volatile__("cld; rep; outsb" : "+S"(addr), "+c"(count) : "d"(port)); }
static __inline__ void outsw(unsigned short port, const void *addr, unsigned long count)
{ __asm__ __volatile__("cld; rep; outsw" : "+S"(addr), "+c"(count) : "d"(port)); }
static __inline__ void outsl(unsigned short port, const void *addr, unsigned long count)
{ __asm__ __volatile__("cld; rep; outsl" : "+S"(addr), "+c"(count) : "d"(port)); }

#ifdef __cplusplus
}
#endif

#endif /* EXOS_SYS_IO_H */
