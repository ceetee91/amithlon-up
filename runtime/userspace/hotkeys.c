// SPDX-License-Identifier: GPL-2.0-only
/* /hotkeys: the keys for the PC itself. Started by /session, it runs beside
 * the emulator for the whole session.
 *
 * A laptop has keys for the sound's volume, the screen's brightness and the
 * keyboard's light, and so do many desktop keyboards for the volume. They
 * mean nothing to the Amiga: AmigaOS has no such keys, and the Amiga's sound
 * level and the screen are the PC's. So amithlon_ps2, which turns Linux's
 * keyboards into the emulator's PS/2 keyboard, keeps these keys from the
 * emulator and hands them to this program instead, through /ps2-keys
 * (include/amithlon_ps2.h). Every keyboard Linux has counts, also one that
 * is plugged in later. What each key does:
 *
 *   volume up, down  the main volume of the card the Amiga plays on (the one
 *                    /soundinit chose and set, alsa_control.h says which
 *                    control that is) up or down by VOLUME_STEP_DB, or by a
 *                    twentieth of its range if the card does not say what
 *                    its settings mean in decibels. Held down, it repeats.
 *                    A press while the sound is off switches it on again
 *   mute             sound off, and on again: the main volume's switch, or
 *                    on a card without one its lowest setting and back
 *   brightness       the screen's backlight, a twentieth of its range a
 *                    step. Of several backlight devices the one of the kind
 *                    "raw" is used (the graphics chip's own, amdgpu_bl0 or
 *                    amdgpu_bl1, intel_backlight: here only when /coreinit
 *                    has loaded that chip's driver for the screen, so it
 *                    is the screen's), then "firmware" (ACPI's, which on
 *                    an AMD machine works without a driver for the
 *                    graphics card, but on the owner's Lenovo took the
 *                    values and left the panel as it was; on an Intel one
 *                    it only appears with i915), then
 *                    "platform" (the maker's own: gmux, apple_bl, ...).
 *                    Normally the kernel registers one of them only
 *                    (acpi_backlight= on the kernel command line, and
 *                    mkusb.py on what the stick has). Never quite to 0 on
 *                    a raw one, where 0 can mean "backlight off"
 *   keyboard light   on and off (back to the level it had), and up and down
 *                    in eighths of its range: the LED class devices whose
 *                    name has "kbd_backlight" in it (applesmc on a Mac,
 *                    ideapad-laptop on a Lenovo, ...)
 *   Print Screen     a picture of the screen, saved on the boot medium: the
 *   (F13 on Apple's  presenter, the supervisor's process named "display",
 *   keyboards)       is sent PICTURE_SIGNAL and does the rest, and logs it
 *                    (supervisor/presenter.h). Linux reports the key as
 *                    KEY_SYSRQ, with Alt or without
 *
 * The log is what a real machine is judged by, so: at the start, what there
 * is (the card and control the volume keys change, every backlight and
 * keyboard light with its kind and levels, or that there is none); then a
 * line for every key with the device it came from and the new level; and
 * every failure. The backlight devices are looked for again at each key,
 * since a driver may register one late.
 *
 * Two drivers of the kernel act on some of these keys themselves, and would
 * make each press two steps. The ACPI video driver changes the brightness
 * when the firmware reports a brightness key; that is switched off here,
 * through its parameter brightness_switch_enabled. The firmware of some
 * laptops changes the keyboard light itself and does not report the key at
 * all (Lenovo's Fn+Space); then this program never hears of it.
 *
 * With amithlon.input=ps2 the emulator reads the keyboard itself, Linux
 * does not, and there is nothing to read here: the program then says so
 * and ends after the report. The keys still reach the Amiga there, as
 * the codes a PC keyboard sends for them, and AmigaOS ignores them.
 */
#include "alsa_control.h"
#include "amithlon_ps2.h"
#include <linux/input-event-codes.h>
#include <sys/stat.h>

#define KEYS_DEVICE "/ps2-keys"
#define NODE "/hotkeys-sound"
#define VOLUME_STEP_DB 3
#define BRIGHTNESS_STEPS 20
#define KEYBOARD_LIGHT_STEPS 8
#define VIDEO_SWITCH "/sys/module/video/parameters/brightness_switch_enabled"

