// SPDX-License-Identifier: GPL-2.0-only
/* Init stage /netinit: give Linux a network interface, and find out which
 * address the Amiga is to use on it.
 *
 * Amithlon's generic network route has two halves. Linux drives the card
 * with one of its own drivers, and on the Amiga side amithlon1_net.device
 * (through its x86 half, amithlon1_net.elf, running inside the emulator
 * process) opens a raw packet socket on "eth<unit>" and moves whole
 * Ethernet frames. The original product loaded the Linux driver from the
 * Amiga with insmod/pciinsmod; here it is loaded before the emulator
 * starts, which comes to the same thing.
 *
 * Every driver in the list is tried; one whose card is absent loads and
 * does nothing, and a missing or failing module is reported and skipped.
 * (The drivers of current cards and of USB adapters are built into the
 * kernel.) Then the card is brought up, so the link is ready by the time
 * AmigaOS opens the device (amithlon1_net.elf sets IFF_UP itself as well).
 * Linux's own IPv6 is switched off first: the kernel is only a frame
 * carrier here, the TCP/IP stack is the Amiga's, and Linux never has an
 * address of its own.
 *
 * Which card, and under which name. The Amiga's driver opens "eth0" and
 * nothing else. The kernel gives a network interface its name when it
 * finds the card, and with no udev here that name stays: eth0 for the
 * first card, but usb0 for a USB adapter that reports a made-up hardware
 * address (drivers/net/usb/usbnet.c), as phones and some adapters do. So
 * the card taken is the first Ethernet interface there is, by the kernel's
 * numbering, and if its name is not eth0 it is given that name. On a
 * machine with two cards whose cable is in the second (an ASUS Rampage V
 * Edition 10, 2026-10-19: eth0 the board's I218-V, the cable in its I211,
 * eth1), amithlon.net_card=eth1 makes that one the Amiga's: the two trade
 * names before either is brought up.
 *
 * A USB adapter is found a second or more after the kernel has started,
 * which can be after this stage has run, and it can be plugged in at any
 * time. When there is no card at this point a child stays behind that
 * looks for one every second, for as long as the machine runs, and does
 * for it what is done here for a card that is there from the start. The
 * Amiga's script is told "nocard" until then and keeps asking.
 *
 * A wireless card. It is the same wire to the Amiga once it has joined
 * its network, and everything below holds for it; what comes before that
 * (the driver, the network's name and passphrase, wpa_supplicant, and
 * whether a cable or the wireless card is used) is in netinit_wifi.h.
 *
 * The address. The Amiga's stack (AmiTCP 4, as Genesis of AmigaOS 3.9)
 * has no DHCP client that a script could run, so the address is asked for
 * here, on the Amiga's behalf: with the card's hardware address, which is
 * the one the Amiga sends its frames with, and through a packet socket, so
 * that Linux still has no address and answers nothing on the wire. What
 * comes back is written to the file /amiga-network as a few lines of
 * AmigaDOS ("Set netaddress 192.168.1.23", ...). On the Amiga,
 * S:Start-Network reads that file at every start with Amithlon's xcat and
 * configures the stack from it (runtime/amiga/Start-Network,
 * Configure-Network).
 *
 * Kernel command line:
 *
 *   amithlon.ip=dhcp            ask a DHCP server (the default)
 *   amithlon.ip=A.B.C.D/N       use this address; N is the length of the
 *                               network part (24 if left out), or a mask
 *                               such as 255.255.255.0. No DHCP
 *   amithlon.ip=off             no address; the Amiga's stack starts with
 *                               nothing but its loopback interface
 *   amithlon.gateway=A.B.C.D    the router. With DHCP: replaces the
 *                               server's
 *   amithlon.dns=A.B.C.D[,...]  up to three name servers. With DHCP:
 *                               replace the server's
 *   amithlon.net_wait=N         seconds to wait for a link and a DHCP
 *                               answer (default 60)
 *   amithlon.net_card=NAME      the card the kernel calls NAME (eth1, say)
 *                               is the Amiga's instead of eth0
 *   amithlon.wifi=off           leave wireless cards alone (netinit_wifi.h)
 *   amithlon.net_renew=N        for tests: renew the lease every N seconds,
 *                               whatever its length
 *
 * DHCP is done by a child that this stage leaves behind, so the boot does
 * not wait for it: the next stage starts at once, and the file says
 * "pending" until the child knows. The Amiga's script waits for that in
 * the background, after the Workbench is up. The child then stays for the
 * session and renews the lease when half of it is over. It cannot give
 * the Amiga another address later: if the server ever refuses the renewal
 * or hands out a different address, that is said in the log and the Amiga
 * keeps what it has until it is started again.
 *
 * The boot never waits for any of this: the next stage, /cdinit, is
 * started at once.
 */
#include "sys.h"

#define AF_INET 2
#define AF_PACKET 17
#define SOCK_DGRAM 2
#define ETH_P_IP_NETWORK_ORDER 0x0008
#define SIOCGIFNAME 0x8910
#define SIOCGIFFLAGS 0x8913
#define SIOCSIFFLAGS 0x8914
#define SIOCSIFNAME 0x8923
#define SIOCGIFHWADDR 0x8927
#define SIOCGIFINDEX 0x8933
#define SIOCETHTOOL 0x8946
#define SIOCGMIIPHY 0x8947
#define SIOCGMIIREG 0x8948
#define ETHTOOL_GDRVINFO 3
#define ARPHRD_ETHER 1
/* Interfaces get numbers from 1 up, a new one for every card that is
 * plugged in; this many are looked at. */
