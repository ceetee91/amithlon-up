/* SPDX-License-Identifier: GPL-2.0-only */
/* What /soundinit and /hotkeys share: the controls of an ALSA sound card,
 * reached through its control device, and the few text helpers they need.
 * soundinit sets the card's volumes when the machine starts (sound_init.c
 * says which and why); hotkeys changes the main one when a volume key is
 * pressed (hotkeys.c). Both have to agree on what "the main volume" is,
 * which is why main_stage() is here.
 */
#ifndef ALSA_CONTROL_H
#define ALSA_CONTROL_H

#include "sys.h"
#include <linux/ioctl.h>
#include <sound/asound.h>
#include <sound/tlv.h>

/* --- text ------------------------------------------------------------------ */

static inline long read_text(const char *path, char *text, unsigned long size)
{
    long fd = sys(__NR_open, path, 0 /* O_RDONLY */);
    long length = fd < 0 ? fd : sys(__NR_read, fd, text, size - 1);

    if (fd >= 0)
        (void)sys(__NR_close, fd);
    text[length > 0 ? length : 0] = 0;
    return length;
}

static inline int text_has(const char *text, const char *part)
{
    for (; *text; ++text) {
        const char *a = text, *b = part;

        while (*b && *a == *b) {
            ++a;
            ++b;
        }
        if (!*b)
            return 1;
    }
    return !*part;
}

static inline int text_starts(const char *text, const char *start)
{
    while (*start && *text == *start) {
        ++text;
        ++start;
    }
    return !*start;
}

/* If the text ends with this, the length of what is before it; else -1. */
static inline int text_before(const char *text, const char *end)
{
    int length = 0, tail = 0;

    while (text[length])
        ++length;
    while (end[tail])
        ++tail;
    return length >= tail && text_equal(text + length - tail, end) ? length - tail : -1;
}

/* --- the card's control device ------------------------------------------------ */

/* Opens a device of the sound system by its name in /sys/class/sound. With
 * CONFIG_SND_DYNAMIC_MINORS the device numbers are not fixed, and there is
 * no /dev/snd here: the node is made, opened and removed again. "node" is
 * where; each program uses a name of its own. */
static inline long open_sound_device(const char *name, const char *node)
{
    char path[64], text[24];
    unsigned long major = 0, minor = 0;
    const char *digit = text;
    long fd;

    (void)format(path, sizeof(path), "/sys/class/sound/%s/dev", name);
    if (read_text(path, text, sizeof(text)) <= 0)
        return -ENOENT;
    while (*digit >= '0' && *digit <= '9')
        major = major * 10 + (unsigned long)(*digit++ - '0');
    if (*digit++ != ':')
        return -EINVAL;
    while (*digit >= '0' && *digit <= '9')
        minor = minor * 10 + (unsigned long)(*digit++ - '0');
    (void)sys(__NR_unlink, node);
    if (sys(__NR_mknod, node, 0020600 /* S_IFCHR | 0600 */,
            (minor & 0xff) | (major << 8) | ((minor & ~0xfful) << 12)))
        return -EIO;
    fd = sys(__NR_open, node, 2 /* O_RDWR */ | 04000 /* O_NONBLOCK */);
    (void)sys(__NR_unlink, node);
    return fd;
}

/* Calls "each" for every control of the card. */
static inline void for_each_control(long control, void (*each)(void *, const struct snd_ctl_elem_id *),
                                    void *argument)
{
    static struct snd_ctl_elem_id ids[32];
    struct snd_ctl_elem_list list;

    memset(&list, 0, sizeof(list));
    do {
        list.space = sizeof(ids) / sizeof(ids[0]);
        list.pids = ids;
        if (sys(__NR_ioctl, control, SNDRV_CTL_IOCTL_ELEM_LIST, &list))
            return;
        for (unsigned int i = 0; i < list.used; ++i)
            each(argument, &ids[i]);
        list.offset += list.used;
    } while (list.used && list.offset < list.count);
}

static inline int control_read(long control, const struct snd_ctl_elem_id *id, struct snd_ctl_elem_value *value)
{
    memset(value, 0, sizeof(*value));
    value->id = *id;
    return sys(__NR_ioctl, control, SNDRV_CTL_IOCTL_ELEM_READ, value) == 0;
}

/* --- which controls are the output's ------------------------------------------ */

/* Controls named "X Playback Volume" and "X Playback Switch" are the
 * volume and the on/off switch of something that ends up in the output.
 * Most are stages of the output itself (Master, PCM, Speaker, Headphone,
 * Front, Line Out, Surround, ...), and all of those have to be on for
 * sound to come out. The others feed an input into the output (a
 * microphone played back, the PC beeper) or are an effect, and stay as
 * they are: off. The list names those, so that an output stage with a
 * name nobody thought of is switched on rather than left silent.
 */
