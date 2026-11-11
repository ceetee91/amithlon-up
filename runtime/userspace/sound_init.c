// SPDX-License-Identifier: GPL-2.0-only
/* Init stage: give the emulator a Linux sound card behind the old OSS API.
 *
 * Amithlon's Linux-backed AHI driver (DEVS:AHI/amithlon.audio with its x86
 * half amithlon.elf) opens /dev/dsp0 and /dev/mixer0 from inside the
 * emulator process and talks OSS to them: SNDCTL_DSP_* ioctls, an mmap of
 * the playback buffer and SNDCTL_DSP_GETOPTR polling from a helper thread.
 * A modern kernel still offers that interface through ALSA's OSS emulation.
 *
 * The drivers of the sound cards are built into the kernel (HD Audio with
 * its codecs, USB sound, and the AC97 card QEMU has by default), so a card
 * appears by itself. What is left to do here, in this order:
 *
 *  1. Wait until every sound device that has a driver has become a card.
 *  2. Look at what there is: cards, their outputs (PCM devices) and the
 *     state of their sockets, and choose one output. A real machine often
 *     has several: the HDMI outputs of the graphics card, the analog codec
 *     of the mainboard, a USB headset.
 *  3. Switch that card's outputs on and set their volume. ALSA starts
 *     every control muted or at zero and expects a program to restore a
 *     saved state; there is no such program here.
 *  4. Load the two OSS emulation modules, telling snd-pcm-oss which PCM
 *     device of the card is to be its /dev/dsp, and make /dev/dsp0 and
 *     /dev/mixer0 the nodes of that card. OSS numbers its devices by
 *     card: 14:(16 * card + 3) is the dsp and 14:(16 * card) the mixer.
 *  5. Configure the emulation for the emulator (below).
 *
 * Everything found and done is printed, because on a real machine the log
 * is all there is to go by when it stays silent; docs/REAL_HARDWARE.md says
 * how to read it.
 *
 * Kernel command line:
 *
 *   amithlon.sound=off       no sound card for the Amiga
 *   amithlon.sound=C or C,D  use card C, and its PCM device D
 *   amithlon.sound=analog, usb, hdmi or digital
 *                            prefer an output of that kind
 *   amithlon.volume=N        the card's main volume: 100 is 0 dB, each
 *                            percent less half a decibel. Without it the
 *                            Amiga sets the volume, to full. The USB
 *                            stick's configuration has 80.
 *   amithlon.sound_wait=N    seconds to wait for cards in step 1 (default 8)
 *
 * Nothing here is fatal. Without a sound card opening /dev/dsp0 fails with
 * ENODEV and AmigaOS simply has no "Amithlon" audio modes that work. Either
 * way /netinit is started next.
 *
 * An Intel HD Audio controller whose only codec is the one for HDMI/DP
 * becomes no card here: that codec needs i915, which /coreinit loads later.
 * /coreinit then gives the controller to its driver again and starts this
 * program once more, as "/soundinit late", which does all of the above and
 * returns to it (sound_after_graphics() in core_init.c).
 *
 * The HDMI/DP outputs of an NVIDIA card say "nothing connected" until
 * nouveau, also loaded by /coreinit, has told them of the monitor. When
 * one then takes sound, /coreinit unloads the OSS emulation and starts
 * "/soundinit late" as well (sound_after_nouveau()). An analog output
 * with something in a socket still comes first; amithlon.sound=hdmi
 * puts the monitor first.
 */
#include "alsa_control.h"

#define OSS_MAJOR 14
#define MAX_CARDS 32

/* --- small helpers ---------------------------------------------------------- */

struct directory_entry {
    unsigned long inode;
    long offset;
    unsigned short length;
    unsigned char type;
    char name[];
};

static int exists(const char *path)
{
    char status[144];        /* struct stat */

    return sys(__NR_stat, path, status) == 0;
}

/* --- step 1: wait for the cards --------------------------------------------- */

/* The cards that are complete, as a bit each. /proc/asound/cards has two
 * lines for a card and the first begins with its number and " [". A card
 * is listed there only when all of its devices and controls exist. */