#define MAX_INTERFACES 256
#define IFF_UP 1
#define IFF_RUNNING 0x40    /* up, and the card reports a link */
#define CLOCK_MONOTONIC 1
#define GRND_INSECURE 4

#define SETTINGS "/amiga-network"

/* Dependencies first. */
static const char *const modules[] = {
    "/net-e1000.ko",
    "/net-8139too.ko",
    "/net-8390.ko", "/net-ne2k-pci.ko",
    "/net-failover.ko", "/net-net_failover.ko", "/net-virtio_net.ko",
};

/* struct ifreq as a 64-bit kernel expects it: a name and a 24-byte union. */
struct ifreq {
    char name[16];
    union {
        short flags;
        int index;
        char new_name[16];
        struct {
            unsigned short family;
            unsigned char address[14];
        } hardware;
        void *data;
        unsigned short mii[4];  /* PHY address, register, -, value read */
        char pad[24];
    };
};

/* What ETHTOOL_GDRVINFO fills in, 196 bytes; only two names are used. */
struct ethtool_drvinfo {
    unsigned int command;
    char driver[32], version[32], firmware[32], bus[32], rest[64];
};

struct sockaddr_ll {
    unsigned short family, protocol;
    int index;
    unsigned short hardware_type;
    unsigned char packet_type, address_length, address[8];
};

struct pollfd {
    int fd;
    short events, revents;
};

/* What the Amiga is told. Addresses are in host order, 0 for "none". */
struct settings {
    unsigned int address, netmask, gateway, dns[3];
    char domain[64];
};

static void write_file(const char *path, const char *text)
{
    long fd = sys(__NR_open, path, 1);
    if (fd < 0) return;
    (void)sys(__NR_write, fd, text, 1);
    (void)sys(__NR_close, fd);
}

static void load(const char *path)
{
    if (load_module(path, ""))
        print("netinit: could not load %s\n", path);
}

/* The flags of eth0, or 0 if there is no such interface. */
static int interface_flags(long fd, struct ifreq *request)
{
    *request = (struct ifreq){.name = "eth0"};
    return sys(__NR_ioctl, fd, SIOCGIFFLAGS, request) == 0 ? request->flags : 0;
}

/* Says which card eth0 is: on a real machine the log is all there is to
 * go by. A second card is mentioned because the Amiga only ever uses the
 * first; which of two comes first is the kernel's order of finding them.
 */
static void describe(long fd)
{
    struct ethtool_drvinfo information = {.command = ETHTOOL_GDRVINFO};
    struct ifreq request = {.name = "eth0", .data = &information};
    char mac[18] = "?";

    (void)sys(__NR_ioctl, fd, SIOCETHTOOL, &request);
    information.driver[sizeof(information.driver) - 1] = 0;
    information.bus[sizeof(information.bus) - 1] = 0;
    request = (struct ifreq){.name = "eth0"};
    if (sys(__NR_ioctl, fd, SIOCGIFHWADDR, &request) == 0)
        for (int i = 0; i < 6; ++i) {
            mac[i * 3] = "0123456789abcdef"[request.hardware.address[i] >> 4];
            mac[i * 3 + 1] = "0123456789abcdef"[request.hardware.address[i] & 15];
            mac[i * 3 + 2] = i < 5 ? ':' : 0;
        }
    print("netinit: eth0 is up (driver %s, card %s, hardware address %s)\n",
          information.driver[0] ? information.driver : "unknown", information.bus[0] ? information.bus : "?",
          mac);
    request = (struct ifreq){.name = "eth1"};
    if (sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request) == 0)
        print("netinit: there is a second network card, eth1; the Amiga uses eth0 only%s\n",
              boot_option_value("amithlon.net_card", 0, 0) ? "" :
              " (amithlon.net_card=eth1 in amithlon/options.txt makes it the other one)");
}

/* amithlon.net_card=NAME: the card the kernel calls NAME and eth0 trade
 * names, once, while neither is up yet (a name cannot be changed then).
 * The card set aside keeps a name of the kernel's kind, so the lines
 * about a second card still hold.
 */
static void choose_card(long fd)
{
    static int done;
    char name[16] = "";
    struct ifreq request;
    int had_eth0;

    if (done) return;
    done = 1;
    if (!boot_option_value("amithlon.net_card", name, sizeof(name)) || !name[0] || text_equal(name, "eth0"))
        return;
    request = (struct ifreq){.index = 0};
    memcpy(request.name, name, sizeof(request.name));
    if (sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request)) {
        print("netinit: amithlon.net_card=%s: Linux has no network card of that name; the Amiga uses "
              "eth0 as ever\n", name);
        return;
    }
    request = (struct ifreq){.name = "eth0"};
    had_eth0 = sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request) == 0;
    memcpy(request.new_name, "netswap", 8);
    if (had_eth0 && sys(__NR_ioctl, fd, SIOCSIFNAME, &request)) {
        print("netinit: amithlon.net_card=%s: eth0 could not give up its name; the Amiga uses eth0\n", name);
        return;
    }
    request = (struct ifreq){.index = 0};
    memcpy(request.name, name, sizeof(request.name));
    memcpy(request.new_name, "eth0", 5);
    if (sys(__NR_ioctl, fd, SIOCSIFNAME, &request)) {
        print("netinit: amithlon.net_card=%s: that card could not be renamed eth0; the Amiga uses eth0\n",
              name);
        if (had_eth0) {
            request = (struct ifreq){.name = "netswap"};
            memcpy(request.new_name, "eth0", 5);
            (void)sys(__NR_ioctl, fd, SIOCSIFNAME, &request);
        }
        return;
    }
    if (had_eth0) {
        request = (struct ifreq){.name = "netswap"};
        memcpy(request.new_name, name, sizeof(request.new_name));
        (void)sys(__NR_ioctl, fd, SIOCSIFNAME, &request);
    }
    print("netinit: amithlon.net_card=%s: that card is now eth0, the Amiga's%s%s\n", name,
          had_eth0 ? ", and the one the kernel called eth0 is now " : "", had_eth0 ? name : "");
}