static inline int feeds_an_input(const char *name)
{
    static const char *const inputs[] = {"Mic", "CD", "Aux", "Beep", "PC Speaker", "Video", "Loopback",
                                         "Sidetone", "Monitor", "Capture", "Input", "Synth", "Modem",
                                         /* Not inputs, but switches that change the sound and are
                                          * right when off: "De-emphasis Playback Switch" of the
                                          * Xonar cards, "Swap Center/LFE Playback Switch", ... */
                                         "mphasis", "Swap", "Inver", "Loudness", "Boost", "3D", "Tone",
                                         "EQ", "Enhance", "Effect", "Filter"};

    for (unsigned int i = 0; i < sizeof(inputs) / sizeof(inputs[0]); ++i)
        if (text_has(name, inputs[i]))
            return 1;
    /* "Line" is the line input, "Line Out" an output; "Phone" a modem, "Headphone" not. */
    return (text_starts(name, "Line") && !text_starts(name, "Line Out") && !text_starts(name, "Line-Out")) ||
           text_starts(name, "Phone");
}

enum stage { MASTER, OUTPUT_STAGE, PCM_STAGE };

static inline enum stage stage_of(const char *name)
{
    return text_starts(name, "Master ") ? MASTER : text_starts(name, "PCM ") ? PCM_STAGE : OUTPUT_STAGE;
}

/* The card's main volume: the Master control; on a card without one, each
 * output stage; on a card with only a PCM volume, that. "has" says which
 * stages have a volume control, by enum stage. */
static inline enum stage main_stage(const int has[3])
{
    return has[MASTER] ? MASTER : has[OUTPUT_STAGE] ? OUTPUT_STAGE : PCM_STAGE;
}

/* Is this a playback volume (or, with "want_switch", switch) control of an
 * output stage that can be set? "info" is filled in. */
static inline int output_control(long control, const struct snd_ctl_elem_id *id, int want_switch,
                                 struct snd_ctl_elem_info *info)
{
    const char *name = (const char *)id->name;

    if (id->iface != SNDRV_CTL_ELEM_IFACE_MIXER ||
        text_before(name, want_switch ? " Playback Switch" : " Playback Volume") < 0 || feeds_an_input(name))
        return 0;
    memset(info, 0, sizeof(*info));
    info->id = *id;
    return sys(__NR_ioctl, control, SNDRV_CTL_IOCTL_ELEM_INFO, info) == 0 &&
           (info->access & SNDRV_CTL_ELEM_ACCESS_WRITE) && !(info->access & SNDRV_CTL_ELEM_ACCESS_INACTIVE) &&
           info->count >= 1 &&
           info->type == (want_switch ? SNDRV_CTL_ELEM_TYPE_BOOLEAN : SNDRV_CTL_ELEM_TYPE_INTEGER);
}

/* --- decibels ------------------------------------------------------------------ */

/* Writes a level in hundredths of a decibel as " (-12.75 dB)". */
static inline void decibel_text(char *text, unsigned int size, long hundredths)
{
    unsigned long amount = (unsigned long)(hundredths < 0 ? -hundredths : hundredths);

    (void)format(text, size, " (%s%lu.%lu%lu dB)", hundredths < 0 ? "-" : "+", amount / 100, amount / 10 % 10,
                 amount % 10);
}

/* The setting of a volume control that neither amplifies nor attenuates
 * (0 dB), or its highest if it only attenuates or does not say. ALSA
 * describes a control's scale in a small table ("TLV"); the two common
 * forms are a lowest level with a step, and a lowest with a highest level.
 * "lowest" and "step" are set to the level of the control's minimum and of
 * one step, in hundredths of a decibel; "step" is 0 if the control does not
 * say. */
static inline long zero_decibel(long control, const struct snd_ctl_elem_info *info, long *lowest, long *step)
{
    unsigned int table[2 + 64];
    long min = info->value.integer.min, max = info->value.integer.max;

    *lowest = 0;
    *step = 0;
    memset(table, 0, sizeof(table));
    table[0] = info->id.numid;
    table[1] = sizeof(table) - 2 * sizeof(table[0]);
    if (!(info->access & SNDRV_CTL_ELEM_ACCESS_TLV_READ) || max <= min ||
        sys(__NR_ioctl, control, SNDRV_CTL_IOCTL_TLV_READ, table))
        return max;
    if (table[2] == SNDRV_CTL_TLVT_DB_SCALE) {
        *lowest = (int)table[4];
        *step = (long)(table[5] & 0xffff);
    } else if (table[2] == SNDRV_CTL_TLVT_DB_MINMAX || table[2] == SNDRV_CTL_TLVT_DB_MINMAX_MUTE) {
        *lowest = (int)table[4];
        *step = ((int)table[5] - (int)table[4]) / (max - min);
    }
    if (*step <= 0) {
        *step = 0;
        return max;
    }
    if (*lowest >= 0)
        return min;
    return min + -*lowest / *step < max ? min + -*lowest / *step : max;
}

#endif