static unsigned int cards_registered(void)
{
    char text[4096];
    unsigned int cards = 0;
    long length = read_text("/proc/asound/cards", text, sizeof(text));

    for (long at = 0; at < length;) {
        unsigned int number = 0;
        long digit = at;

        while (text[digit] == ' ')
            ++digit;
        at = digit;
        while (text[digit] >= '0' && text[digit] <= '9')
            number = number * 10 + (unsigned int)(text[digit++] - '0');
        if (digit > at && text[digit] == ' ' && text[digit + 1] == '[' && number < MAX_CARDS)
            cards |= 1u << number;
        while (at < length && text[at] != '\n')
            ++at;
        ++at;
    }
    return cards;
}

/* How many entries of a /sys/bus/.../devices directory are sound devices
 * that a driver has taken: PCI functions of class "multimedia, audio"
 * (0x0401, AC97 and the like) or "HD Audio" (0x0403), and USB interfaces
 * of class audio, subclass control, of which a USB sound device has one.
 * Each becomes one card, unless its driver gives up later. */
static unsigned int sound_devices(const char *bus, int usb)
{
    char entries[2048], path[160], text[16];
    long directory, size;
    unsigned int count = 0;

    (void)format(path, sizeof(path), "/sys/bus/%s/devices", bus);
    directory = sys(__NR_open, path, 0200000 /* O_RDONLY | O_DIRECTORY */);
    if (directory < 0)
        return 0;
    while ((size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0) {
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            int sound;

            position += entry->length;
            if (entry->name[0] == '.')
                continue;
            if (usb) {
                (void)format(path, sizeof(path), "/sys/bus/usb/devices/%s/bInterfaceClass", entry->name);
                sound = read_text(path, text, sizeof(text)) > 0 && text_starts(text, "01");
                (void)format(path, sizeof(path), "/sys/bus/usb/devices/%s/bInterfaceSubClass", entry->name);
                sound = sound && read_text(path, text, sizeof(text)) > 0 && text_starts(text, "01");
            } else {
                (void)format(path, sizeof(path), "/sys/bus/pci/devices/%s/class", entry->name);
                sound = read_text(path, text, sizeof(text)) > 0 &&
                        (text_starts(text, "0x0401") || text_starts(text, "0x0403"));
            }
            (void)format(path, sizeof(path), "/sys/bus/%s/devices/%s/driver", bus, entry->name);
            if (sound && exists(path))
                ++count;
        }
    }
    (void)sys(__NR_close, directory);
    return count;
}

static unsigned int bits(unsigned int value)
{
    unsigned int count = 0;

    for (; value; value &= value - 1)
        ++count;
    return count;
}

/* Milliseconds since the kernel started. */
static unsigned long uptime_ms(void)
{
    char text[32];
    unsigned long ms = 0;
    const char *digit = text;

    if (read_text("/proc/uptime", text, sizeof(text)) <= 0)
        return ~0UL;
    for (; *digit >= '0' && *digit <= '9'; ++digit)
        ms = ms * 10 + (unsigned long)(*digit - '0');
    ms *= 1000;
    if (digit[0] == '.' && digit[1] >= '0' && digit[1] <= '9' && digit[2] >= '0' && digit[2] <= '9')
        ms += (unsigned long)((digit[1] - '0') * 100 + (digit[2] - '0') * 10);
    return ms;
}

/* The kernel finds the devices on a USB bus one after the other, in its
 * own time, and nothing says when it has seen them all. A machine that
 * has a USB bus is therefore given until this long after the kernel's
 * start; on a real one, where /init has waited for the USB stick, that
 * time has usually passed. */
#define USB_SETTLED_MS 2500
#define LATE_WAIT_MS 3000

/* An HD Audio card registers a moment after its driver has taken the
 * controller, when the codecs have answered, and a USB device when the
 * bus has got to it. Returns the cards there are in the end. */