/* What the card's PHY, the chip at the cable, says when there is no link:
 * whether it has heard the other end at all (its partner register) tells a
 * dead cable or port from two ends that do not agree (seen 2026-10-14: a
 * USB adapter, cable and router port that gave a link on one laptop gave
 * none on two Macs). Some drivers do not let the PHY be read.
 */
static void describe_phy(long fd)
{
    struct ifreq request = {.name = "eth0"};
    unsigned int value[6];

    if (sys(__NR_ioctl, fd, SIOCGMIIPHY, &request)) {
        print("netinit: eth0's driver does not let its PHY be read\n");
        return;
    }
    for (unsigned int i = 0; i < 6; ++i) {
        /* The status register keeps a lost link until it is read once. */
        request.mii[1] = (unsigned short)(i == 2 ? 1 : i);
        value[i] = sys(__NR_ioctl, fd, SIOCGMIIREG, &request) == 0 ? request.mii[3] : 0xffff;
    }
    print("netinit: eth0's PHY: %s, %s, %s (control %x, status %x, offers %x, the other end %x)\n",
          value[1] & 4 ? "link" : "no link",
          !(value[0] & 0x1000) ? "speed set by hand" :
          value[1] & 0x20 ? "negotiation done" : "negotiation not done",
          value[5] & 0x3fe0 ? "the other end has offered its speeds" :
          "nothing heard from the other end (cable, port, or the card itself)",
          value[0], value[1], value[4], value[5]);
}

/* Interfaces that are Ethernet to the kernel and are not a card with a
 * cable: a wireless card, which the kernel calls wlanN and which is only
 * taken when there is a network to join with it (netinit_wifi.h), and what
 * the tests of the wireless part build around their access point, under
 * names that begin "rig-" (wifi_rig.c).
 */
static int no_cable(const char *name)
{
    return (name[0] == 'w' && name[1] == 'l' && name[2] == 'a' && name[3] == 'n') ||
           (name[0] == 'r' && name[1] == 'i' && name[2] == 'g' && name[3] == '-');
}

/* Makes sure that the first Ethernet interface with a cable is called
 * eth0. Returns 1 if there is an eth0 afterwards.
 */
static int name_interface(long fd)
{
    struct ifreq request = {.name = "eth0"};

    choose_card(fd);
    if (sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request) == 0) return 1;
    for (int index = 1; index <= MAX_INTERFACES; ++index) {
        struct ifreq hardware;

        request = (struct ifreq){.index = index};
        if (sys(__NR_ioctl, fd, SIOCGIFNAME, &request) || no_cable(request.name)) continue;
        hardware = (struct ifreq){.index = 0};
        memcpy(hardware.name, request.name, sizeof(hardware.name));
        if (sys(__NR_ioctl, fd, SIOCGIFHWADDR, &hardware) || hardware.hardware.family != ARPHRD_ETHER)
            continue;
        memcpy(hardware.name, request.name, sizeof(hardware.name));
        memcpy(hardware.new_name, "eth0", 5);
        if (sys(__NR_ioctl, fd, SIOCSIFNAME, &hardware)) {
            print("netinit: the network adapter %s could not be renamed eth0, the name the Amiga's "
                  "driver opens\n", request.name);
            return 0;
        }
        print("netinit: the kernel calls this network adapter %s; it is now eth0, the name the "
              "Amiga's driver opens\n", request.name);
        return 1;
    }
    return 0;
}

/* Returns 1 if there is a card, which is then eth0 and up. */
static int bring_up(void)
{
    struct ifreq request = {.name = "eth0"};
    long fd = sys(__NR_socket, AF_INET, SOCK_DGRAM, 0);
    int up = 0;

    if (fd < 0) return 0;
    if (name_interface(fd) && sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request) == 0) {
        request.flags = (short)(request.flags | IFF_UP);
        up = sys(__NR_ioctl, fd, SIOCSIFFLAGS, &request) == 0;
    }
    if (up) describe(fd);
    (void)sys(__NR_close, fd);
    return up;
}

/* --- addresses as text ------------------------------------------------------ */

/* "192.168.1.23" at *text: returns 1 and moves *text behind it. */
static int parse_address(const char **text, unsigned int *address)
{
    const char *at = *text;
    unsigned int result = 0;

    for (int part = 0; part < 4; ++part) {
        unsigned int value = 0, digits = 0;

        if (part && *at++ != '.') return 0;
        for (; *at >= '0' && *at <= '9' && digits < 3; ++digits)
            value = value * 10 + (unsigned int)(*at++ - '0');
        if (!digits || value > 255) return 0;
        result = result << 8 | value;
    }
    *text = at;
    *address = result;
    return 1;
}

