// SPDX-License-Identifier: GPL-2.0-only
/* /wifirig: a wireless network made of software, for the tests of the
 * wireless part (regress.py, "wifi"). It is in the test image only
 * (mkinitramfs.py --wifi-rig); /netinit runs it first when the kernel
 * command line has amithlon.wifi_rig=.
 *
 * No real wireless card can be given to a virtual machine. The kernel has
 * a stand-in, mac80211_hwsim: radios that exist only in software, hear
 * each other, and are otherwise what a real card's driver is to the layers
 * above it. Two are made:
 *
 *   wlan0    the machine's wireless card. Nothing here touches it; netinit
 *            finds it as it would find a real one.
 *   rig-ap   an access point: hostapd runs on it, with a network name, a
 *            passphrase and a kind of security from the command line.
 *
 * Behind a real access point there is a network with a DHCP server and a
 * router. Here that is the virtual machine's own network card (QEMU's
 * user-mode network): a bridge, rig-bridge, joins it to the access point,
 * so that what the wireless card sends reaches QEMU's DHCP server, gateway
 * and name server, and the Amiga can be tested end to end as on a cable.
 * The card is renamed rig-uplink; netinit takes no interface whose name
 * begins "rig-" for a card of the Amiga's, so the machine looks like a
 * laptop with a wireless card and no Ethernet socket.
 *
 * Kernel command line:
 *
 *   amithlon.wifi_rig=wpa2      the access point's security: wpa2, wpa3
 *                               (SAE only, protected management frames
 *                               required), mixed (both) or open
 *   amithlon.wifi_rig_ssid=NAME      its network name (default "rig")
 *   amithlon.wifi_rig_password=TEXT  its passphrase. In both, a + stands
 *                               for a space, which a word of the command
 *                               line cannot contain
 *   amithlon.wifi_rig_cable=keep     do not take the network card: there
 *                               is then a cable beside the wireless card,
 *                               and nothing behind the access point
 *   amithlon.wifi_rig_restart=N      N seconds after the start the access
 *                               point is switched off for ten seconds
 */
#include "sys.h"

#define AF_INET 2
#define SOCK_DGRAM 2
#define SIOCGIFFLAGS 0x8913
#define SIOCSIFFLAGS 0x8914
#define SIOCSIFNAME 0x8923
#define SIOCGIFINDEX 0x8933
#define SIOCBRADDBR 0x89a0
#define SIOCBRADDIF 0x89a2
#define IFF_UP 1

#define CONFIGURATION "/wifi/hostapd.conf"

struct ifreq {
    char name[16];
    union {
        short flags;
        int index;
        char new_name[16];
        char pad[24];
    };
};

static void name_into(struct ifreq *request, const char *name)
{
    unsigned int i = 0;

    *request = (struct ifreq){.index = 0};
    for (; name[i] && i + 1 < sizeof(request->name); ++i) request->name[i] = name[i];
}

static int exists(long fd, const char *name)
{
    struct ifreq request;

    name_into(&request, name);
    return sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request) == 0;
}

static int set_up(long fd, const char *name, int up)
{
    struct ifreq request;

    name_into(&request, name);
    if (sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request)) return 0;
    request.flags = (short)(up ? request.flags | IFF_UP : request.flags & ~IFF_UP);
    return sys(__NR_ioctl, fd, SIOCSIFFLAGS, &request) == 0;
}

static int rename_interface(long fd, const char *from, const char *to)
{
    struct ifreq request;
    unsigned int i = 0;

    (void)set_up(fd, from, 0);
    name_into(&request, from);
    for (; to[i]; ++i) request.new_name[i] = to[i];
    return sys(__NR_ioctl, fd, SIOCSIFNAME, &request) == 0;
}

/* Waits up to that long for an interface of this name. */
static int wait_for(long fd, const char *name, int tenths)
{
    for (; tenths > 0 && !exists(fd, name); --tenths) sleep_ms(100);
    return exists(fd, name);
}

static int ends_with(const char *text, const char *end)
{
    unsigned int length = 0, tail = 0;

    while (text[length]) ++length;
    while (end[tail]) ++tail;
    return length >= tail && text_equal(text + length - tail, end);
}

static long start_access_point(void)
{
    static const char *const arguments[] = {"/hostapd", CONFIGURATION, 0};
    static const char *const environment[] = {0};
    long pid = sys(__NR_fork);

    if (pid == 0) {
        (void)sys(__NR_execve, arguments[0], arguments, environment);
        print("wifirig: could not start /hostapd\n");
        (void)sys(__NR_exit, 127);
    }
    return pid;
}

