/* The Amiberry stick's /supervisor: stands in for Amithlon's and starts
 * Amiberry instead of Amithlon's emulator. session gave it the 32-bit
 * personality, which a 64-bit program must not keep; /dev of the initramfs
 * has fixed nodes only, so a devtmpfs goes over it for /dev/dri, /dev/snd
 * and /dev/input. Amiberry's options come from /uae.args, one a line, and
 * from what the stick has:
 *
 *   amithlon/work.hdf     DH1:
 *   AMIGAXCHG             the stick's exchange partition, mounted here and
 *                         given to the Amiga as a directory, PC0:
 *   amithlon/cd.iso       CD0:, which UAE mounts itself
 *   /amiga-network        the address netinit asked for on the Amiga's
 *                         behalf: Linux takes it, and the Amiga's programs
 *                         use Linux's TCP/IP through UAE's bsdsocket.library
 *   amithlon.timezone=    the POSIX time zone line, as TZ: UAE gives the
 *                         Amiga local time */
#include <arpa/inet.h>
#include <net/if.h>
#include <net/route.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/personality.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <netinet/in.h>

static char *argv[96];
static int argc;

/* An option for Amiberry: "-s" and a setting made with printf's format. */
static void setting(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void setting(const char *format, ...)
{
    static char texts[16][320];
    static int used;
    va_list list;

    if (used == 16 || argc > 90)
        return;
    va_start(list, format);
    vsnprintf(texts[used], sizeof(texts[used]), format, list);
    va_end(list);
    argv[argc++] = "-s";
    argv[argc++] = texts[used++];
}

/* A value of the kernel command line, "" if it has none. */
static const char *boot_option(const char *name)
{
    static char line[4096];
    static char value[512];
    size_t length = strlen(name);
    char *at;
    FILE *f;

    if (!line[0] && (f = fopen("/proc/cmdline", "r"))) {
        if (!fgets(line + 1, sizeof(line) - 1, f))
            line[1] = 0;
        line[0] = ' ';
        line[strcspn(line, "\n")] = 0;
        fclose(f);
    }
    value[0] = 0;
    for (at = line; (at = strstr(at, name)); at += length)
        if (at[-1] == ' ' && at[length] == '=') {
            snprintf(value, sizeof(value), "%.*s", (int)strcspn(at + length + 1, " "), at + length + 1);
            break;
        }
    return value;
}

/* The Amiga's disk for @DISK@ in /uae.args: in QEMU's tests a disk whose
 * model is UAEDISK, on a stick amithlon/boot.hdf. */
static const char *amiga_disk(void)
{
    static char found[64] = "";

    if (found[0])
        return found;
    for (char c = 'a'; c <= 'h'; ++c) {
        char path[64], model[64] = "";
        FILE *f;
        snprintf(path, sizeof(path), "/sys/block/sd%c/device/model", c);
        f = fopen(path, "r");
        if (f) {
            if (fgets(model, sizeof(model), f) && !strncmp(model, "UAEDISK", 7))
                snprintf(found, sizeof(found), "/dev/sd%c", c);
            fclose(f);
        }
        if (found[0])
            break;
    }
    if (!found[0])
        snprintf(found, sizeof(found), "/medium/amithlon/boot.hdf");
    fprintf(stderr, "launcher: the Amiga's disk is %s\n", found);
    return found;
}

/* The stick's exchange partition: the one after the boot medium's, if its
 * FAT label is AMIGAXCHG. Mounted on /exchange, which the session
 * unmounts before it switches off (sys.h, machine_off); AmigaOS gets it as
 * a directory, PC0:, with long names and without FAT95. */
static void exchange(void)
{
    struct stat medium;
    char path[96], number[16] = "", sector[512];
    dev_t device;
    FILE *f;
    int fd;

    if (stat("/medium-device", &medium))
        return;
    device = makedev(major(medium.st_rdev), minor(medium.st_rdev) + 1);
    snprintf(path, sizeof(path), "/sys/dev/block/%u:%u/partition", major(device), minor(device));
    f = fopen(path, "r");
    if (!f)
        return;
    if (!fgets(number, sizeof(number), f))
        number[0] = 0;
    fclose(f);
    if (atoi(number) != 2 || mknod("/exchange-device", S_IFBLK | 0600, device))
        return;
    fd = open("/exchange-device", O_RDONLY | O_CLOEXEC);
    if (fd < 0 || read(fd, sector, sizeof(sector)) != sizeof(sector) || memcmp(sector + 0x47, "AMIGAXCHG", 9)) {
        if (fd >= 0)
            close(fd);
        return;
    }
    close(fd);
    mkdir("/exchange", 0755);
    if (mount("/exchange-device", "/exchange", "vfat", MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC,
              "utf8,shortname=mixed,flush")) {
        perror("launcher: the exchange partition");
        return;
    }
    fprintf(stderr, "launcher: the exchange partition is PC0:\n");
    setting("filesystem2=rw,PC0:AMIGAXCHG:/exchange,0");
}

/* Linux takes the address that netinit asked for on the Amiga's behalf
 * (/amiga-network), when it comes and whenever it changes: UAE's
 * bsdsocket.library is Linux's TCP/IP. A child that stays behind. */
static void network(void)
{
    char applied[16] = "";

    if (fork())
        return;
    for (;; sleep(2)) {
        char line[128], state[16] = "", value[6][16] = {"", "", "", "", "", ""};
        static const char *names[6] = {"netaddress", "netmask", "netgateway", "netdns1", "netdns2", "netdns3"};
        FILE *f = fopen("/amiga-network", "r");
        struct sockaddr_in *in;
        struct ifreq interface;
        struct rtentry route;
        int s;

        if (!f)
            continue;
        while (fgets(line, sizeof(line), f)) {
            char name[16], text[16];
            if (sscanf(line, "Set %15s %15s", name, text) != 2)
                continue;
            if (!strcmp(name, "netstate"))
                snprintf(state, sizeof(state), "%s", text);
            for (int i = 0; i < 6; ++i)
                if (!strcmp(name, names[i]) && strcmp(text, "none"))
                    snprintf(value[i], sizeof(value[i]), "%s", text);
        }
        fclose(f);
        if ((strcmp(state, "dhcp") && strcmp(state, "static")) || !value[0][0] || !strcmp(value[0], applied))
            continue;
        s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        memset(&interface, 0, sizeof(interface));
        strcpy(interface.ifr_name, "eth0");
        in = (struct sockaddr_in *)&interface.ifr_addr;
        in->sin_family = AF_INET;
        inet_pton(AF_INET, value[0], &in->sin_addr);
        if (ioctl(s, SIOCSIFADDR, &interface)) {
            perror("launcher: the network address");
            close(s);
            continue;
        }
        if (value[1][0]) {
            inet_pton(AF_INET, value[1], &in->sin_addr);
            (void)ioctl(s, SIOCSIFNETMASK, &interface);
        }
        if (!ioctl(s, SIOCGIFFLAGS, &interface)) {
            interface.ifr_flags |= IFF_UP | IFF_RUNNING;
            (void)ioctl(s, SIOCSIFFLAGS, &interface);
        }
        if (value[2][0]) {
            memset(&route, 0, sizeof(route));
            ((struct sockaddr_in *)&route.rt_dst)->sin_family = AF_INET;
            ((struct sockaddr_in *)&route.rt_genmask)->sin_family = AF_INET;
            in = (struct sockaddr_in *)&route.rt_gateway;
            in->sin_family = AF_INET;
            inet_pton(AF_INET, value[2], &in->sin_addr);
            route.rt_flags = RTF_UP | RTF_GATEWAY;
            route.rt_dev = "eth0";
            (void)ioctl(s, SIOCADDRT, &route);
        }
        close(s);
        f = fopen("/etc/resolv.conf.tmp", "w");
        if (f) {
            for (int i = 3; i < 6; ++i)
                if (value[i][0])
                    fprintf(f, "nameserver %s\n", value[i]);
            if (!fclose(f))
                rename("/etc/resolv.conf.tmp", "/etc/resolv.conf");
        }
        snprintf(applied, sizeof(applied), "%s", value[0]);
        fprintf(stderr, "launcher: Linux has the Amiga's address, %s, gateway %s, name server %s\n", value[0],
                value[2][0] ? value[2] : "none", value[3][0] ? value[3] : "none");
    }
}

int main(void)
{
    FILE *options;

    personality(PER_LINUX);
    {
        struct rlimit unlimited = {RLIM_INFINITY, RLIM_INFINITY};
        FILE *pattern = fopen("/proc/sys/kernel/core_pattern", "w");
        setrlimit(RLIMIT_CORE, &unlimited);
        if (pattern) {
            fputs("/medium/core.%e.%p", pattern);
            fclose(pattern);
        }
    }
    if (mount("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, 0))
        perror("launcher: devtmpfs on /dev");
    {
        /* evdev, for SDL's keyboard and mouse: /dev/input/event* */
        int module = open("/lib/modules/evdev.ko", O_RDONLY | O_CLOEXEC);
        if (module < 0 || syscall(SYS_finit_module, module, "", 0))
            perror("launcher: evdev");
        else
            fprintf(stderr, "launcher: evdev loaded\n");
    }
    {
        /* SDL takes a touchpad for a touch screen; amithlon_ps2 makes a
         * mouse of it ("Amithlon touchpad pointer"). cdinit mounts /sys
         * read-only. */
        int parameter;
        if (mount("sysfs", "/sys", "sysfs", MS_REMOUNT | MS_NOSUID | MS_NODEV | MS_NOEXEC, 0))
            perror("launcher: /sys writable");
        parameter = open("/sys/module/amithlon_ps2/parameters/pointer", O_WRONLY | O_CLOEXEC);
        if (parameter < 0 || write(parameter, "1", 1) != 1)
            perror("launcher: touchpad pointer");
        else
            fprintf(stderr, "launcher: touchpads move the touchpad pointer\n");
        if (parameter >= 0)
            close(parameter);
    }
    setenv("SDL_TOUCH_MOUSE_EVENTS", "0", 1);
    mkdir("/tmp", 01777);
    mount("tmpfs", "/tmp", "tmpfs", MS_NOSUID, "mode=1777");
    mkdir("/amiberry-home", 0755);
    setenv("HOME", "/amiberry-home", 1);
    setenv("SDL_VIDEO_DRIVER", "kmsdrm", 1);
    setenv("SDL_AUDIO_DRIVER", "alsa", 1);
    setenv("XDG_RUNTIME_DIR", "/tmp", 1);
    setenv("LD_LIBRARY_PATH", "/usr/lib", 1);
    setenv("LANG", "C.UTF-8", 1);
    setenv("LD_PRELOAD", "/usr/lib/libsegv.so", 1);
    if (boot_option("amithlon.timezone")[0])
        setenv("TZ", boot_option("amithlon.timezone"), 1);

    if (access("/usr/bin/gdb", X_OK) == 0) {
        argv[argc++] = "/usr/bin/gdb";
        argv[argc++] = "-batch";
        argv[argc++] = "-ex";
        argv[argc++] = "run";
        argv[argc++] = "-ex";
        argv[argc++] = "bt";
        argv[argc++] = "-ex";
        argv[argc++] = "info registers rip";
        argv[argc++] = "--args";
    }
    argv[argc++] = "/usr/bin/amiberry";
    argv[argc++] = "-G";
    argv[argc++] = "--log";
    /* Amiberry asks GitHub for a newer release at every start otherwise. */
    argv[argc++] = "-o";
    argv[argc++] = "update_check=0";
    /* Options like "-s a=b" cannot go on the kernel's command line. */
    options = fopen("/uae.args", "r");
    if (options) {
        static char lines[64][256];
        int n = 0;
        while (argc < 60 && n < 64 && fgets(lines[n], sizeof(lines[n]), options)) {
            char *at;
            lines[n][strcspn(lines[n], "\n")] = 0;
            at = strstr(lines[n], "@DISK@");
            if (at) {
                char rest[256];
                snprintf(rest, sizeof(rest), "%s", at + 6);
                snprintf(at, sizeof(lines[n]) - (size_t)(at - lines[n]), "%s%s", amiga_disk(), rest);
            }
            if (lines[n][0])
                argv[argc++] = lines[n];
            ++n;
        }
        fclose(options);
    }
    if (access("/medium/amithlon/work.hdf", R_OK) == 0)
        setting("hardfile2=rw,DH1:/medium/amithlon/work.hdf,0,0,0,512,0,,uae1");
    exchange();
    /* UAE mounts the CD itself as CD0:, with its own ISO 9660 reader:
     * AmigaOS's CDFileSystem found no disc in uaescsi.device. */
    if (access("/medium/amithlon/cd.iso", R_OK) == 0) {
        setting("scsi=true");
        setting("amiberry.map_cd_drives=true");
        setting("cdimage0=/medium/amithlon/cd.iso,image");
    }
    setting("bsdsocket_emu=true");
    network();
    argv[argc] = 0;
    fprintf(stderr, "launcher: starting");
    for (int i = 0; i < argc; ++i)
        fprintf(stderr, " %s", argv[i]);
    fprintf(stderr, "\n");
    execv(argv[0], argv);
    perror("launcher: execv");
    return 127;
}