static unsigned int wait_for_cards(int want_usb, int late)
{
    unsigned long limit = boot_option_number("amithlon.sound_wait", 8) * 1000, waited = 0;
    unsigned int pci, usb, cards;
    int usb_bus = exists("/sys/bus/usb/devices/usb1");

    /* The second time only a controller given to its driver again is
     * awaited, whose codecs answer within a second; one that has none
     * would otherwise hold the start up for the whole time. */
    if (late && limit > LATE_WAIT_MS)
        limit = LATE_WAIT_MS;
    for (;;) {
        pci = sound_devices("pci", 0);
        usb = sound_devices("usb", 1);
        cards = cards_registered();
        if ((bits(cards) >= pci + usb && !(want_usb && !usb) && !(usb_bus && uptime_ms() < USB_SETTLED_MS)) ||
            waited >= limit)
            break;
        sleep_ms(20);
        waited += 20;
    }
    if (pci + usb || cards)
        print("soundinit: %u sound device%s with a driver (%u PCI, %u USB), %u card%s after %lu ms\n",
              pci + usb, pci + usb == 1 ? "" : "s", pci, usb, bits(cards), bits(cards) == 1 ? "" : "s", waited);
    return cards;
}

/* --- step 2: what there is --------------------------------------------------- */

enum kind { ANALOG, USB, HDMI, DIGITAL, KINDS };
static const char *const kind_names[KINDS] = {"analog", "usb", "hdmi", "digital"};

struct card {
    long control;               /* its control device, open; or negative */
    int usb;
    int sockets, connected;     /* analog output sockets that report, and whether one is in use */
    unsigned int hdmi_connected;    /* a bit per PCM device */
};

struct output {
    int card, device, score;
    enum kind kind;
    char name[80];
};

#define NODE "/sound-device"

struct socket_scan {
    struct card *card;
    int number;
};

/* The HD Audio driver reports each socket as a control "... Jack", on or
 * off. A fixed output that cannot report (the speakers of a laptop, the
 * sockets of an old mainboard) is a "... Phantom Jack" that is always on. */
static void socket_control(void *argument, const struct snd_ctl_elem_id *id)
{
    struct socket_scan *scan = argument;
    struct card *card = scan->card;
    const char *name = (const char *)id->name;
    struct snd_ctl_elem_value value;
    int on;

    if (id->iface != SNDRV_CTL_ELEM_IFACE_CARD || text_before(name, " Jack") < 0 ||
        !control_read(card->control, id, &value))
        return;
    on = value.value.integer.value[0] != 0;
    print("soundinit: card %d: %s: %s\n", scan->number, name, on ? "connected" : "nothing connected");
    if (text_has(name, "pcm=")) {
        unsigned int device = 0;
        const char *digit = name;

        while (!text_starts(digit, "pcm="))
            ++digit;
        for (digit += 4; *digit >= '0' && *digit <= '9'; ++digit)
            device = device * 10 + (unsigned int)(*digit - '0');
        if (on && device < 32)
            card->hdmi_connected |= 1u << device;
    } else if (!text_has(name, "Mic") && !text_has(name, "SPDIF") && !text_starts(name, "Line Jack") &&
               !text_starts(name, "Line Phantom") && !text_has(name, "HDMI")) {
        ++card->sockets;
        card->connected |= on;
    }
}

/* Can this output do what Amithlon's driver asks for? The driver wants
 * 16-bit stereo and maps the card's buffer, and in "direct" mode (below)
 * the OSS emulation converts nothing, so the card has to do exactly that
 * by itself. Most do; a studio interface with 18 channels of 32 bits does
 * not. Asked of the device itself, with the question ALSA programs ask.
 *
 * Returns 2 if it can at 44100 Hz, the rate AHI is set to; 1 if only at
 * other rates, which are returned (the driver then gives AHI the nearest
 * rate, and AHI mixes for that); 0 if not at all; -1 if it could not be
 * asked.
 */
