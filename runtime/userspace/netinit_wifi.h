/* SPDX-License-Identifier: GPL-2.0-only */
/* The wireless part of /netinit; included by netinit.c and nothing else.
 *
 * To the Amiga a wireless card is the wire that an Ethernet card is: a
 * station interface carries Ethernet frames, it may only send them with
 * the card's own hardware address, which is the address the Amiga uses
 * anyway, and Linux has no address on it. So everything in netinit.c holds
 * for it once the card is called eth0. What is different comes before
 * that, and is here:
 *
 *   - Which network, and its passphrase. They are the owner's to give, in
 *     a text file on the boot medium, amithlon/wifi.txt:
 *
 *         ssid=The network's name
 *         password=its passphrase
 *         country=ES
 *
 *     Lines that begin with # or ; are comments. A value may stand in
 *     double quotes, which is the way to give one that begins or ends with
 *     a space. Without password= the network is taken to be an open one;
 *     country= (two letters) is optional and tells the card which
 *     channels the law allows before an access point has said so. The
 *     passphrase is never printed: the log names the network and says
 *     what happened.
 *
 *   - The driver. Wireless drivers are modules, loaded only for a card
 *     that is there: /wifi/drivers, which mkinitramfs.py writes, lists
 *     for each driver the PCI numbers of its cards, its modules in the
 *     order to load them, and the firmware files it may ask for. Those
 *     files are on the boot medium, in amithlon/firmware/, where the
 *     kernel's firmware loader looks because the stick's command line
 *     says firmware_class.path= (mkusb.py). The kernel names the
 *     interface wlan0.
 *
 *   - Joining the network. /wpa_supplicant does it (wifi-build/): it
 *     scans, authenticates, does the WPA2 or WPA3 key exchange, and joins
 *     again by itself when the connection is lost or a nearer access
 *     point of the same network is better. A process of ours stays beside
 *     it for the session, the keeper: it starts it, listens to what it
 *     reports on its control socket and writes that to the log in plain
 *     words (joined, with access point, frequency, signal and kind of
 *     security; wrong passphrase; no such network, with the networks that
 *     are in reach; connection lost; back), and starts it again should it
 *     ever end.
 *
 *   - Cable or wireless. A cable wins: a wired card that has a link when
 *     this stage runs, or gets one within a few seconds, is the Amiga's
 *     network as it always was, and the wireless card is left alone. With
 *     no wired card, or one without a link, the wireless card is renamed
 *     eth0 (a wired one that had the name is set aside as cable0) and the
 *     network joined. That choice is made once; the Amiga's driver then
 *     holds the interface for the session.
 *
 * None of this holds the boot up: the choice, the joining and the DHCP
 * exchange after it happen in the child that netinit leaves behind. When
 * the network is not joined within amithlon.net_wait seconds, the Amiga
 * is told "nocard", which to its script means "not yet": the TCP/IP stack
 * starts with its loopback interface and takes the address whenever the
 * network is there, be it a minute or an hour later.
 *
 * Kernel command line:
 *
 *   amithlon.wifi=off          leave wireless cards alone
 *   amithlon.wifi_rig=...      for the tests: /wifirig builds a wireless
 *                              network of software radios first
 *                              (wifi_rig.c). The program is in the test
 *                              image only
 */

#define WIFI_SETTINGS "/medium/amithlon/wifi.txt"
#define WIFI_FIRMWARE "/medium/amithlon/firmware/"
#define WIFI_TABLE "/wifi/drivers"
#define WIFI_SUPPLICANT "/wpa_supplicant"
#define WIFI_CONFIGURATION "/wifi/wpa.conf"
/* wpa_supplicant makes this directory and, in it, a socket named after the
 * interface. */
#define WIFI_CONTROL "/wifi/control"
/* The keeper's word to the child that asks for the Amiga's address: this
 * file is there while the network is joined. The other one is there if
 * the keeper cannot tell, because wpa_supplicant does not report to it;
 * the interface's own state has to do then. */
#define WIFI_JOINED "/wifi/joined"
#define WIFI_UNREPORTED "/wifi/unreported"

/* How long a wired card that is there gets to report a link before the
 * wireless card is taken, and how long a wireless driver gets to make its
 * interface (it loads the card's firmware first). */
#define WIFI_CABLE_WAIT_MS 5000
#define WIFI_CARD_WAIT_MS 20000

#define AF_UNIX 1

struct wifi {
    unsigned char name[32];         /* the network's name (SSID) is bytes, not text */
    unsigned int name_length;
    char shown[40];                 /* the name as the log shows it */
    char password[132];
    unsigned int password_length;
    char country[3];
};

struct sockaddr_un {
    unsigned short family;
    char path[108];
};