int main(void)
{
    static char modules[2048];
    char kind[16] = "wpa2", name[40] = "rig", password[80] = "", cable[8] = "", text[512];
    unsigned long restart = boot_option_number("amithlon.wifi_rig_restart", 0);
    const char *security;
    long fd = sys(__NR_socket, AF_INET, SOCK_DGRAM, 0), file, pid, result;
    int bridge;
    unsigned int length;

    (void)boot_option_value("amithlon.wifi_rig", kind, sizeof(kind));
    (void)boot_option_value("amithlon.wifi_rig_ssid", name, sizeof(name));
    (void)boot_option_value("amithlon.wifi_rig_password", password, sizeof(password));
    (void)boot_option_value("amithlon.wifi_rig_cable", cable, sizeof(cable));
    bridge = !text_equal(cable, "keep");
    for (char *c = name; *c; ++c)
        if (*c == '+') *c = ' ';
    for (char *c = password; *c; ++c)
        if (*c == '+') *c = ' ';

    /* /wifi/rig lists the modules, one path a line, each behind what it
     * depends on (mkinitramfs.py). A wireless driver that netinit loads
     * later shares some of them and finds them there. */
    file = sys(__NR_open, "/wifi/rig", 0 /* O_RDONLY */);
    result = file < 0 ? -1 : sys(__NR_read, file, modules, sizeof(modules) - 1);
    if (file >= 0) (void)sys(__NR_close, file);
    modules[result < 0 ? 0 : result] = 0;
    for (char *path = modules, *end; *path; path = end) {
        for (end = path; *end && *end != '\n'; ++end) {}
        if (*end) *end++ = 0;
        /* Two radios: the machine's card and the access point. */
        result = load_module(path, ends_with(path, "/mac80211_hwsim.ko") ? "radios=2" : "");
        if (result && result != -EEXIST) print("wifirig: could not load %s (error %ld)\n", path, -result);
    }
    if (fd < 0 || !wait_for(fd, "wlan1", 50) || !rename_interface(fd, "wlan1", "rig-ap")) {
        print("wifirig: no second software radio for the access point\n");
        return 1;
    }

    /* The network behind the access point. The pc machine's card is a
     * module that netinit has loaded just before; the hw machine's driver
     * is built in. */
    if (bridge) {
        struct ifreq request, card;

        if (!wait_for(fd, "eth0", 100) || !rename_interface(fd, "eth0", "rig-uplink")) {
            print("wifirig: no network card to put behind the access point\n");
            return 1;
        }
        name_into(&card, "rig-uplink");
        name_into(&request, "rig-bridge");
        if (sys(__NR_ioctl, fd, SIOCBRADDBR, request.name) || sys(__NR_ioctl, fd, SIOCGIFINDEX, &card)) {
            print("wifirig: could not make the bridge\n");
            return 1;
        }
        request.index = card.index;
        if (sys(__NR_ioctl, fd, SIOCBRADDIF, &request) || !set_up(fd, "rig-uplink", 1) ||
            !set_up(fd, "rig-bridge", 1)) {
            print("wifirig: could not put the network card on the bridge\n");
            return 1;
        }
    }

    security = text_equal(kind, "open") ? "" :
               text_equal(kind, "wpa3") ? "wpa=2\nwpa_key_mgmt=SAE\nieee80211w=2\n" :
               text_equal(kind, "mixed") ? "wpa=2\nwpa_key_mgmt=WPA-PSK SAE\nieee80211w=1\n" :
               "wpa=2\nwpa_key_mgmt=WPA-PSK\n";
    length = format(text, sizeof(text), "interface=rig-ap\ndriver=nl80211\n%sssid=%s\nhw_mode=g\nchannel=6\n%s",
                    bridge ? "bridge=rig-bridge\n" : "", name, security);
    if (security[0])
        length += format(text + length, (unsigned int)sizeof(text) - length,
                         "rsn_pairwise=CCMP\nsae_pwe=2\nwpa_passphrase=%s\n", password);
    file = sys(__NR_open, CONFIGURATION, 0x241 /* O_WRONLY | O_CREAT | O_TRUNC */, 0600);
    if (file < 0 || sys(__NR_write, file, text, length) != (long)length || sys(__NR_close, file)) {
        print("wifirig: could not write " CONFIGURATION "\n");
        return 1;
    }
    pid = start_access_point();
    print("wifirig: access point \"%s\" (%s) on a software radio%s\n", name, kind,
          bridge ? ", the machine's network card behind it" : "; the network card is left as it is");

    /* Stays behind for the access point that goes away and comes back. */
    if (restart && sys(__NR_fork) == 0) {
        sleep_ms((long)restart * 1000);
        print("wifirig: the access point is switched off for 10 s\n");
        (void)sys(__NR_kill, pid, 15 /* SIGTERM */);
        sleep_ms(10000);
        print("wifirig: the access point is switched on again\n");
        (void)start_access_point();
        (void)sys(__NR_exit, 0);
    }
    return 0;
}
