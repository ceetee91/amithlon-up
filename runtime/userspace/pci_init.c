// SPDX-License-Identifier: GPL-2.0-only
/* Init stage /pciinit: PCI cards for AmigaOS drivers.
 *
 * Loads amithlon_pci, the module behind Amithlon's direct hardware access:
 * an Amiga driver finds a PCI card, programs it and takes its interrupt
 * itself (docs/ARCHITECTURE.md, section 3.8).
 *
 * This stage runs before the ones that load Linux drivers, because a card
 * can only have one master. A card named on the kernel command line with
 *
 *     amithlon_pci.claim=10ec:8029[,vendor:device...]
 *
 * is taken by the module right now, so the Linux driver that /soundinit or
 * /netinit loads later finds it in use and leaves it alone. Every option
 * that starts with "amithlon_pci." is handed to the module in this way.
 * Cards that are not named can still be used from the Amiga if no Linux
 * driver wants them.
 *
 * If the module cannot be loaded the boot goes on; amithlon_compat then
 * answers the emulator's PCI commands with "not implemented", as before.
 */
#include "sys.h"

#define PREFIX "amithlon_pci."

/* Copies the options meant for the module, without the prefix, from the
 * kernel command line into "out", separated by spaces.
 */
static void module_parameters(const char *line, char *out, unsigned long size)
{
    const unsigned long prefix = sizeof(PREFIX) - 1;
    unsigned long used = 0;

    while (*line) {
        const char *word = line;
        unsigned long length = 0, i;

        while (word[length] && word[length] != ' ' && word[length] != '\n') ++length;
        line = word + length;
        while (*line == ' ' || *line == '\n') ++line;
        if (length <= prefix) continue;
        for (i = 0; i < prefix && word[i] == PREFIX[i]; ++i) {}
        if (i < prefix || used + length - prefix + 2 > size) continue;
        if (used) out[used++] = ' ';
        for (i = prefix; i < length; ++i) out[used++] = word[i];
    }
    out[used] = 0;
}

int main(void)
{
    char line[2048] = "", parameters[256];
    long fd, length = 0, result;

    if (sys(__NR_mount, "proc", "/proc", "proc", 0, 0) == 0) {
        fd = sys(__NR_open, "/proc/cmdline", 0);
        if (fd >= 0) {
            length = sys(__NR_read, fd, line, sizeof(line) - 1);
            (void)sys(__NR_close, fd);
        }
        (void)sys(__NR_umount2, "/proc", 0);
    }
    line[length > 0 ? length : 0] = 0;
    module_parameters(line, parameters, sizeof(parameters));

    result = load_module("/amithlon_pci.ko", parameters);
    if (result)
        print("pciinit: could not load amithlon_pci.ko (error %ld); no PCI cards for the Amiga\n",
              -result);
    else if (parameters[0])
        print("pciinit: PCI access for Amiga drivers ready (%s)\n", parameters);
    else
        print("pciinit: PCI access for Amiga drivers ready\n");

    (void)execute("/soundinit");
    print("pciinit: could not start /soundinit\n");
    return 2;
}