/* What print() is, for lines longer than the 255 characters that takes. */
__attribute__((format(printf, 1, 2)))
static void tell(const char *line, ...)
{
    char text[768];
    va_list arguments;
    unsigned int length;

    va_start(arguments, line);
    length = format_list(text, sizeof(text), line, arguments);
    va_end(arguments);
    (void)sys(__NR_write, 1, text, length);
}

static long read_whole(const char *path, char *text, unsigned long size)
{
    long fd = sys(__NR_open, path, 0 /* O_RDONLY */), length, total = 0;

    if (fd < 0) return fd;
    while ((unsigned long)total + 1 < size &&
           (length = sys(__NR_read, fd, text + total, size - 1 - (unsigned long)total)) > 0)
        total += length;
    (void)sys(__NR_close, fd);
    text[total] = 0;
    return total;
}

/* Cuts the next line off a text: returns it, without its line end, and
 * moves *text behind it. Null when the text is used up. */
static char *next_line(char **text)
{
    char *line = *text, *end = line;

    if (!*line) return 0;
    while (*end && *end != '\n') ++end;
    *text = *end ? end + 1 : end;
    while (end > line && (end[-1] == '\r' || end[-1] == ' ' || end[-1] == '\t')) --end;
    *end = 0;
    while (*line == ' ' || *line == '\t') ++line;
    return line;
}

/* "word rest": returns rest if the line begins with that word. */
static char *after_word(char *line, const char *word)
{
    while (*word && *line == *word) {
        ++line;
        ++word;
    }
    if (*word || (*line != ' ' && *line != '\t' && *line != '=')) return 0;
    while (*line == ' ' || *line == '\t') ++line;
    return line;
}

static unsigned int text_length(const char *text)
{
    unsigned int length = 0;

    while (text[length]) ++length;
    return length;
}

static int text_starts(const char *text, const char *start)
{
    while (*start && *text == *start) {
        ++text;
        ++start;
    }
    return !*start;
}

static int file_there(const char *path)
{
    long fd = sys(__NR_open, path, 0 /* O_RDONLY */);

    if (fd >= 0) (void)sys(__NR_close, fd);
    return fd >= 0;
}

static void file_make(const char *path)
{
    long fd = sys(__NR_open, path, 0x41 /* O_WRONLY | O_CREAT */, 0600);

    if (fd >= 0) (void)sys(__NR_close, fd);
}

/* --- the owner's file ------------------------------------------------------------ */

/* The value of "key = value" if the line is for that key: without the
 * spaces around it and without the double quotes it may stand in. */
static char *setting(char *line, const char *key)
{
    char *value = after_word(line, key);
    unsigned int length;

    if (!value || *value++ != '=') return 0;
    while (*value == ' ' || *value == '\t') ++value;
    length = text_length(value);
    if (length >= 2 && value[0] == '"' && value[length - 1] == '"') {
        value[length - 1] = 0;
        ++value;
    }
    return value;
}

/* Reads amithlon/wifi.txt. Returns 1 if it names a network that can be
 * tried; if not, "why" says what is wrong with it. */
static int wifi_read(struct wifi *wifi, const char **why)
{
    static char text[4096];
    char *at = text, *line, *value;
    unsigned int used = 0;

    *wifi = (struct wifi){.name_length = 0};
    if (read_whole(WIFI_SETTINGS, text, sizeof(text)) < 0) {
        *why = "there is no amithlon/wifi.txt on the boot medium to name a network";
        return 0;
    }
    /* The mark some editors put at the start of a text file. */
    if (text_starts(at, "\xef\xbb\xbf")) at += 3;
    while ((line = next_line(&at))) {
        if ((value = setting(line, "ssid"))) {
            if (text_length(value) > sizeof(wifi->name)) {
                *why = "ssid= in amithlon/wifi.txt is longer than the 32 bytes a network's name can have";
                return 0;
            }
            wifi->name_length = text_length(value);
            memcpy(wifi->name, value, wifi->name_length);
        } else if ((value = setting(line, "password"))) {
            if (text_length(value) >= sizeof(wifi->password)) {
                *why = "password= in amithlon/wifi.txt is too long";
                return 0;
            }
            wifi->password_length = text_length(value);
            memcpy(wifi->password, value, wifi->password_length + 1);
        } else if ((value = setting(line, "country"))) {
            if (value[0] && value[1] && !value[2]) {
                wifi->country[0] = (char)(value[0] & ~0x20);
                wifi->country[1] = (char)(value[1] & ~0x20);
            }
        }
    }
    if (!wifi->name_length) {
        *why = "amithlon/wifi.txt on the boot medium names no network (ssid= is empty)";
        return 0;
    }
    /* For the log: no control characters, and no quote inside the quotes. */
    for (unsigned int i = 0; i < wifi->name_length && used + 1 < sizeof(wifi->shown); ++i)
        wifi->shown[used++] = wifi->name[i] < ' ' || wifi->name[i] == '"' || wifi->name[i] == 127
                                  ? '?' : (char)wifi->name[i];
    wifi->shown[used] = 0;
    return 1;
}