struct directory_entry {
    unsigned long inode;
    long offset;
    unsigned short length;
    unsigned char type;
    char name[];
};

static int exists(const char *path)
{
    struct stat node;

    return sys(__NR_stat, path, &node) == 0;
}

/* The number in a small file of /sys; "otherwise" if there is none. */
static long read_number(const char *path, long otherwise)
{
    char digits[32];
    long number = 0;

    if (read_text(path, digits, sizeof(digits)) <= 0 || digits[0] < '0' || digits[0] > '9')
        return otherwise;
    for (const char *digit = digits; *digit >= '0' && *digit <= '9'; ++digit)
        number = number * 10 + (*digit - '0');
    return number;
}

/* Writes a number into a file of /sys. Returns 0 or a negative errno value. */
static long write_number(const char *path, long number)
{
    char digits[24];
    unsigned int length = format(digits, sizeof(digits), "%ld", number);
    long fd = sys(__NR_open, path, 1 /* O_WRONLY */), written;

    if (fd < 0)
        return fd;
    written = sys(__NR_write, fd, digits, length);
    (void)sys(__NR_close, fd);
    return written < 0 ? written : written == (long)length ? 0 : -EIO;
}

/* Reads a small text file without its line end. */
static void read_word(const char *path, char *word, unsigned long size)
{
    long length = read_text(path, word, size);

    while (length > 0 && (word[length - 1] == '\n' || word[length - 1] == ' '))
        word[--length] = 0;
    if (length <= 0)
        (void)format(word, (unsigned int)size, "?");
}

/* --- the volume ------------------------------------------------------------------ */

#define MAX_STAGES 8

static struct {
    int card;                   /* -1: none */
    long control;
    int has[3];                 /* volume controls by enum stage, while looking */
    struct snd_ctl_elem_id volume[MAX_STAGES], power[MAX_STAGES];
    unsigned int volumes, switches;
    long kept[MAX_STAGES][2];   /* the levels before "mute" on a card without a switch */
    int muted;                  /* by setting the lowest level */
} sound = {-1, -1, {0, 0, 0}, {{0}}, {{0}}, 0, 0, {{0}}, 0};

static void count_stage(void *unused, const struct snd_ctl_elem_id *id)
{
    struct snd_ctl_elem_info info;

    (void)unused;
    if (output_control(sound.control, id, 0, &info))
        sound.has[stage_of((const char *)id->name)] = 1;
}

/* The volume controls of the main stage, and the switches that go with
 * them: "X Playback Switch" beside "X Playback Volume". */
static void take_stage(void *unused, const struct snd_ctl_elem_id *id)
{
    struct snd_ctl_elem_info info;
    const char *name = (const char *)id->name;
    enum stage main = main_stage(sound.has);

    (void)unused;
    if (stage_of(name) != main)
        return;
    if (output_control(sound.control, id, 0, &info) && sound.volumes < MAX_STAGES)
        sound.volume[sound.volumes++] = *id;
    else if (output_control(sound.control, id, 1, &info) && sound.switches < MAX_STAGES)
        sound.power[sound.switches++] = *id;
}

/* Describes the level of a volume control: "Master Playback Volume 64 of
 * 0..74 (-10.00 dB)". Returns 0 if it cannot be read. */
static int volume_text(const struct snd_ctl_elem_id *id, char *text, unsigned int size, long *now, long *min,
                       long *max)
{
    struct snd_ctl_elem_info info;
    struct snd_ctl_elem_value value;
    long lowest, step;
    char level[32] = "";

    memset(&info, 0, sizeof(info));
    info.id = *id;
    if (sys(__NR_ioctl, sound.control, SNDRV_CTL_IOCTL_ELEM_INFO, &info) || !control_read(sound.control, id, &value))
        return 0;
    *now = value.value.integer.value[0];
    *min = info.value.integer.min;
    *max = info.value.integer.max;
    (void)zero_decibel(sound.control, &info, &lowest, &step);
    if (step)
        decibel_text(level, sizeof(level), lowest + (*now - *min) * step);
    (void)format(text, size, "%s %ld of %ld..%ld%s", (const char *)id->name, *now, *min, *max, level);
    return 1;
}