static int output_ability(int card, int device, unsigned int *lowest, unsigned int *highest)
{
    char name[24];
    struct snd_pcm_hw_params ask;
    long fd;
    int able = 0;

    (void)format(name, sizeof(name), "pcmC%dD%dp", card, device);
    fd = open_sound_device(name, NODE);
    if (fd < 0)
        return -1;
    for (int any_rate = 0; any_rate < 2 && !able; ++any_rate) {
        struct snd_interval *channels = &ask.intervals[SNDRV_PCM_HW_PARAM_CHANNELS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];
        struct snd_interval *rate = &ask.intervals[SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL];

        memset(&ask, 0, sizeof(ask));
        for (unsigned int i = 0; i < sizeof(ask.masks) / sizeof(ask.masks[0]); ++i)
            memset(&ask.masks[i], 0xff, sizeof(ask.masks[i]));
        for (unsigned int i = 0; i < sizeof(ask.intervals) / sizeof(ask.intervals[0]); ++i)
            ask.intervals[i].max = ~0u;
        ask.rmask = ~0u;
        ask.info = ~0u;
        memset(&ask.masks[SNDRV_PCM_HW_PARAM_ACCESS - SNDRV_PCM_HW_PARAM_FIRST_MASK], 0, sizeof(ask.masks[0]));
        ask.masks[SNDRV_PCM_HW_PARAM_ACCESS - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0] =
            1u << SNDRV_PCM_ACCESS_MMAP_INTERLEAVED;
        memset(&ask.masks[SNDRV_PCM_HW_PARAM_FORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK], 0, sizeof(ask.masks[0]));
        ask.masks[SNDRV_PCM_HW_PARAM_FORMAT - SNDRV_PCM_HW_PARAM_FIRST_MASK].bits[0] = 1u << SNDRV_PCM_FORMAT_S16_LE;
        channels->min = channels->max = 2;
        channels->integer = 1;
        if (!any_rate) {
            rate->min = rate->max = 44100;
            rate->integer = 1;
        }
        if (sys(__NR_ioctl, fd, SNDRV_PCM_IOCTL_HW_REFINE, &ask) == 0) {
            able = any_rate ? 1 : 2;
            *lowest = rate->min;
            *highest = rate->max;
        }
    }
    (void)sys(__NR_close, fd);
    return able;
}

/* Which kinds an option value asks for; none for a number or nothing. */
static int wanted_kind(const char *choice)
{
    for (int kind = 0; kind < KINDS; ++kind)
        if (text_equal(choice, kind_names[kind]))
            return kind;
    return -1;
}

/* Looks at one card and returns its best output in "best" if that is
 * better than what is there. Outputs of the same score: the first found,
 * so the lowest card and device.
 *
 *   40  analog, with a socket in use or a fixed speaker, or on a card
 *       that cannot tell (AC97, old HD Audio codecs)
 *   30  USB: somebody plugged it in
 *   25  HDMI or DisplayPort with a monitor that takes sound
 *   20  analog with nothing in any socket
 *    5  digital (S/PDIF)
 *    2  HDMI with nothing connected
 */