/* --- drivers ------------------------------------------------------------------------ */

/* The vendor and device numbers of the cards on the PCI bus, from the list
 * the kernel keeps in /proc: the second field of each line, eight
 * hexadecimal digits. */
static unsigned int pci_cards(unsigned int *cards, unsigned int most)
{
    static char text[32768];
    char *at = text, *line;
    unsigned int count = 0;

    if (read_whole("/proc/bus/pci/devices", text, sizeof(text)) <= 0) return 0;
    while ((line = next_line(&at)) && count < most) {
        unsigned int number = 0, digits = 0;

        while (*line && *line != '\t') ++line;
        if (*line) ++line;
        for (; digits < 8; ++digits, ++line) {
            unsigned int c = (unsigned char)*line | 0x20;

            if (c >= '0' && c <= '9') number = number << 4 | (c - '0');
            else if (c >= 'a' && c <= 'f') number = number << 4 | (c - 'a' + 10);
            else break;
        }
        if (digits == 8) cards[count++] = number;
    }
    return count;
}

/* Is this firmware file on the boot medium, as it is or compressed? A name
 * with a * in it stands for a whole directory and is not looked for. */
static int firmware_there(const char *name)
{
    static const char *const endings[] = {"", ".zst", ".xz"};

    for (unsigned int i = 0; i < sizeof(endings) / sizeof(endings[0]); ++i) {
        char path[256];
        long fd;

        (void)format(path, sizeof(path), WIFI_FIRMWARE "%s%s", name, endings[i]);
        if ((fd = sys(__NR_open, path, 0 /* O_RDONLY */)) >= 0) {
            (void)sys(__NR_close, fd);
            return 1;
        }
    }
    return 0;
}

/* Goes through /wifi/drivers and, for each driver that has a card on the
 * PCI bus, says so and (if "load") loads its modules. Returns the number
 * of such drivers. The file is made of blocks, each in this order:
 *
 *     driver mt7921e
 *     id 14c3:7961             one line for each card the driver knows
 *     module /wifi/mt76.ko     in the order to load them
 *     firmware mediatek/WIFI_RAM_CODE_MT7961_1.bin
 *
 * A module that two drivers share is loaded once; the second time the
 * kernel says that it is there already.
 */
static int wifi_drivers(int load)
{
    static char text[32768];
    unsigned int cards[64], count = pci_cards(cards, 64), named = 0, found = 0;
    char *at = text, *line, *value, driver[32] = "";
    int wanted = 0, drivers = 0;

    if (read_whole(WIFI_TABLE, text, sizeof(text)) <= 0) return 0;
    for (;;) {
        line = next_line(&at);
        /* The end of a block: was any of its firmware files there? */
        if ((!line || after_word(line, "driver")) && wanted && load && named && !found)
            tell("netinit: Wi-Fi: none of the firmware files that driver %s may ask for is in "
                 "amithlon/firmware on the boot medium; the card will not start without its file "
                 "(the kernel names it: \"Direct firmware load for ... failed\")\n", driver);
        if (!line) break;
        if ((value = after_word(line, "driver"))) {
            (void)format(driver, sizeof(driver), "%s", value);
            wanted = 0;
            named = found = 0;
        } else if ((value = after_word(line, "id")) && !wanted) {
            unsigned int number = 0;

            for (; *value; ++value) {
                unsigned int c = (unsigned char)*value;

                if (c >= '0' && c <= '9') number = number << 4 | (c - '0');
                else if (c >= 'a' && c <= 'f') number = number << 4 | (c - 'a' + 10);
            }
            for (unsigned int i = 0; i < count && !wanted; ++i)
                if (cards[i] == number) {
                    if (!load)  /* said once, in the first pass that only looks */
                        tell("netinit: Wi-Fi: wireless card %x:%x on the PCI bus, driver %s\n", number >> 16,
                             number & 0xffff, driver);
                    wanted = 1;
                    ++drivers;
                }
        } else if ((value = after_word(line, "module")) && wanted && load) {
            long result = load_module(value, "");

            if (result && result != -EEXIST)
                tell("netinit: Wi-Fi: could not load %s (error %ld)\n", value, -result);
        } else if ((value = after_word(line, "firmware")) && wanted && load) {
            int pattern = 0;

            for (const char *c = value; *c; ++c) pattern |= *c == '*';
            if (!pattern) {
                ++named;
                found += (unsigned int)firmware_there(value);
            }
        }
    }
    return drivers;
}

/* The first wireless interface, by the name the kernel gives every one of
 * them and that nothing here changes before this is asked. Returns 1 and
 * its name. */