/* The netmask of a network part of that many bits. */
static unsigned int mask_of(unsigned int bits)
{
    return bits ? 0xffffffffu << (32 - bits) : 0;
}

static unsigned int bits_of(unsigned int mask)
{
    unsigned int bits = 0;

    for (; mask & 0x80000000u; mask <<= 1) ++bits;
    return bits;
}

/* What an address meant for its netmask before there were netmasks; for a
 * DHCP server that does not say. */
static unsigned int natural_mask(unsigned int address)
{
    return mask_of(address >> 31 == 0 ? 8 : address >> 30 == 2 ? 16 : 24);
}

/* "A.B.C.D", "A.B.C.D/N" or "A.B.C.D/M.M.M.M" and nothing behind it. */
static int parse_address_and_mask(const char *text, struct settings *settings)
{
    unsigned int bits = 0;
    const char *digits;

    if (!parse_address(&text, &settings->address) || !settings->address) return 0;
    settings->netmask = mask_of(24);
    if (!*text) return 1;
    if (*text++ != '/') return 0;
    digits = text;
    if (parse_address(&text, &settings->netmask))
        return !*text && settings->netmask == mask_of(bits_of(settings->netmask));
    for (text = digits; *text >= '0' && *text <= '9' && bits <= 32; ++text)
        bits = bits * 10 + (unsigned int)(*text - '0');
    settings->netmask = mask_of(bits);
    return text != digits && !*text && bits >= 1 && bits <= 32;
}

/* amithlon.gateway= and amithlon.dns=, which count whatever DHCP says. */
static void read_fixed(struct settings *fixed)
{
    char text[64];
    const char *at = text;

    if (boot_option_value("amithlon.gateway", text, sizeof(text)) &&
        !(parse_address(&at, &fixed->gateway) && !*at)) {
        print("netinit: amithlon.gateway=%s is not an address; ignored\n", text);
        fixed->gateway = 0;
    }
    if (boot_option_value("amithlon.dns", text, sizeof(text))) {
        int count = 0;

        for (at = text; count < 3 && parse_address(&at, &fixed->dns[count]); ++count)
            if (*at != ',' || !*++at) break;
        if (*at) {
            print("netinit: amithlon.dns=%s is not a list of up to three addresses; ignored\n", text);
            fixed->dns[0] = fixed->dns[1] = fixed->dns[2] = 0;
        }
    }
}

static void apply_fixed(struct settings *settings, const struct settings *fixed)
{
    if (fixed->gateway) settings->gateway = fixed->gateway;
    if (fixed->dns[0])
        for (int i = 0; i < 3; ++i) settings->dns[i] = fixed->dns[i];
}

/* --- the file the Amiga reads ------------------------------------------------- */

struct text {
    char bytes[768];
    unsigned int used;
};

__attribute__((format(printf, 2, 3)))
static void add(struct text *text, const char *line, ...)
{
    va_list arguments;

    va_start(arguments, line);
    text->used += format_list(text->bytes + text->used, (unsigned int)sizeof(text->bytes) - text->used,
                              line, arguments);
    va_end(arguments);
}

/* "Set NAME A.B.C.D", or "Set NAME none". */
static void add_address(struct text *text, const char *name, unsigned int address)
{
    if (address)
        add(text, "Set %s %u.%u.%u.%u\n", name, address >> 24, address >> 16 & 255, address >> 8 & 255,
            address & 255);
    else
        add(text, "Set %s none\n", name);
}

/* Writes /amiga-network: an AmigaDOS script that S:Configure-Network
 * executes. "state" is pending (DHCP has not answered yet: ask again),
 * dhcp or static (use these settings), none (there are none) or nocard
 * (Linux has no card to ask on, or not yet; if the Amiga drives one
 * itself, that script knows what to do, and takes the settings if the
 * command line gave any). "why" is for whoever looks at the file on the
 * Amiga. The file is replaced in one step, so the Amiga never reads half
 * of it.
 */
static void write_settings(const char *state, const struct settings *settings, const char *why)
{
    static const struct settings nothing;
    struct text text = {.used = 0};
    long fd;

    if (!settings) settings = &nothing;
    add(&text, "; The network settings of this start, from the Linux side (/netinit).\n");
    if (why) add(&text, "; %s\n", why);
    add(&text, "Set netstate %s\n", state);
    add_address(&text, "netaddress", settings->address);
    add_address(&text, "netmask", settings->netmask);
    add_address(&text, "netgateway", settings->gateway);
    add_address(&text, "netdns1", settings->dns[0]);
    add_address(&text, "netdns2", settings->dns[1]);
    add_address(&text, "netdns3", settings->dns[2]);
    add(&text, "Set netdomain %s\n", settings->domain[0] ? settings->domain : "none");

    fd = sys(__NR_open, SETTINGS ".tmp", 0x241 /* O_WRONLY | O_CREAT | O_TRUNC */, 0644);
    if (fd < 0 || sys(__NR_write, fd, text.bytes, text.used) != (long)text.used ||
        sys(__NR_close, fd) || sys(__NR_rename, SETTINGS ".tmp", SETTINGS))
        print("netinit: could not write " SETTINGS "\n");
}