static void look_at_card(int number, struct card *card, int prefer, struct output *best)
{
    char name[64];
    struct snd_ctl_card_info info;
    struct socket_scan scan = {card, number};
    int device = -1;

    memset(card, 0, sizeof(*card));
    (void)format(name, sizeof(name), "controlC%d", number);
    card->control = open_sound_device(name, NODE);
    if (card->control < 0 || sys(__NR_ioctl, card->control, SNDRV_CTL_IOCTL_CARD_INFO, &info)) {
        print("soundinit: card %d: no access to its controls (%ld)\n", number, card->control);
        return;
    }
    /* The card hangs on a USB interface. (Not every USB card's driver is
     * called "USB-Audio".) */
    (void)format(name, sizeof(name), "/sys/class/sound/card%d/device/bInterfaceClass", number);
    card->usb = exists(name);
    print("soundinit: card %d: %s (driver %s)\n", number, (const char *)info.longname, (const char *)info.driver);
    if (info.mixername[0] || info.components[0])
        print("soundinit: card %d: chips: %s %s\n", number, (const char *)info.mixername,
              (const char *)info.components);
    for_each_control(card->control, socket_control, &scan);

    while (sys(__NR_ioctl, card->control, SNDRV_CTL_IOCTL_PCM_NEXT_DEVICE, &device) == 0 && device >= 0) {
        struct snd_pcm_info pcm;
        struct output output;
        const char *state = "";
        char ability[80] = "";
        unsigned int lowest = 0, highest = 0;
        int able;

        memset(&pcm, 0, sizeof(pcm));
        pcm.device = (unsigned int)device;
        pcm.stream = SNDRV_PCM_STREAM_PLAYBACK;
        if (sys(__NR_ioctl, card->control, SNDRV_CTL_IOCTL_PCM_INFO, &pcm))
            continue;       /* a device that only records */
        output.card = number;
        output.device = device;
        (void)format(output.name, sizeof(output.name), "%s", (const char *)pcm.name);
        if (text_has(output.name, "HDMI") || text_has((const char *)pcm.id, "HDMI")) {
            output.kind = HDMI;
            output.score = device < 32 && (card->hdmi_connected >> device & 1) ? 25 : 2;
            state = output.score == 25 ? ", monitor connected" : ", nothing connected";
        } else if (text_has(output.name, "Digital") || text_has(output.name, "IEC958") ||
                   text_has(output.name, "PDIF")) {
            output.kind = DIGITAL;
            output.score = 5;
        } else if (card->usb) {
            output.kind = USB;
            output.score = 30;
        } else {
            output.kind = ANALOG;
            output.score = !card->sockets || card->connected ? 40 : 20;
            state = !card->sockets ? "" : card->connected ? ", a socket in use or a fixed speaker"
                                                          : ", nothing in any socket";
        }
        able = output_ability(number, device, &lowest, &highest);
        if (able == 1)
            (void)format(ability, sizeof(ability), "; 16-bit stereo, but not at 44100 Hz: at %u to %u Hz", lowest,
                         highest);
        print("soundinit: card %d device %d: output \"%s\" (%s%s%s)\n", number, device, output.name,
              kind_names[output.kind], state,
              able == 2 ? "; 16-bit stereo at 44100 Hz" : able == 1 ? ability :
              able == 0 ? "; NOT 16-bit stereo, which Amithlon's driver needs" : "; could not be opened");
        if (able <= 0)
            output.score = able ? 1 : 0;    /* unusable: only if asked for by number */
        else if ((int)output.kind == prefer)
            output.score += 100;
        if (output.score > best->score)
            *best = output;
    }
}

/* --- step 3: the mixer --------------------------------------------------------- */

/* Which controls are the stages of the output, and which merely feed an
 * input into it, alsa_control.h says (feeds_an_input()).
 *
 * Who sets which volume. Amithlon's driver sets two itself through
 * /dev/mixer0 whenever it opens the card: the OSS "volume", which ALSA maps
 * to the Master control (to Front where there is no Master), to what the
 * AHI preferences say, which is full; and the OSS "pcm", the PCM control,
 * to full. (It also turns up the OSS "line", which is the line input played
 * back, where a card has that.) Setting an OSS volume switches the control
 * on as well. Everything else the driver never touches, and on a real
 * codec that is where the silence would come from: the Speaker, Headphone,
 * Front, Line Out, Surround... stages, each with a switch that starts off.
 *
 * So here every one of them is switched on and set to 0 dB, neither
 * amplifying nor attenuating. With amithlon.volume=N the card's main volume
 * is then lowered by half a decibel for each percent below 100 (80 is
 * -10 dB), and the supervisor no longer passes the driver's two volume
 * requests on (supervisor/sound.h), so that the level is this one, the
 * same on every card, and not "full". The main volume is the Master
 * control; on a card without one, each output stage; on a card with only
 * a PCM volume, that (main_stage()). Without the option the driver sets
 * Master and PCM as it always did.
 *
 * The volume keys of the keyboard change that same main volume later
 * (hotkeys.c).
 */
struct mixer {
    const struct card *card;
    int number;
    int pass;                   /* 0: see what there is, 1: set */
    int has[3];                 /* by enum stage */
    unsigned long percent;
};