static int wifi_interface(long fd, char *name)
{
    for (int index = 1; index <= MAX_INTERFACES; ++index) {
        struct ifreq request = {.index = index};

        if (sys(__NR_ioctl, fd, SIOCGIFNAME, &request) == 0 && text_starts(request.name, "wlan")) {
            memcpy(name, request.name, sizeof(request.name));
            return 1;
        }
    }
    return 0;
}

/* --- wpa_supplicant ------------------------------------------------------------------ */

/* Starts a program with arguments; returns its process number. */
static long start_program(const char *const *arguments)
{
    static const char *const environment[] = {0};
    long pid = sys(__NR_fork);

    if (pid == 0) {
        (void)sys(__NR_execve, arguments[0], arguments, environment);
        tell("netinit: could not start %s\n", arguments[0]);
        (void)sys(__NR_exit, 127);
    }
    return pid;
}

/* Writes the file that tells wpa_supplicant which network to join. The
 * name goes in as hexadecimal digits, so that any name can be written;
 * the passphrase in double quotes, of which wpa_supplicant takes the first
 * and the last on the line, so that it may contain quotes too.
 *
 * Which kind of security is the access point's to say; the file allows
 * WPA2 and WPA3 with the one passphrase, protected management frames
 * where the access point has them. A passphrase that WPA2 could not have
 * (shorter than 8 characters or longer than 63) can only be WPA3's; 64
 * hexadecimal digits are a WPA2 key as such.
 */
static int wifi_configuration(const struct wifi *wifi)
{
    struct text text = {.used = 0};
    unsigned int length = wifi->password_length, hexadecimal = length == 64;
    long fd;

    for (unsigned int i = 0; i < length && hexadecimal; ++i) {
        char c = (char)(wifi->password[i] | 0x20);

        hexadecimal = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    }
    add(&text, "ctrl_interface=" WIFI_CONTROL "\nsae_pwe=2\n");
    if (wifi->country[0]) add(&text, "country=%s\n", wifi->country);
    add(&text, "network={\nscan_ssid=1\nssid=");
    for (unsigned int i = 0; i < wifi->name_length; ++i)
        add(&text, "%s%x", wifi->name[i] < 16 ? "0" : "", wifi->name[i]);
    if (!length)
        add(&text, "\nkey_mgmt=NONE\n");
    else if (hexadecimal)
        add(&text, "\nkey_mgmt=WPA-PSK WPA-PSK-SHA256\nieee80211w=1\npsk=%s\n", wifi->password);
    else if (length < 8 || length > 63)
        add(&text, "\nkey_mgmt=SAE\nieee80211w=2\nsae_password=\"%s\"\n", wifi->password);
    else
        add(&text, "\nkey_mgmt=WPA-PSK WPA-PSK-SHA256 SAE\nieee80211w=1\npsk=\"%s\"\n", wifi->password);
    add(&text, "}\n");

    fd = sys(__NR_open, WIFI_CONFIGURATION, 0x241 /* O_WRONLY | O_CREAT | O_TRUNC */, 0600);
    if (fd < 0 || sys(__NR_write, fd, text.bytes, text.used) != (long)text.used || sys(__NR_close, fd)) {
        tell("netinit: Wi-Fi: could not write " WIFI_CONFIGURATION "\n");
        return 0;
    }
    return 1;
}

/* A socket to wpa_supplicant's control interface: datagrams over a Unix
 * socket, each side with a name of its own. Returns -1 while there is no
 * wpa_supplicant listening. */
static long control_open(const char *own)
{
    struct sockaddr_un here = {.family = AF_UNIX}, there = {.family = AF_UNIX, .path = WIFI_CONTROL "/eth0"};
    long fd = sys(__NR_socket, AF_UNIX, SOCK_DGRAM, 0);

    if (fd < 0) return -1;
    (void)format(here.path, sizeof(here.path), "%s", own);
    (void)sys(__NR_unlink, own);
    if (sys(__NR_bind, fd, &here, sizeof(here)) || sys(__NR_connect, fd, &there, sizeof(there))) {
        (void)sys(__NR_close, fd);
        return -1;
    }
    return fd;
}

/* Sends a command and waits two seconds for its answer, which is returned
 * as text. What begins with < is an event, not an answer. */
static int control_ask(long fd, const char *command, char *answer, unsigned long size)
{
    long until = now_ms() + 2000, left;

    answer[0] = 0;
    if (fd < 0 || sys(__NR_sendto, fd, command, text_length(command), 0, 0, 0) < 0) return 0;
    while ((left = until - now_ms()) > 0) {
        struct pollfd wait = {.fd = (int)fd, .events = 1 /* POLLIN */};
        long length;

        if (sys(__NR_poll, &wait, 1, left) <= 0) continue;
        length = sys(__NR_recvfrom, fd, answer, size - 1, 0, 0, 0);
        if (length <= 0) return 0;
        answer[length] = 0;
        if (answer[0] != '<') return 1;
    }
    answer[0] = 0;
    return 0;
}