/* One line for the log. */
static void report(const char *source, const struct settings *s)
{
    struct text text = {.used = 0};

    add(&text, "netinit: %s: the Amiga gets %u.%u.%u.%u/%u", source, s->address >> 24,
        s->address >> 16 & 255, s->address >> 8 & 255, s->address & 255, bits_of(s->netmask));
    if (s->gateway)
        add(&text, ", gateway %u.%u.%u.%u", s->gateway >> 24, s->gateway >> 16 & 255,
            s->gateway >> 8 & 255, s->gateway & 255);
    else
        add(&text, ", no gateway");
    for (int i = 0; i < 3 && s->dns[i]; ++i)
        add(&text, "%s %u.%u.%u.%u", i ? "," : ", name server", s->dns[i] >> 24, s->dns[i] >> 16 & 255,
            s->dns[i] >> 8 & 255, s->dns[i] & 255);
    if (!s->dns[0]) add(&text, ", no name server");
    if (s->domain[0]) add(&text, ", domain %s", s->domain);
    add(&text, "\n");
    (void)sys(__NR_write, 1, text.bytes, text.used);      /* longer than print() takes */
}

/* --- DHCP ----------------------------------------------------------------------- */

enum { DISCOVER = 1, OFFER, REQUEST, DECLINE, ACK, NAK };

/* Offsets in a BOOTP message, and its smallest size. */
enum { BOOTP_XID = 4, BOOTP_CIADDR = 12, BOOTP_YIADDR = 16, BOOTP_CHADDR = 28, BOOTP_COOKIE = 236,
       BOOTP_OPTIONS = 240, BOOTP_SIZE = 300 };

struct lease {
    int type;                       /* of the message: OFFER, ACK or NAK */
    unsigned int server, seconds, renew;
    struct settings settings;
};

struct client {
    long fd;
    int index;
    unsigned char mac[6];
    unsigned int xid;
};

static long now_ms(void)
{
    long time[2] = {0, 0};

    (void)sys(__NR_clock_gettime, CLOCK_MONOTONIC, time);
    return time[0] * 1000 + time[1] / 1000000;
}

static void put16(unsigned char *at, unsigned int value)
{
    at[0] = (unsigned char)(value >> 8);
    at[1] = (unsigned char)value;
}

static void put32(unsigned char *at, unsigned int value)
{
    put16(at, value >> 16);
    put16(at + 2, value & 0xffff);
}

static unsigned int get32(const unsigned char *at)
{
    return (unsigned int)at[0] << 24 | (unsigned int)at[1] << 16 | (unsigned int)at[2] << 8 | at[3];
}

/* The Internet checksum over some bytes, continuing from "sum". */
static unsigned int checksum(const unsigned char *bytes, unsigned int count, unsigned int sum)
{
    for (unsigned int i = 0; i < count; ++i)
        sum += i & 1 ? bytes[i] : (unsigned int)bytes[i] << 8;
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return sum;
}

/* A packet socket that carries IP packets on eth0 without their Ethernet
 * header. It needs no address on the interface and gives it none. */
static int client_open(struct client *client)
{
    struct ifreq request = {.name = "eth0"};
    struct sockaddr_ll address = {.family = AF_PACKET, .protocol = ETH_P_IP_NETWORK_ORDER};

    client->fd = sys(__NR_socket, AF_PACKET, SOCK_DGRAM, ETH_P_IP_NETWORK_ORDER);
    if (client->fd < 0) return 0;
    if (sys(__NR_ioctl, client->fd, SIOCGIFHWADDR, &request) == 0) {
        memcpy(client->mac, request.hardware.address, 6);
        request = (struct ifreq){.name = "eth0"};
        if (sys(__NR_ioctl, client->fd, SIOCGIFINDEX, &request) == 0) {
            client->index = address.index = request.index;
            if (sys(__NR_bind, client->fd, &address, sizeof(address)) == 0) return 1;
        }
    }
    (void)sys(__NR_close, client->fd);
    return 0;
}

/* Sends one DHCP message to everybody on the network. "requested" and
 * "server" go into a REQUEST that answers an offer; "own" is the address
 * the client already has when it renews a lease.
 */