static void mixer_control(void *argument, const struct snd_ctl_elem_id *id)
{
    struct mixer *mixer = argument;
    const char *name = (const char *)id->name;
    struct snd_ctl_elem_info info;
    struct snd_ctl_elem_value value;
    int volume = text_before(name, " Playback Volume") >= 0, on = text_before(name, " Playback Switch") >= 0;
    enum stage stage = stage_of(name);
    long before, target;
    char level[32] = "";

    if (id->iface != SNDRV_CTL_ELEM_IFACE_MIXER)
        return;
    memset(&info, 0, sizeof(info));
    info.id = *id;
    if (sys(__NR_ioctl, mixer->card->control, SNDRV_CTL_IOCTL_ELEM_INFO, &info) ||
        !control_read(mixer->card->control, id, &value))
        return;
    if (mixer->pass && text_equal(name, "Auto-Mute Mode") && info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
        /* What a plug in the headphone socket does to the speakers. The
         * driver's own choice is kept: the speakers go off. */
        info.value.enumerated.item = value.value.enumerated.item[0];
        if (sys(__NR_ioctl, mixer->card->control, SNDRV_CTL_IOCTL_ELEM_INFO, &info) == 0)
            print("soundinit: card %d: %s is \"%s\"\n", mixer->number, name, info.value.enumerated.name);
        return;
    }
    if ((!volume && !on) || feeds_an_input(name) || !(info.access & SNDRV_CTL_ELEM_ACCESS_WRITE) ||
        (info.access & SNDRV_CTL_ELEM_ACCESS_INACTIVE) || info.count < 1 ||
        info.type != (volume ? SNDRV_CTL_ELEM_TYPE_INTEGER : SNDRV_CTL_ELEM_TYPE_BOOLEAN))
        return;
    if (!mixer->pass) {
        if (volume)
            mixer->has[stage] = 1;
        return;
    }
    before = value.value.integer.value[0];
    if (on) {
        target = 1;
    } else {
        long min = info.value.integer.min, lowest, step, down = (100 - (long)mixer->percent) * 50;

        target = zero_decibel(mixer->card->control, &info, &lowest, &step);
        if (stage == main_stage(mixer->has) && down) {
            if (!mixer->percent)
                target = min;
            else if (step)
                target = target - min > down / step ? target - down / step : min;
            else        /* a control that does not say what its settings mean */
                target = min + (target - min) * (long)mixer->percent / 100;
        }
        if (step)
            decibel_text(level, sizeof(level), lowest + (target - min) * step);
    }
    for (unsigned int channel = 0; channel < info.count && channel < 64; ++channel)
        value.value.integer.value[channel] = target;
    if (sys(__NR_ioctl, mixer->card->control, SNDRV_CTL_IOCTL_ELEM_WRITE, &value) < 0) {
        print("soundinit: card %d: could not set %s\n", mixer->number, name);
    } else if (on) {
        print("soundinit: card %d: %s%s: on, was %s\n", mixer->number, name, id->index ? " (second)" : "",
              before ? "on" : "off");
    } else {
        print("soundinit: card %d: %s%s: %ld of %ld..%ld%s, was %ld\n", mixer->number, name,
              id->index ? " (second)" : "", target, info.value.integer.min, info.value.integer.max, level, before);
    }
}

static void set_mixer(const struct card *card, int number)
{
    struct mixer mixer = {card, number, 0, {0, 0, 0}, boot_option_number("amithlon.volume", 100)};

    if (mixer.percent > 100)
        mixer.percent = 100;
    for_each_control(card->control, mixer_control, &mixer);
    mixer.pass = 1;
    for_each_control(card->control, mixer_control, &mixer);
    if (!mixer.has[MASTER] && !mixer.has[OUTPUT_STAGE] && !mixer.has[PCM_STAGE])
        print("soundinit: card %d has no playback volume control\n", number);
    else if (boot_option("amithlon.volume"))
        print("soundinit: card %d: amithlon.volume=%lu sets the %s volume; the Amiga's own volume requests "
              "are not passed on\n", number, mixer.percent,
              mixer.has[MASTER] ? "Master" : mixer.has[OUTPUT_STAGE] ? "output stages'" : "PCM");
    else
        print("soundinit: card %d: no amithlon.volume: the Amiga sets Master and PCM itself, to full\n", number);
}

/* --- steps 4 and 5: OSS -------------------------------------------------------- */