/* The value of "key=value" in an answer made of such lines, or "?" */
static void answer_value(const char *answer, const char *key, char *value, unsigned long size)
{
    (void)format(value, (unsigned int)size, "?");
    for (const char *line = answer; *line;) {
        unsigned long matched = 0, used = 0;

        while (key[matched] && line[matched] == key[matched]) ++matched;
        if (!key[matched] && line[matched] == '=') {
            for (line += matched + 1; *line && *line != '\n' && used + 1 < size; ++line)
                value[used++] = *line;
            value[used] = 0;
            return;
        }
        while (*line && *line != '\n') ++line;
        if (*line) ++line;
    }
}

/* The value of " key=value" inside the one line of an event. */
static void event_value(const char *event, const char *key, char *value, unsigned long size)
{
    (void)format(value, (unsigned int)size, "?");
    for (; *event; ++event) {
        unsigned long matched = 0, used = 0;

        if (*event != ' ') continue;
        while (key[matched] && event[1 + matched] == key[matched]) ++matched;
        if (key[matched] || event[1 + matched] != '=') continue;
        for (event += matched + 2; *event && *event != ' ' && *event != '\n' && used + 1 < size; ++event)
            value[used++] = *event;
        value[used] = 0;
        return;
    }
}

/* What the keeper remembers between two events. */
struct keeper {
    const struct wifi *wifi;
    long commands;                  /* the socket that questions are asked on */
    long since;                     /* when the search that is going on began */
    int joined, ever;               /* on the network now; has been at least once */
    int misses;                     /* scans in a row that did not find it */
    int said_missing, said_refused, said_rejected;
    int passed;                     /* lines of wpa_supplicant's own passed on in this search */
    char access_point[20];
};

/* "joined": where, and how good. */
static void say_joined(struct keeper *keeper)
{
    char status[2048], signal[512], access_point[20], frequency[12], level[12], security[32], cipher[24];
    const char *kind = "";

    (void)control_ask(keeper->commands, "STATUS", status, sizeof(status));
    (void)control_ask(keeper->commands, "SIGNAL_POLL", signal, sizeof(signal));
    answer_value(status, "bssid", access_point, sizeof(access_point));
    answer_value(status, "freq", frequency, sizeof(frequency));
    answer_value(status, "key_mgmt", security, sizeof(security));
    answer_value(status, "pairwise_cipher", cipher, sizeof(cipher));
    answer_value(signal, "RSSI", level, sizeof(level));
    if (text_equal(security, "SAE")) kind = " (WPA3)";
    if (text_equal(security, "NONE")) kind = " (an open network: nothing is encrypted)";
    if (keeper->joined && !text_equal(access_point, keeper->access_point))
        tell("netinit: Wi-Fi: moved to access point %s of \"%s\": %s MHz, signal %s dBm\n", access_point,
             keeper->wifi->shown, frequency, level);
    else
        tell("netinit: Wi-Fi: %s \"%s\" after %ld s: access point %s, %s MHz, signal %s dBm, security "
             "%s%s, cipher %s\n", keeper->ever ? "back on" : "joined", keeper->wifi->shown,
             (now_ms() - keeper->since + 500) / 1000, access_point, frequency, level, security, kind,
             cipher);
    (void)format(keeper->access_point, sizeof(keeper->access_point), "%s", access_point);
    file_make(WIFI_JOINED);
    keeper->joined = keeper->ever = 1;
    keeper->misses = keeper->said_missing = keeper->said_refused = keeper->said_rejected = 0;
    keeper->passed = 0;
}

/* "no such network", with the networks that are in reach: a name that is
 * nearly the one in the file is seen at a glance. The answer to
 * SCAN_RESULTS is a heading and then one line for each network, strongest
 * first as a rule: access point, frequency, signal, properties and name,
 * with tabs between. wpa_supplicant remembers a network for a while after
 * it has gone, so the one that was just lost may still be in that list,
 * and is left out here.
 */