static void dhcp_send(const struct client *client, int type, unsigned int requested, unsigned int server,
                      unsigned int own)
{
    static const unsigned char wanted[] = {1 /* netmask */, 3 /* router */, 6 /* name servers */,
                                           15 /* domain */, 51 /* lease time */, 58 /* renewal time */};
    static const char name[] = "amithlon";
    unsigned char packet[20 + 8 + BOOTP_SIZE] = {0}, pseudo[12];
    unsigned char *ip = packet, *udp = packet + 20, *bootp = packet + 28, *option = bootp + BOOTP_OPTIONS;
    unsigned int sum;
    struct sockaddr_ll to = {.family = AF_PACKET, .protocol = ETH_P_IP_NETWORK_ORDER,
                             .index = client->index, .address_length = 6,
                             .address = {255, 255, 255, 255, 255, 255}};

    bootp[0] = 1;                   /* a request */
    bootp[1] = 1;                   /* Ethernet */
    bootp[2] = 6;
    put32(bootp + BOOTP_XID, client->xid);
    put32(bootp + BOOTP_CIADDR, own);
    memcpy(bootp + BOOTP_CHADDR, client->mac, 6);
    put32(bootp + BOOTP_COOKIE, 0x63825363);
    *option++ = 53;                 /* message type */
    *option++ = 1;
    *option++ = (unsigned char)type;
    *option++ = 61;                 /* client identifier: the hardware address, as most clients send it */
    *option++ = 7;
    *option++ = 1;
    memcpy(option, client->mac, 6);
    option += 6;
    *option++ = 12;                 /* host name, for the router's list of clients */
    *option++ = sizeof(name) - 1;
    memcpy(option, name, sizeof(name) - 1);
    option += sizeof(name) - 1;
    if (requested) {
        *option++ = 50;
        *option++ = 4;
        put32(option, requested);
        option += 4;
    }
    if (server) {
        *option++ = 54;
        *option++ = 4;
        put32(option, server);
        option += 4;
    }
    *option++ = 55;                 /* what the answer should contain */
    *option++ = sizeof(wanted);
    memcpy(option, wanted, sizeof(wanted));
    option += sizeof(wanted);
    *option = 255;

    put16(udp, 68);
    put16(udp + 2, 67);
    put16(udp + 4, 8 + BOOTP_SIZE);
    ip[0] = 0x45;
    put16(ip + 2, (unsigned int)sizeof(packet));
    ip[8] = 64;                     /* time to live */
    ip[9] = 17;                     /* UDP */
    put32(ip + 12, own);
    put32(ip + 16, 0xffffffff);
    put16(ip + 10, ~checksum(ip, 20, 0) & 0xffff);
    memcpy(pseudo, ip + 12, 8);
    pseudo[8] = 0;
    pseudo[9] = 17;
    put16(pseudo + 10, 8 + BOOTP_SIZE);
    sum = ~checksum(udp, 8 + BOOTP_SIZE, checksum(pseudo, 12, 0)) & 0xffff;
    put16(udp + 6, sum ? sum : 0xffff);     /* 0 would mean "no checksum" */

    (void)sys(__NR_sendto, client->fd, packet, sizeof(packet), 0, &to, sizeof(to));
}

/* Is this IP packet a DHCP answer to this client? Fills in "lease". */
static int dhcp_parse(const struct client *client, const unsigned char *ip, long length, struct lease *lease)
{
    const unsigned char *bootp, *option, *end = ip + length;
    long header;

    if (length < 20 || ip[0] >> 4 != 4) return 0;
    header = (ip[0] & 15) * 4;
    if (header < 20 || ip[9] != 17 || (ip[6] & 0x3f) || ip[7] || length < header + 8 + BOOTP_OPTIONS)
        return 0;
    if (ip[header] != 0 || ip[header + 1] != 67 || ip[header + 2] != 0 || ip[header + 3] != 68) return 0;
    bootp = ip + header + 8;
    if (bootp[0] != 2 || get32(bootp + BOOTP_XID) != client->xid ||
        get32(bootp + BOOTP_COOKIE) != 0x63825363) return 0;
    for (int i = 0; i < 6; ++i)
        if (bootp[BOOTP_CHADDR + i] != client->mac[i]) return 0;

    *lease = (struct lease){.settings.address = get32(bootp + BOOTP_YIADDR)};
    for (option = bootp + BOOTP_OPTIONS; option < end && *option != 255;) {
        unsigned int code = *option++, size;

        if (code == 0) continue;    /* padding */
        if (option >= end || option + 1 + *option > end) break;
        size = *option++;
        if (code == 53 && size >= 1) lease->type = option[0];
        if (code == 1 && size >= 4) lease->settings.netmask = get32(option);
        if (code == 3 && size >= 4) lease->settings.gateway = get32(option);
        if (code == 6)
            for (unsigned int i = 0; i < 3 && i * 4 + 4 <= size; ++i)
                lease->settings.dns[i] = get32(option + i * 4);
        if (code == 15) {
            /* The name ends up in a script on the Amiga and in its
             * resolv.conf: nothing but what a host name is made of. */
            unsigned int used = 0;

            for (unsigned int i = 0; i < size && used + 1 < sizeof(lease->settings.domain); ++i) {
                char c = (char)option[i];

                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == '.' || c == '-')) break;
                lease->settings.domain[used++] = c;
            }
            lease->settings.domain[used] = 0;
        }
        if (code == 51 && size >= 4) lease->seconds = get32(option);
        if (code == 54 && size >= 4) lease->server = get32(option);
        if (code == 58 && size >= 4) lease->renew = get32(option);
        option += size;
    }
    if (lease->settings.address && !lease->settings.netmask)
        lease->settings.netmask = natural_mask(lease->settings.address);
    return lease->type != 0;
}

/* Waits up to that long for an answer of one of two kinds. */
static int dhcp_wait(const struct client *client, long milliseconds, int type, int other, struct lease *lease)
{
    long until = now_ms() + milliseconds, left;
    unsigned char packet[1600];

    while ((left = until - now_ms()) > 0) {
        struct pollfd wait = {.fd = (int)client->fd, .events = 1 /* POLLIN */};
        long length;

        if (sys(__NR_poll, &wait, 1, left) <= 0) continue;
        length = sys(__NR_recvfrom, client->fd, packet, sizeof(packet), 0, 0, 0);
        if (length > 0 && dhcp_parse(client, packet, length, lease) &&
            (lease->type == type || lease->type == other)) return 1;
    }
    return 0;
}

static void new_transaction(struct client *client)
{
    if (sys(__NR_getrandom, &client->xid, sizeof(client->xid), GRND_INSECURE) != sizeof(client->xid))
        client->xid = get32(client->mac + 2) ^ (unsigned int)now_ms();
}