/* Tells the OSS emulation to give the program called "linuxrc" (the
 * emulator) the sound hardware as it is, without its conversion plugins.
 *
 * By default the emulation accepts any sample rate from 1000 to 192000 Hz
 * and converts. amithlon.elf asks for 1 MHz and for very low rates to find
 * out what the card can do, as OSS drivers of 2001 answered with the
 * nearest real rate, and then maps the DMA buffer; the emulation refuses to
 * map a buffer while a conversion is in the way. In "direct" mode a rate
 * request is answered with the nearest rate of the hardware and mmap works.
 * A card that cannot play at the rate AHI is set to (44100 Hz) then plays
 * at the nearest it has, and the driver tells AHI that rate.
 *
 * The two numbers set the layout of the card's ring buffer: 8 fragments of
 * 1024 bytes, which is 256 stereo frames or 5.8 ms each and 46 ms in all at
 * 44.1 kHz. amithlon.elf asks for 3 fragments of 512 bytes itself, 9 ms in
 * all; the supervisor drops that request (supervisor/sound.h), because the
 * kernel would otherwise still cut the layout down to 3 fragments. The
 * driver writes one fragment for each one the card reports as played, so
 * it always is one buffer ahead of the card. What decides the numbers:
 *
 * - On AC97 the count has to divide 32. The card (Intel ICH) plays from a
 *   list of 32 buffer descriptors, which snd-intel8x0 points at the
 *   fragments in turn. At each interrupt it writes the newest entry only.
 *   When two fragments have finished between two interrupts, the entry in
 *   between keeps what it had, and unless the count divides 32 that is the
 *   wrong fragment: 31 fragments later the card plays a piece of sound out
 *   of place. In QEMU two fragments at once are common, at every start of
 *   the card and whenever the machine is held up. With 3 fragments of 4096
 *   bytes every sound had 23 ms out of place 0.74 s after its start.
 * - HD Audio has no such trap: its list has up to 256 entries, is written
 *   once for the whole ring and never touched while the card plays. It
 *   wants fragments that are a multiple of 128 bytes and at most 32 of
 *   them, which 8 of 1024 are. USB sound has no list at all.
 * - The buffer has to hold more than QEMU takes at once. Its cards take
 *   sound in steps of 10 ms and more, depending on the audio backend; 9 ms
 *   of buffer gave a tone full of holes. A real card takes it evenly.
 * - The buffer is also the delay of every sound, and small fragments let
 *   the driver follow the card closely. 46 ms in 8 fragments went through
 *   every load test without a fault; so did 23 ms, which is too close to
 *   QEMU's step to rely on. docs/SOUND.md has the numbers.
 *
 * The Amiga-side ENV:AHIFragSize is no alternative: the driver maps the
 * buffer with the size it measured before reading that variable and then
 * writes past the mapping.
 */
static int direct_mode(const char *path)
{
    static const char setup[] = "linuxrc 8 1024 direct\n";
    long fd = sys(__NR_open, path, 1);
    long written = fd < 0 ? fd : sys(__NR_write, fd, setup, sizeof(setup) - 1);

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    return written == sizeof(setup) - 1;
}

static int oss_node(const char *path, int minor)
{
    (void)sys(__NR_unlink, path);
    return sys(__NR_mknod, path, 0020600 /* S_IFCHR | 0600 */, (OSS_MAJOR << 8) | minor) == 0;
}

static void oss_for(const struct output *output)
{
    char map[16 + 3 * MAX_CARDS], path[64];
    unsigned int used = format(map, sizeof(map), "dsp_map=");
    int play, record;

    /* One PCM device number for each card up to ours. */
    for (int card = 0; card <= output->card; ++card)
        used += format(map + used, (unsigned int)sizeof(map) - used, "%s%d", card ? "," : "",
                       card == output->card ? output->device : 0);
    if (load_module("/sound-snd-mixer-oss.ko", "") || load_module("/sound-snd-pcm-oss.ko", map)) {
        print("soundinit: could not load the OSS emulation modules\n");
        return;
    }
    if (!oss_node("/dev/dsp0", output->card * 16 + 3) || !oss_node("/dev/mixer0", output->card * 16))
        print("soundinit: could not make /dev/dsp0 and /dev/mixer0\n");
    (void)format(path, sizeof(path), "/proc/asound/card%d/pcm%dp/oss", output->card, output->device);
    play = direct_mode(path);
    (void)format(path, sizeof(path), "/proc/asound/card%d/pcm%dc/oss", output->card, output->device);
    record = direct_mode(path);
    if (!play)
        print("soundinit: could not configure the OSS emulation of card %d device %d\n", output->card,
              output->device);
    else
        print("soundinit: /dev/dsp0 (14:%d) is card %d device %d, \"%s\": OSS direct mode, "
              "8 fragments of 1024 bytes%s\n", output->card * 16 + 3, output->card, output->device, output->name,
              record ? "" : "; it cannot record");
}