static void say_missing(struct keeper *keeper)
{
    static char results[4096];
    struct text text = {.used = 0};
    char *at = results, *line;
    int shown = 0;

    (void)control_ask(keeper->commands, "SCAN_RESULTS", results, sizeof(results));
    (void)next_line(&at);
    while ((line = next_line(&at)) && shown < 8) {
        char *field[5];
        int fields = 0;

        for (field[fields++] = line; *line && fields < 5; ++line)
            if (*line == '\t') {
                *line = 0;
                field[fields++] = line + 1;
            }
        if (fields < 5 || !field[4][0]) continue;       /* a network that hides its name */
        if (text_equal(field[4], keeper->wifi->shown)) continue;
        add(&text, "%s\"%s\" %s MHz %s dBm", shown++ ? ", " : "netinit: Wi-Fi: in reach: ", field[4], field[1],
            field[2]);
    }
    if (keeper->ever)
        tell("netinit: Wi-Fi: \"%s\" is no longer in reach; still looking\n", keeper->wifi->shown);
    else
        tell("netinit: Wi-Fi: no network named \"%s\" is in reach; still looking (names are told apart "
             "by capital and small letters)\n", keeper->wifi->shown);
    if (keeper->ever) {
        /* The owner knows the neighbourhood by now. */
    } else if (shown) {
        add(&text, "\n");
        (void)sys(__NR_write, 1, text.bytes, text.used);
    } else {
        tell("netinit: Wi-Fi: no network at all is in reach (the radio switched off? out of range?)\n");
    }
    keeper->said_missing = 1;
}

/* One line that wpa_supplicant reports: "<3>CTRL-EVENT-CONNECTED - ...". */
static void wifi_event(struct keeper *keeper, const char *event)
{
    /* What comes with every scan and every beacon that changes. */
    static const char *const ignored[] = {"CTRL-EVENT-SCAN-", "CTRL-EVENT-BSS-", "CTRL-EVENT-SIGNAL-CHANGE",
                                          "CTRL-EVENT-SUBNET-STATUS-UPDATE", "CTRL-EVENT-BEACON-LOSS",
                                          "CTRL-EVENT-SSID-REENABLED", "WPS-", "Unknown event",
                                          "PMKSA-CACHE-", "Added BSSID", "Removed BSSID", "BSSID "};
    char value[32];

    if (*event == '<') {
        while (*event && *event != '>') ++event;
        if (*event) ++event;
    }
    if (text_starts(event, "CTRL-EVENT-CONNECTED")) {
        say_joined(keeper);
    } else if (text_starts(event, "CTRL-EVENT-DISCONNECTED")) {
        if (keeper->joined) {
            event_value(event, "reason", value, sizeof(value));
            tell("netinit: Wi-Fi: the connection to \"%s\" is lost (reason %s); looking for the network "
                 "again\n", keeper->wifi->shown, value);
            (void)sys(__NR_unlink, WIFI_JOINED);
            keeper->joined = 0;
            keeper->since = now_ms();
        }
    } else if (text_starts(event, "CTRL-EVENT-NETWORK-NOT-FOUND")) {
        /* Not at the first scan that misses it: one scan can miss anything. */
        if (++keeper->misses >= 2 && !keeper->said_missing) say_missing(keeper);
    } else if (text_starts(event, "CTRL-EVENT-SSID-TEMP-DISABLED") ||
               text_starts(event, "WPA: 4-Way Handshake failed")) {
        event_value(event, "reason", value, sizeof(value));
        if (text_starts(event, "WPA:") || text_equal(value, "WRONG_KEY")) {
            if (!keeper->said_refused)
                tell("netinit: Wi-Fi: \"%s\" was found, and its access point does not accept the "
                     "passphrase: check password= in amithlon/wifi.txt. Trying again from time to "
                     "time\n", keeper->wifi->shown);
            keeper->said_refused = 1;
        } else if (!keeper->said_rejected && !keeper->said_refused) {
            tell("netinit: Wi-Fi: \"%s\" was found, and joining it fails (%s): a wrong passphrase, an "
                 "access point that lets no new device in, or a signal too weak. Trying again from "
                 "time to time\n", keeper->wifi->shown, value);
            keeper->said_rejected = 1;
        }
    } else {
        for (unsigned int i = 0; i < sizeof(ignored) / sizeof(ignored[0]); ++i)
            if (text_starts(event, ignored[i])) return;
        /* The steps of joining, and anything not provided for here, as
         * wpa_supplicant says it: a dozen lines for each search, so that
         * an attempt that is repeated for hours does not fill the log. */
        if (keeper->passed++ < 12) tell("netinit: Wi-Fi: wpa_supplicant: %s\n", event);
    }
}

/* The keeper: runs wpa_supplicant on eth0 for as long as the machine runs
 * and reports. Does not return.
 */