static int switch_on(const struct snd_ctl_elem_id *id)
{
    struct snd_ctl_elem_value value;

    return control_read(sound.control, id, &value) && value.value.integer.value[0];
}

static void volume_start(void)
{
    char choice[16] = "", name[24], text[128];
    struct stat node;
    long now, min, max;

    (void)boot_option_value("amithlon.sound", choice, sizeof(choice));
    if (text_equal(choice, "off")) {
        print("hotkeys: volume keys: the Amiga has no sound card (amithlon.sound=off); they do nothing\n");
        return;
    }
    /* soundinit loads the OSS emulation only when it has chosen a card, and
     * makes /dev/mixer0 that card's node: 14:(16 * card). */
    if (!exists("/sys/module/snd_mixer_oss") || sys(__NR_stat, "/dev/mixer0", &node)) {
        print("hotkeys: volume keys: the Amiga has no sound card; they do nothing\n");
        return;
    }
    sound.card = (int)(((node.st_rdev & 0xff) | ((node.st_rdev >> 12) & 0xfff00)) / 16);
    (void)format(name, sizeof(name), "controlC%d", sound.card);
    sound.control = open_sound_device(name, NODE);
    if (sound.control < 0) {
        print("hotkeys: volume keys: no access to the controls of card %d (error %ld); they do nothing\n",
              sound.card, -sound.control);
        sound.card = -1;
        return;
    }
    for_each_control(sound.control, count_stage, 0);
    for_each_control(sound.control, take_stage, 0);
    if (!sound.volumes) {
        print("hotkeys: volume keys: card %d has no playback volume control; they do nothing\n", sound.card);
        sound.card = -1;
        return;
    }
    if (!volume_text(&sound.volume[0], text, sizeof(text), &now, &min, &max))
        (void)format(text, sizeof(text), "%s", (const char *)sound.volume[0].name);
    print("hotkeys: volume keys: card %d, %s%s; %s\n", sound.card, text,
          sound.volumes > 1 ? " and the other output stages" : "",
          !sound.switches ? "mute sets the lowest level, the card has no switch for it" :
          switch_on(&sound.power[0]) ? "sound on" : "sound off");
    if (!boot_option("amithlon.volume"))
        print("hotkeys: without amithlon.volume the Amiga sets Master and PCM to full whenever it opens the "
              "card, over what the keys set\n");
}

/* Writes a value to every channel of a control. */
static long control_write(const struct snd_ctl_elem_id *id, long target, long min, long max)
{
    struct snd_ctl_elem_info info;
    struct snd_ctl_elem_value value;

    memset(&info, 0, sizeof(info));
    info.id = *id;
    if (sys(__NR_ioctl, sound.control, SNDRV_CTL_IOCTL_ELEM_INFO, &info) || !control_read(sound.control, id, &value))
        return -EIO;
    target = target < min ? min : target > max ? max : target;
    for (unsigned int channel = 0; channel < info.count && channel < 64; ++channel)
        value.value.integer.value[channel] = target;
    return sys(__NR_ioctl, sound.control, SNDRV_CTL_IOCTL_ELEM_WRITE, &value);
}

static long switches_set(int on)
{
    long result = 0;

    for (unsigned int i = 0; i < sound.switches; ++i) {
        long one = control_write(&sound.power[i], on, 0, 1);

        if (one < 0)
            result = one;
    }
    return result;
}