int main(void)
{
    static struct card cards[MAX_CARDS];
    struct output best = {-1, -1, 0, ANALOG, ""};
    char choice[24] = "", command[24];
    int mounted_proc, mounted_sys, prefer, card_wanted = -1, device_wanted = -1, late;
    unsigned int registered;

    /* Started a second time by /coreinit, as "/soundinit late", after i915
     * or nouveau (sound_after_graphics() and sound_after_nouveau() in
     * core_init.c); /proc is there by then. */
    late = read_text("/proc/self/cmdline", command, sizeof(command)) > 11 && text_equal(command + 11, "late");
    if (late)
        print("soundinit: once more, now that the graphics driver is there\n");

    (void)boot_option_value("amithlon.sound", choice, sizeof(choice));
    if (text_equal(choice, "off")) {
        print("soundinit: no sound card for the Amiga (amithlon.sound=off)\n");
        goto next;
    }
    prefer = wanted_kind(choice);
    if (choice[0] >= '0' && choice[0] <= '9') {
        const char *digit = choice;

        for (card_wanted = 0; *digit >= '0' && *digit <= '9'; ++digit)
            card_wanted = card_wanted * 10 + (*digit - '0');
        if (*digit == ',')
            for (device_wanted = 0, ++digit; *digit >= '0' && *digit <= '9'; ++digit)
                device_wanted = device_wanted * 10 + (*digit - '0');
    } else if (choice[0] && prefer < 0) {
        print("soundinit: amithlon.sound=%s is not understood; choosing by itself\n", choice);
    }

    mounted_proc = !exists("/proc/asound") && sys(__NR_mount, "proc", "/proc", "proc", 0, 0) == 0;
    mounted_sys = !exists("/sys/class") && sys(__NR_mount, "sysfs", "/sys", "sysfs", 0, 0) == 0;

    registered = wait_for_cards(prefer == USB, late);
    if (!registered) {
        print("soundinit: no sound card\n");
    } else {
        for (int number = 0; number < MAX_CARDS; ++number) {
            struct output of_card = {-1, -1, 0, ANALOG, ""};

            if (!(registered >> number & 1))
                continue;
            look_at_card(number, &cards[number], card_wanted == number && device_wanted >= 0 ? -1 : prefer, &of_card);
            if (card_wanted == number && device_wanted >= 0) {
                /* The device is taken on trust: its name is only for the log. */
                if (of_card.device != device_wanted)
                    (void)format(of_card.name, sizeof(of_card.name), "chosen with amithlon.sound=%s", choice);
                of_card.card = number;
                of_card.device = device_wanted;
            }
            if (card_wanted == number && of_card.card >= 0)
                of_card.score += 1000;
            if (of_card.score > best.score)
                best = of_card;
        }
        if (card_wanted >= 0 && best.card != card_wanted)
            print("soundinit: amithlon.sound=%s: there is no such card or it has no output; choosing by itself\n",
                  choice);
        if (prefer >= 0 && best.card >= 0 && (int)best.kind != prefer)
            print("soundinit: amithlon.sound=%s: there is no usable output of that kind; choosing by itself\n",
                  choice);
        if (best.card < 0) {
            print("soundinit: no card has an output\n");
        } else {
            print("soundinit: using card %d device %d%s\n", best.card, best.device,
                  best.card == card_wanted || (prefer >= 0 && (int)best.kind == prefer)
                      ? " (amithlon.sound is set)" : "");
            set_mixer(&cards[best.card], best.card);
            oss_for(&best);
        }
        for (int number = 0; number < MAX_CARDS; ++number)
            if ((registered >> number & 1) && cards[number].control >= 0)
                (void)sys(__NR_close, cards[number].control);
    }
    if (mounted_sys)
        (void)sys(__NR_umount2, "/sys", 0);
    if (mounted_proc)
        (void)sys(__NR_umount2, "/proc", 0);
next:
    if (late)
        return 0;
    (void)execute("/netinit");
    print("soundinit: could not start /netinit\n");
    return 2;
}