/* Gets a lease: 1, or 0 when "deadline" has come without one. */
static int dhcp_acquire(struct client *client, long deadline, struct lease *lease)
{
    long interval = 1000;

    for (;;) {
        struct lease offer;
        long left = deadline - now_ms();

        if (left <= 0) return 0;
        new_transaction(client);
        dhcp_send(client, DISCOVER, 0, 0, 0);
        if (!dhcp_wait(client, left < interval ? left : interval, OFFER, OFFER, &offer)) {
            if (interval < 8000) interval *= 2;
            continue;
        }
        for (int attempt = 0; attempt < 3; ++attempt) {
            dhcp_send(client, REQUEST, offer.settings.address, offer.server, 0);
            if (dhcp_wait(client, 2000, ACK, NAK, lease)) {
                if (lease->type == ACK && lease->settings.address) return 1;
                break;
            }
        }
    }
}

/* Keeps the lease for as long as the machine runs. Half way through it
 * the server is asked to extend it, every minute until it does. The
 * request goes to everybody on the network, which a client may do, and
 * saves finding the server's hardware address. Between two renewals no
 * socket is open: it would be handed a copy of every packet of the Amiga.
 */
__attribute__((noreturn))
static void dhcp_keep(struct client *client, struct lease lease)
{
    unsigned long forced = boot_option_number("amithlon.net_renew", 0);
    unsigned int address = lease.settings.address;
    int renewals = 0;

    for (;;) {
        long seconds = lease.renew && lease.renew < lease.seconds ? lease.renew : lease.seconds / 2;
        long expiry = now_ms() + (long)lease.seconds * 1000;
        struct lease answer = {.type = 0};

        if (forced) seconds = (long)forced;
        /* A lease for ever, or an answer that names no time. */
        if (!lease.seconds || (lease.seconds == 0xffffffff && !forced)) (void)sys(__NR_exit, 0);
        sleep_ms((seconds < 1 ? 1 : seconds) * 1000);
        while (!answer.type && now_ms() < expiry) {
            if (!client_open(client)) {
                print("netinit: eth0 is gone; the DHCP lease is no longer renewed\n");
                (void)sys(__NR_exit, 1);
            }
            new_transaction(client);
            dhcp_send(client, REQUEST, 0, 0, address);
            if (!dhcp_wait(client, 4000, ACK, NAK, &answer)) answer.type = 0;
            (void)sys(__NR_close, client->fd);
            if (!answer.type) sleep_ms(56000);
        }
        if (answer.type == ACK && answer.settings.address == address && answer.seconds) {
            /* Said once: a short lease would fill the log otherwise. */
            if (!renewals++)
                print("netinit: DHCP lease renewed after %ld s, for %u s; later renewals are not "
                      "reported\n", seconds, answer.seconds);
            lease = answer;
            continue;
        }
        if (answer.type == ACK)
            print("netinit: the DHCP server now hands out %u.%u.%u.%u; the Amiga keeps %u.%u.%u.%u "
                  "until it is started again\n", answer.settings.address >> 24,
                  answer.settings.address >> 16 & 255, answer.settings.address >> 8 & 255,
                  answer.settings.address & 255, address >> 24, address >> 16 & 255, address >> 8 & 255,
                  address & 255);
        else
            print("netinit: the DHCP server %s the lease of %u.%u.%u.%u; the Amiga keeps the "
                  "address until it is started again\n",
                  answer.type == NAK ? "has refused to renew" : "did not renew", address >> 24,
                  address >> 16 & 255, address >> 8 & 255, address & 255);
        (void)sys(__NR_exit, 1);
    }
}

#include "netinit_wifi.h"

/* The child that asks for an address and keeps it. "wifi": eth0 is the
 * wireless card, which has a link when it has joined that network.
 */
__attribute__((noreturn))
static void dhcp(const struct settings *fixed, const struct wifi *wifi)
{
    unsigned long seconds = boot_option_number("amithlon.net_wait", 60);
    long start = now_ms(), deadline = start + (long)seconds * 1000;
    struct client client = {.fd = -1};
    struct lease lease;
    struct ifreq request;
    char why[160];

    if (!client_open(&client)) {
        print("netinit: no packet socket on eth0; the Amiga gets no address\n");
        write_settings("none", 0, "No packet socket on eth0.");
        (void)sys(__NR_exit, 1);
    }
    /* A card takes a few seconds to agree on a link with the other end;
     * until then nothing can be sent. */
    while (!(wifi ? wifi_joined(client.fd) : interface_flags(client.fd, &request) & IFF_RUNNING) &&
           now_ms() < deadline)
        sleep_ms(100);
    if (wifi && !wifi_joined(client.fd)) {
        /* The network may come yet: an access point that is switched on
         * later, or a radio switch that the owner finds. "nocard" is what
         * makes the Amiga's script go on asking. */
        tell("netinit: Wi-Fi: \"%s\" is not joined after %lu s; the Amiga starts without a network and "
             "gets one if the network is joined later\n", wifi->shown, seconds);
        write_settings("nocard", 0, "The wireless network has not been joined yet; the log of the Linux "
                                    "side says why.");
        while (!wifi_joined(client.fd))
            sleep_ms(1000);
        start = now_ms();
        deadline = start + (long)seconds * 1000;
    }
    if (!(interface_flags(client.fd, &request) & IFF_RUNNING)) {
        /* As for a wireless network: a cable plugged in later, or a router
         * switched on later, still gives the Amiga its address (seen
         * 2026-10-14: on two Macs a card stayed without a link, and the
         * Amiga could not have had a network even with the cable fixed). */
        print("netinit: eth0 has no link after %lu s (no cable?); the Amiga starts without a network and "
              "gets one when a cable with a link is plugged in\n", seconds);
        describe_phy(client.fd);
        (void)format(why, sizeof(why), "The network card had no link for %lu seconds: no cable?", seconds);
        write_settings("nocard", 0, why);
        while (!(interface_flags(client.fd, &request) & IFF_RUNNING))
            sleep_ms(1000);
        print("netinit: eth0 has a link, %ld s after it was brought up\n", (now_ms() - start) / 1000);
        start = now_ms();
        deadline = start + (long)seconds * 1000;
    }
    if (!dhcp_acquire(&client, deadline, &lease)) {
        print("netinit: eth0 has a link, but no DHCP server answered within %lu s; the Amiga gets no "
              "address (amithlon.ip=ADDRESS/BITS sets one by hand)\n", seconds);
        (void)format(why, sizeof(why), "No DHCP server answered within %lu seconds.", seconds);
        write_settings("none", 0, why);
        (void)sys(__NR_exit, 1);
    }
    (void)sys(__NR_close, client.fd);
    apply_fixed(&lease.settings, fixed);
    (void)format(why, sizeof(why), "From the DHCP server %u.%u.%u.%u, for %u seconds.", lease.server >> 24,
                 lease.server >> 16 & 255, lease.server >> 8 & 255, lease.server & 255, lease.seconds);
    write_settings("dhcp", &lease.settings, why);
    (void)format(why, sizeof(why), "DHCP after %ld ms (server %u.%u.%u.%u, lease %u s)", now_ms() - start,
                 lease.server >> 24, lease.server >> 16 & 255, lease.server >> 8 & 255, lease.server & 255,
                 lease.seconds);
    report(why, &lease.settings);
    dhcp_keep(&client, lease);
}