__attribute__((noreturn))
static void wifi_keep(const struct wifi *wifi)
{
    static const char *const arguments[] = {WIFI_SUPPLICANT, "-q", "-D", "nl80211", "-i", "eth0", "-c",
                                            WIFI_CONFIGURATION, 0};
    struct keeper keeper = {.wifi = wifi, .commands = -1};
    int failures = 0;

    for (;;) {
        long pid = wifi_configuration(wifi) ? start_program(arguments) : -1, events = -1, started = now_ms();
        int status = 0;

        if (pid < 0) (void)sys(__NR_exit, 1);
        (void)sys(__NR_unlink, WIFI_JOINED);
        (void)sys(__NR_unlink, WIFI_UNREPORTED);
        keeper.since = started;
        keeper.joined = 0;
        /* Its socket is there when it has read its file and found the card. */
        while (events < 0 && now_ms() - started < 10000 &&
               sys(__NR_wait4, pid, &status, 1 /* WNOHANG */, 0) == 0) {
            sleep_ms(100);
            events = control_open("/wifi/keeper-events");
        }
        /* The passphrase is in that file and need not stay there. */
        (void)sys(__NR_unlink, WIFI_CONFIGURATION);
        if (events >= 0) {
            char answer[16];

            keeper.commands = control_open("/wifi/keeper-commands");
            if (!control_ask(events, "ATTACH", answer, sizeof(answer)) || !text_starts(answer, "OK")) {
                (void)sys(__NR_close, events);
                events = -1;
            }
        }
        if (events < 0 && sys(__NR_wait4, pid, &status, 1 /* WNOHANG */, 0) == 0) {
            tell("netinit: Wi-Fi: wpa_supplicant does not report what it does; the log will not say "
                 "whether the network was joined\n");
            file_make(WIFI_UNREPORTED);
        }
        while (sys(__NR_wait4, pid, &status, 1 /* WNOHANG */, 0) == 0) {
            struct pollfd wait = {.fd = (int)events, .events = 1 /* POLLIN */};
            char event[512];
            long length;

            if (events < 0) {
                sleep_ms(1000);
            } else if (sys(__NR_poll, &wait, 1, 1000) > 0 &&
                       (length = sys(__NR_recvfrom, events, event, sizeof(event) - 1, 0, 0, 0)) > 0) {
                event[length] = 0;
                wifi_event(&keeper, event);
            }
        }
        if (events >= 0) (void)sys(__NR_close, events);
        if (keeper.commands >= 0) (void)sys(__NR_close, keeper.commands);
        keeper.commands = -1;
        /* It is not meant to end. One that ran for a while is started
         * again; one that ends at once three times over is given up. */
        failures = now_ms() - started < 30000 ? failures + 1 : 0;
        tell("netinit: Wi-Fi: wpa_supplicant has ended (%s %d, after %ld s)%s\n",
             status & 127 ? "signal" : "exit code", status & 127 ? status & 127 : status >> 8 & 255,
             (now_ms() - started) / 1000, failures >= 3 ? "; that is three times in a row, and it is "
             "not started again: no wireless network" : "; starting it again");
        if (failures >= 3) (void)sys(__NR_exit, 1);
        sleep_ms(5000);
    }
}

/* Makes the wireless interface eth0 and starts joining the network.
 * "cable": there is a wired card of that name, without a link, which has
 * to give the name up. Returns 1 if eth0 is now the wireless card.
 */
static int wifi_begin(long fd, const struct wifi *wifi, const char *name, int cable)
{
    struct ifreq request = {.name = "eth0"};
    long result;

    if (cable) {
        if (sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request) == 0) {
            request.flags = (short)(request.flags & ~IFF_UP);
            (void)sys(__NR_ioctl, fd, SIOCSIFFLAGS, &request);
        }
        request = (struct ifreq){.name = "eth0"};
        memcpy(request.new_name, "cable0", 7);
        if (sys(__NR_ioctl, fd, SIOCSIFNAME, &request)) {
            tell("netinit: Wi-Fi: the wired card could not give up the name eth0; the wireless card is "
                 "not used\n");
            return 0;
        }
        tell("netinit: the wired card has no link after %d s: it is set aside as cable0, and the "
             "wireless card is the Amiga's\n", WIFI_CABLE_WAIT_MS / 1000);
    }
    request = (struct ifreq){.index = 0};
    memcpy(request.name, name, sizeof(request.name));
    memcpy(request.new_name, "eth0", 5);
    if (sys(__NR_ioctl, fd, SIOCSIFNAME, &request)) {
        tell("netinit: Wi-Fi: the wireless card %s could not be renamed eth0, the name the Amiga's "
             "driver opens\n", name);
        if (cable) {
            /* The wired card has its name back, and is the Amiga's after all. */
            request = (struct ifreq){.name = "cable0"};
            memcpy(request.new_name, "eth0", 5);
            (void)sys(__NR_ioctl, fd, SIOCSIFNAME, &request);
            (void)bring_up();
        }
        return 0;
    }
    tell("netinit: Wi-Fi: the kernel calls the wireless card %s; it is now eth0, the name the Amiga's "
         "driver opens\n", name);
    request = (struct ifreq){.name = "eth0"};
    (void)sys(__NR_ioctl, fd, SIOCGIFFLAGS, &request);
    request.flags = (short)(request.flags | IFF_UP);
    result = sys(__NR_ioctl, fd, SIOCSIFFLAGS, &request);
    if (result == -ERFKILL)
        tell("netinit: Wi-Fi: the card's radio is switched off (the laptop's wireless key or switch, "
             "or \"flight mode\" left on by another system); the network is joined when it is "
             "switched on\n");
    else if (result)
        tell("netinit: Wi-Fi: the wireless card could not be switched on (error %ld)\n", -result);
    else
        describe(fd);
    tell("netinit: Wi-Fi: looking for the network \"%s\"%s%s\n", wifi->shown,
         wifi->country[0] ? ", by the rules of country " : "", wifi->country);
    if (sys(__NR_fork) == 0) wifi_keep(wifi);
    return 1;
}