static void volume_key(int up, const char *device)
{
    char text[128];
    long now, min, max, result = 0, unmute = 0;
    const char *what = up ? "volume up" : "volume down";
    int was_off = 0;

    if (sound.card < 0) {
        print("hotkeys: %s (%s): no sound card to change\n", what, device);
        return;
    }
    if (sound.switches && !switch_on(&sound.power[0])) {
        was_off = 1;
        unmute = switches_set(1);
    } else if (sound.muted) {
        was_off = 1;
        sound.muted = 0;
        for (unsigned int i = 0; i < sound.volumes; ++i)
            (void)control_write(&sound.volume[i], sound.kept[i][0], sound.kept[i][0], sound.kept[i][0]);
    }
    for (unsigned int i = 0; i < sound.volumes; ++i) {
        struct snd_ctl_elem_info info;
        long lowest, step, by, one;

        if (!volume_text(&sound.volume[i], text, sizeof(text), &now, &min, &max))
            continue;
        memset(&info, 0, sizeof(info));
        info.id = sound.volume[i];
        if (sys(__NR_ioctl, sound.control, SNDRV_CTL_IOCTL_ELEM_INFO, &info))
            continue;
        (void)zero_decibel(sound.control, &info, &lowest, &step);
        by = step ? (VOLUME_STEP_DB * 100 + step / 2) / step : (max - min) / 20;
        if (by < 1)
            by = 1;
        one = control_write(&sound.volume[i], up ? now + by : now - by, min, max);
        if (one < 0)
            result = one;
    }
    if (result < 0 || unmute < 0) {
        print("hotkeys: %s (%s): could not set card %d (error %ld)\n", what, device, sound.card,
              -(result < 0 ? result : unmute));
        return;
    }
    if (!volume_text(&sound.volume[0], text, sizeof(text), &now, &min, &max))
        return;
    print("hotkeys: %s (%s): %s%s%s\n", what, device, text,
          now == (up ? max : min) ? (up ? ", the highest" : ", the lowest") : "", was_off ? "; sound on again" : "");
}

static void mute_key(const char *device)
{
    char text[128];
    long now, min, max, result = 0;
    int on;

    if (sound.card < 0) {
        print("hotkeys: mute (%s): no sound card to change\n", device);
        return;
    }
    if (sound.switches) {
        on = !switch_on(&sound.power[0]);
        result = switches_set(on);
        if (result < 0)
            print("hotkeys: mute (%s): could not set %s (error %ld)\n", device, (const char *)sound.power[0].name,
                  -result);
        else
            print("hotkeys: mute (%s): sound %s (%s %s)\n", device, on ? "on" : "off",
                  (const char *)sound.power[0].name, on ? "on" : "off");
        return;
    }
    /* A card without a switch: the lowest level, and back. */
    for (unsigned int i = 0; i < sound.volumes; ++i) {
        long one;

        if (!volume_text(&sound.volume[i], text, sizeof(text), &now, &min, &max))
            continue;
        if (!sound.muted) {
            sound.kept[i][0] = now;
            one = control_write(&sound.volume[i], min, min, max);
        } else {
            one = control_write(&sound.volume[i], sound.kept[i][0], min, max);
        }
        if (one < 0)
            result = one;
    }
    sound.muted = !sound.muted;
    if (result < 0)
        print("hotkeys: mute (%s): could not set card %d (error %ld)\n", device, sound.card, -result);
    else if (volume_text(&sound.volume[0], text, sizeof(text), &now, &min, &max))
        print("hotkeys: mute (%s): sound %s (%s)\n", device, sound.muted ? "off" : "on", text);
}

/* --- the screen's backlight and the keyboard's light ------------------------------ */

struct light {
    char name[64];
    char kind[16];              /* backlight devices: firmware, platform, raw */
    long max, now;
};

static int kind_rank(const char *kind)
{
    return text_equal(kind, "raw") ? 3 : text_equal(kind, "firmware") ? 2 : text_equal(kind, "platform") ? 1 : 0;
}

/* Looks at the devices of /sys/class/backlight (keyboard = 0) or the LEDs
 * of /sys/class/leds whose name has "kbd_backlight" in it (keyboard = 1),
 * and returns the one to use in "best". "report" writes a line for each.
 * Returns how many there are. */