/* Waits for a network card to appear, for as long as it takes: a USB
 * adapter that the kernel had not found yet when this stage ran, or one
 * that is plugged in later.
 */
static void wait_for_card(void)
{
    long start = now_ms();

    while (!bring_up())
        sleep_ms(1000);
    print("netinit: that network card appeared %ld s after this stage looked for one\n",
          (now_ms() - start + 500) / 1000);
}

/* Decides where the Amiga's settings come from and writes the file. With
 * no card yet, the child that waits for one does it when one has come.
 */
static void configure(int up, const struct wifi *wifi)
{
    struct settings fixed = {.address = 0}, settings = {.address = 0};
    char text[64] = "dhcp";
    int fixed_address;

    read_fixed(&fixed);
    (void)boot_option_value("amithlon.ip", text, sizeof(text));
    if (text_equal(text, "off")) {
        print("netinit: amithlon.ip=off: the Amiga gets no address\n");
        write_settings("none", 0, "amithlon.ip=off on the kernel command line.");
        return;
    }
    fixed_address = parse_address_and_mask(text, &settings);
    if (!fixed_address && !text_equal(text, "dhcp"))
        print("netinit: amithlon.ip=%s is neither dhcp, off nor ADDRESS/BITS; using DHCP\n", text);
    if (fixed_address) apply_fixed(&settings, &fixed);
    if (wifi) {
        /* A wireless card and a network to join: which card is the Amiga's
         * is decided in the child, because it can take seconds. */
        int choice;

        write_settings("pending", 0, "Looking for a cable, or else for the wireless network.");
        if (sys(__NR_fork)) return;
        choice = wifi_or_cable(wifi, up);
        if (choice == NOTHING) {
            print("netinit: no network card yet; one that appears later (a USB adapter) is taken then\n");
            write_settings("nocard", fixed_address ? &settings : 0,
                           "Linux drives no network card yet and has asked nobody.");
            wait_for_card();
        }
        if (fixed_address) {
            write_settings("static", &settings, "From amithlon.ip= on the kernel command line.");
            report("amithlon.ip", &settings);
            (void)sys(__NR_exit, 0);
        }
        write_settings("pending", 0, "DHCP has not answered yet.");
        dhcp(&fixed, choice == WIRELESS ? wifi : 0);
    }
    if (!up) {
        /* An address from the command line is passed on even so: it is
         * also for a card that the Amiga drives itself. */
        write_settings("nocard", fixed_address ? &settings : 0,
                       "Linux drives no network card yet and has asked nobody.");
        if (sys(__NR_fork)) return;
        wait_for_card();
    }
    if (fixed_address) {
        write_settings("static", &settings, "From amithlon.ip= on the kernel command line.");
        report("amithlon.ip", &settings);
        if (!up) (void)sys(__NR_exit, 0);
        return;
    }
    write_settings("pending", 0, "DHCP has not answered yet.");
    if (!up || sys(__NR_fork) == 0) dhcp(&fixed, 0);
}

int main(void)
{
    static struct wifi wifi;
    unsigned long i;
    int up, wireless;

    write_file("/proc/sys/net/ipv6/conf/all/disable_ipv6", "1");
    write_file("/proc/sys/net/ipv6/conf/default/disable_ipv6", "1");
    for (i = 0; i < sizeof(modules) / sizeof(modules[0]); ++i) load(modules[i]);
    wireless = wifi_prepare(&wifi);
    up = bring_up();
    if (!up && !wireless)
        print("netinit: no network card yet; one that appears later (a USB adapter) is taken then\n");
    configure(up, wireless ? &wifi : 0);

    (void)execute("/cdinit");
    print("netinit: could not start /cdinit\n");
    return 2;
}