/* Runs before anything else of the network: is there a wireless card, and
 * a network to join with it? Loads the card's driver if so. Returns 1 if
 * the wireless network is to be tried.
 */
static int wifi_prepare(struct wifi *wifi)
{
    static const char *const rig[] = {"/wifirig", 0};
    char option[8] = "", name[16];
    const char *why = "";
    long fd;
    int interface;

    if (boot_option("amithlon.wifi_rig")) {
        int status;
        long pid = start_program(rig);

        if (pid > 0) (void)sys(__NR_wait4, pid, &status, 0, 0);
    }
    (void)boot_option_value("amithlon.wifi", option, sizeof(option));
    if (text_equal(option, "off")) {
        tell("netinit: amithlon.wifi=off: wireless cards are left alone\n");
        return 0;
    }
    /* A card with a driver here, or an interface that is there already
     * (the software radios of the tests). Without either, nothing is said. */
    fd = sys(__NR_socket, AF_INET, SOCK_DGRAM, 0);
    interface = fd >= 0 && wifi_interface(fd, name);
    if (fd >= 0) (void)sys(__NR_close, fd);
    if (!wifi_drivers(0) && !interface) return 0;
    if (!wifi_read(wifi, &why)) {
        tell("netinit: Wi-Fi: %s; the wireless card is not used\n", why);
        return 0;
    }
    if ((fd = sys(__NR_open, WIFI_SUPPLICANT, 0 /* O_RDONLY */)) < 0) {
        tell("netinit: Wi-Fi: this system was built without " WIFI_SUPPLICANT " (\"make wifi\"); the "
             "wireless card is not used\n");
        return 0;
    }
    (void)sys(__NR_close, fd);
    (void)wifi_drivers(1);
    return 1;
}

/* Has eth0, the wireless card, joined its network? The interface has a
 * link then; but it also says so for a moment when it has just been
 * switched on and the kernel has not looked yet, so the keeper's word is
 * what counts.
 */
static int wifi_joined(long fd)
{
    struct ifreq request;

    return (interface_flags(fd, &request) & IFF_RUNNING) &&
           (file_there(WIFI_JOINED) || file_there(WIFI_UNREPORTED));
}

enum { NOTHING, CABLE, WIRELESS };

/* Decides which card is the Amiga's, in the child that netinit leaves
 * behind. "cable": a wired card is there, as eth0 and up. Returns CABLE
 * when eth0 is a wired card that is to be used as ever, WIRELESS when it
 * is now the wireless one, and NOTHING when there is no card at all.
 */
static int wifi_or_cable(const struct wifi *wifi, int cable)
{
    long start = now_ms(), cable_since = start, fd = sys(__NR_socket, AF_INET, SOCK_DGRAM, 0);
    int choice = -1;

    if (fd < 0) return cable ? CABLE : NOTHING;
    while (choice < 0) {
        struct ifreq request;
        char name[16];
        long now = now_ms();

        /* A USB network adapter that the kernel finds a little late. */
        if (!cable && bring_up()) {
            cable = 1;
            cable_since = now;
        }
        if (cable && (interface_flags(fd, &request) & IFF_RUNNING)) {
            tell("netinit: eth0 has a link: the cable is the Amiga's network, and the wireless card "
                 "is not used\n");
            choice = CABLE;
        } else if (wifi_interface(fd, name)) {
            if (!cable || now - cable_since >= WIFI_CABLE_WAIT_MS)
                choice = wifi_begin(fd, wifi, name, cable) ? WIRELESS : cable ? CABLE : NOTHING;
        } else if (now - start >= WIFI_CARD_WAIT_MS) {
            tell("netinit: Wi-Fi: the wireless card's driver has made no interface in %d s (the kernel's "
                 "own lines say why: a firmware file that is not on the boot medium, as a rule); going "
                 "on without it\n", WIFI_CARD_WAIT_MS / 1000);
            choice = cable ? CABLE : NOTHING;
        }
        if (choice < 0) sleep_ms(200);
    }
    (void)sys(__NR_close, fd);
    return choice;
}