static unsigned int find_lights(int keyboard, struct light *best, const char *report)
{
    const char *directory_path = keyboard ? "/sys/class/leds" : "/sys/class/backlight";
    char entries[4096];
    long directory = sys(__NR_open, directory_path, 0200000 /* O_RDONLY | O_DIRECTORY */), size;
    unsigned int count = 0;

    best->name[0] = 0;
    while (directory >= 0 && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            struct light one;
            char path[160];

            position += entry->length;
            if (entry->name[0] == '.' || entry->length > 120 || (keyboard && !text_has(entry->name, "kbd_backlight")))
                continue;
            (void)format(one.name, sizeof(one.name), "%s", entry->name);
            (void)format(path, sizeof(path), "%s/%s/max_brightness", directory_path, entry->name);
            one.max = read_number(path, -1);
            (void)format(path, sizeof(path), "%s/%s/brightness", directory_path, entry->name);
            one.now = read_number(path, -1);
            if (keyboard) {
                (void)format(one.kind, sizeof(one.kind), "LED");
            } else {
                (void)format(path, sizeof(path), "%s/%s/type", directory_path, entry->name);
                read_word(path, one.kind, sizeof(one.kind));
            }
            if (one.max <= 0)
                continue;
            ++count;
            if (report)
                print("hotkeys: %s: %s \"%s\"%s%s, level %ld of %ld\n", report,
                      keyboard ? "keyboard light" : "screen backlight", one.name, keyboard ? "" : ", kind ",
                      keyboard ? "" : one.kind, one.now, one.max);
            if (!best->name[0] || (!keyboard && kind_rank(one.kind) > kind_rank(best->kind)))
                *best = one;
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return count;
}

/* The backlight device the brightness keys were last said to set. */
static char backlight_used[64];

static void lights_start(void)
{
    struct light best;
    char value[8] = "";
    unsigned int count;

    count = find_lights(0, &best, "at the start");
    if (!count)
        print("hotkeys: at the start: no screen backlight that Linux can set: the brightness keys do nothing\n");
    else if (count > 1)
        print("hotkeys: the brightness keys set \"%s\"\n", best.name);
    (void)format(backlight_used, sizeof(backlight_used), "%s", best.name);
    count = find_lights(1, &best, "at the start");
    if (!count)
        print("hotkeys: at the start: no keyboard light that Linux can set\n");
    else if (count > 1)
        print("hotkeys: the keyboard light keys set \"%s\"\n", best.name);

    if (read_text(VIDEO_SWITCH, value, sizeof(value)) > 0 && value[0] == 'Y') {
        long fd = sys(__NR_open, VIDEO_SWITCH, 1 /* O_WRONLY */), written = fd;

        if (fd >= 0) {
            written = sys(__NR_write, fd, "N", 1);
            (void)sys(__NR_close, fd);
        }
        if (written < 0)
            print("hotkeys: could not stop the ACPI video driver from changing the brightness by itself "
                  "(error %ld): a brightness key may make two steps\n", -written);
    }
}

static void light_key(int keyboard, int direction, const char *what, const char *device)
{
    static long kept_keyboard_level;
    const char *directory_path = keyboard ? "/sys/class/leds" : "/sys/class/backlight";
    struct light light;
    char path[160];
    long target, step, lowest, result;

    if (!find_lights(keyboard, &light, 0)) {
        print("hotkeys: %s (%s): there is no %s to change\n", what, device,
              keyboard ? "keyboard light" : "screen backlight");
        return;
    }
    /* A device that a driver registered after the start. */
    if (!keyboard && !text_equal(light.name, backlight_used)) {
        print("hotkeys: the brightness keys now set \"%s\", kind %s, level %ld of %ld\n", light.name, light.kind,
              light.now, light.max);
        (void)format(backlight_used, sizeof(backlight_used), "%s", light.name);
    }
    step = light.max / (keyboard ? KEYBOARD_LIGHT_STEPS : BRIGHTNESS_STEPS);
    if (step < 1)
        step = 1;
    lowest = !keyboard && text_equal(light.kind, "raw") ? 1 : 0;
    if (direction == 0) {
        /* The keyboard light: off, or back to what it was. */
        if (light.now > 0) {
            kept_keyboard_level = light.now;
            target = 0;
        } else {
            target = kept_keyboard_level > 0 ? kept_keyboard_level : light.max;
        }
    } else {
        target = light.now + direction * step;
        target = target < lowest ? lowest : target > light.max ? light.max : target;
    }
    (void)format(path, sizeof(path), "%s/%s/brightness", directory_path, light.name);
    result = write_number(path, target);
    if (result < 0) {
        print("hotkeys: %s (%s): could not set \"%s\" to %ld (error %ld)\n", what, device, light.name, target,
              -result);
        return;
    }
    print("hotkeys: %s (%s): \"%s\" %ld of %ld%s\n", what, device, light.name, read_number(path, target),
          light.max, direction > 0 && target == light.max ? ", the highest" :
          direction < 0 && target == lowest ? ", the lowest" : "");
}

/* --- a picture of the screen ------------------------------------------------------ */

/* The signal that asks the presenter for a picture (supervisor/presenter.h). */
#define PICTURE_SIGNAL 10       /* SIGUSR1 */

/* The process that shows the picture: the one named "display", a child of
 * the supervisor. Returns its number, or 0. */
static long find_display(void)
{
    char entries[4096];
    long directory = sys(__NR_open, "/proc", 0200000 /* O_RDONLY | O_DIRECTORY */), size, found = 0;

    while (!found && directory >= 0 && (size = sys(__NR_getdents64, directory, entries, sizeof(entries))) > 0)
        for (long position = 0; position < size && !found;) {
            const struct directory_entry *entry = (const void *)(entries + position);
            char path[64], name[24];
            long number = 0;
            const char *digit;

            position += entry->length;
            for (digit = entry->name; *digit >= '0' && *digit <= '9'; ++digit)
                number = number * 10 + (*digit - '0');
            if (*digit || !number || entry->length > 40)
                continue;
            (void)format(path, sizeof(path), "/proc/%ld/comm", number);
            read_word(path, name, sizeof(name));
            if (text_equal(name, "display"))
                found = number;
        }
    if (directory >= 0)
        (void)sys(__NR_close, directory);
    return found;
}

static void picture_key(const char *what, const char *device)
{
    long display = find_display(), result;

    if (!display) {
        print("hotkeys: %s (%s): no picture, the display process is not running\n", what, device);
        return;
    }
    result = sys(__NR_kill, display, PICTURE_SIGNAL);
    if (result)
        print("hotkeys: %s (%s): could not ask the display for a picture (error %ld)\n", what, device, -result);
    else
        print("hotkeys: %s (%s): a picture of the screen is being saved\n", what, device);
}

/* --- the keys -------------------------------------------------------------------- */

static void act(const struct amithlon_ps2_key *key)
{
    char device[sizeof(key->device) + 1];

    memcpy(device, key->device, sizeof(key->device));
    device[sizeof(key->device)] = 0;
    if (key->lost)
        print("hotkeys: %u key presses were lost: they came faster than they could be handled\n",
              (unsigned int)key->lost);
    switch (key->code) {
    case KEY_VOLUMEUP:
    case KEY_VOLUMEDOWN:
        volume_key(key->code == KEY_VOLUMEUP, device);
        break;
    case KEY_MUTE:
        mute_key(device);
        break;
    case KEY_BRIGHTNESSUP:
        light_key(0, 1, "brightness up", device);
        break;
    case KEY_BRIGHTNESSDOWN:
        light_key(0, -1, "brightness down", device);
        break;
    case KEY_KBDILLUMTOGGLE:
        light_key(1, 0, "keyboard light on/off", device);
        break;
    case KEY_KBDILLUMUP:
        light_key(1, 1, "keyboard light up", device);
        break;
    case KEY_KBDILLUMDOWN:
        light_key(1, -1, "keyboard light down", device);
        break;
    case KEY_SYSRQ:
    case KEY_PRINT:
        picture_key("Print Screen", device);
        break;
    case KEY_F13:
        picture_key("F13", device);
        break;
    default:
        print("hotkeys: key %u (%s) is not one of these\n", (unsigned int)key->code, device);
    }
}

int main(void)
{
    struct amithlon_ps2_key keys[8];
    long fd, got;

    got = writable_sys();
    if (got)
        print("hotkeys: could not make /sys writable for itself (error %ld): the brightness and keyboard light "
              "cannot be set\n", -got);
    volume_start();
    lights_start();
    fd = sys(__NR_open, KEYS_DEVICE, 0 /* O_RDONLY */);
    if (fd < 0) {
        print("hotkeys: %s (error %ld): the emulator reads the keyboard itself (amithlon.input=ps2), and "
              "the volume and brightness keys are not read\n", KEYS_DEVICE, -fd);
        return 0;
    }
    for (;;) {
        got = sys(__NR_read, fd, keys, sizeof(keys));
        if (got == -EINTR)
            continue;
        if (got <= 0) {
            print("hotkeys: reading %s failed (error %ld); the keys are not read any more\n", KEYS_DEVICE, -got);
            return 1;
        }
        for (long i = 0; i < got / (long)sizeof(keys[0]); ++i)
            act(&keys[i]);
    }
}
