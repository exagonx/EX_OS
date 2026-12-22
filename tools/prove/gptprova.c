/* gptprova MOUNTPOINT ... - bootinstall() must refuse a GPT disk and a USB
 * stick BEFORE writing (voce 179 F). Volumes without /boot: nothing at risk. */
#include "libc.h"

int main(int argc, char **argv)
{
    BootInstallInfo info;
    int i;

    for (i = 1; i < argc; i++) {
        memset(&info, 0, sizeof(info));
        printf("GPTPROVA %s %d\n", argv[i], bootinstall(argv[i], &info));
    }
    return 0;
}
