// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_ps2: a PS/2 controller for the emulator, made of whatever
 * keyboards and mice Linux has.
 *
 * The emulator only knows one kind of input hardware: an i8042 controller
 * at I/O ports 0x60 and 0x64 with an AT keyboard and a PS/2 mouse, which it
 * programs itself and whose interrupts 1 and 12 it gets as signals through
 * /dev/irq1 and /dev/irq12 (amithlon_input_irq passes the real ones on).
 * A USB keyboard is invisible to it, and many machines have no i8042.
 *
 * This module is the other way of giving it input. Linux drives the real
 * devices with its normal drivers, USB HID among them, and this module
 *
 *   - registers an input handler, so it is told about every key, button
 *     and movement of every input device, present or plugged in later
 *     (touch.c makes mouse movement of what a touchpad reports);
 *   - models the controller, the keyboard and the mouse as far as the
 *     emulator and Amithlon's mouse patch use them, and turns those events
 *     into the bytes the real devices would have sent;
 *   - provides /dev/irq1 and /dev/irq12 with the original protocol, and
 *     "raises" them when a byte is waiting;
 *   - provides a control device through which the supervisor passes on the
 *     emulator's port accesses. The supervisor denies the emulator the two
 *     ports, so that each access stops it (supervisor/ps2.h);
 *   - keeps the keys for volume, screen brightness and keyboard light, and
 *     Print Screen, from the emulator and gives them to /hotkeys through a
 *     second device, /ps2-keys (amithlon_ps2.h, userspace/hotkeys.c);
 *   - turns the power key, which is how many Intel laptops report their
 *     power button, into the signal that switches the machine off
 *     (power_key()).
 *
 * It is loaded in place of amithlon_input_irq, never together with it.
 * docs/INPUT.md has the whole picture.
 *
 * It also counts: what each input device has sent and what the emulator
 * has taken, in /proc/amithlon_ps2, and a line in the kernel's log for the
 * first key, button, movement and touch of every device. On a real machine
 * whose keyboard gives no keys that says on which side of this module the
 * keys are lost (/session copies the file into the log).
 *
 * Parameters: touch_speed, the pointer speed of touchpads in percent
 * (default 100), and touch_taps=0, which makes a tap on a touchpad no
 * click. coreinit sets them from amithlon.touchpad_speed= and
 * amithlon.touchpad_taps=off.
 */
#include <linux/capability.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/hrtimer.h>
#include <linux/input.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/proc_fs.h>
#include <linux/sched/signal.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/uaccess.h>
#include "amithlon_abi.h"
#include "amithlon_key_pace.h"
#include "amithlon_ps2.h"
#include "touch.h"

/* Status register bits. */
#define STATUS_OUTPUT_FULL 0x01
#define STATUS_SYSTEM 0x04
#define STATUS_COMMAND 0x08	/* the last write went to the command port */
#define STATUS_UNLOCKED 0x10
#define STATUS_FROM_MOUSE 0x20

/* Bits of the controller's command byte. */
#define MODE_KEYBOARD_IRQ 0x01
#define MODE_MOUSE_IRQ 0x02
#define MODE_SYSTEM 0x04
#define MODE_KEYBOARD_OFF 0x10
#define MODE_MOUSE_OFF 0x20
#define MODE_TRANSLATE 0x40

#define ACK 0xfa

/* When a read of the data port makes room and the next byte is put there
 * at once, its interrupt waits this long: the emulator's handler reads the
 * status register again in a loop and usually takes the byte without one.
 */
#define DEFERRED_IRQ_NS (2 * NSEC_PER_MSEC)

/* A tap on a touchpad is a button that goes down and, this much later, up
 * again. If the emulator has not been sent the "down" by then, the "up"
 * waits a little more, TAP_RETRIES times at most: otherwise the two would
 * cancel out before either was sent.
 */
#define TAP_HOLD_NS (40 * NSEC_PER_MSEC)
#define TAP_RETRY_NS (10 * NSEC_PER_MSEC)
#define TAP_RETRIES 50

/* A touch that begins this soon after a key was pressed is a palm. */
#define TYPING_MS 300

static unsigned int touch_speed = 100;
module_param(touch_speed, uint, 0444);
MODULE_PARM_DESC(touch_speed, "pointer speed of touchpads, in percent");
static bool touch_taps = true;
module_param(touch_taps, bool, 0444);
MODULE_PARM_DESC(touch_taps, "a tap on a touchpad is a click");

struct byte_queue {
	u8 bytes[128];
	unsigned int head, count;
};

/* One of the two interrupt lines as the emulator sees it. */
struct line {
	struct cdev cdev;
	struct file *file;		/* the open file that requested it */
	struct task_struct *owner;
	wait_queue_head_t wait;
	s32 signal;
	u32 disabled;			/* as in the original: counted, and set by every interrupt */
	u32 selected;			/* interrupts since the last poll() */
	bool pending;			/* raised while disabled */
	unsigned long raised;		/* how often, for /proc/amithlon_ps2 */
};

/* One input device of Linux. */
struct source {
	struct input_handle handle;
	struct touch touch;
	/* Events received, for /proc/amithlon_ps2. */
	unsigned long keys, buttons, movements, touches;
};

static DEFINE_SPINLOCK(lock);		/* everything below */
static struct line lines[2];		/* keyboard, mouse */
#define KEYBOARD_LINE (&lines[0])
#define MOUSE_LINE (&lines[1])
static const unsigned int irq_numbers[2] = {1, 12};

static struct {
	u8 mode;
	u8 pending_command;		/* a command that takes a data byte, or 0 */
	bool last_write_command;
	bool output_full, output_from_mouse;
	u8 output;
	struct line *deferred;		/* the line to raise when the timer fires */
	struct hrtimer timer;
	/* For /proc/amithlon_ps2: port accesses of the emulator, and bytes
	 * it has read from the keyboard and from the mouse. */
	unsigned long accesses, keyboard_bytes, mouse_bytes;
} controller;

static struct {
	struct byte_queue queue;
	bool scanning;
	u8 awaiting_argument;		/* the command whose argument comes next */
	struct key_pace pace;		/* when the next byte may go out */
	unsigned long dropped;		/* keys that were not passed on */
	unsigned long typed;		/* jiffies of the last key that was not a qualifier */
	bool typed_valid;
	/* Keys the emulator was told went down and not yet that they went up,
	 * by Linux number (F12 as Print Screen), and the process it was told
	 * in; and of those, the ones let go of while it could not be told
	 * (keyboard_owed()). */
	DECLARE_BITMAP(down, 128);
	DECLARE_BITMAP(owed, 128);
	pid_t down_in;
} keyboard;

static struct {
	struct byte_queue queue;
	bool reporting;
	u8 awaiting_argument;
	u8 id;				/* 0 plain, 3 with wheel, 4 with wheel and five buttons */
	u8 rates[3];			/* the last three sample rates set */
	u8 resolution;
	/* What the Linux devices have reported and no packet has carried yet. */
	int dx, dy, dz;
	u8 buttons, sent_buttons;
	bool changed;
	/* Buttons that a tap on a touchpad holds down until the timer fires. */
	u8 tapped;
	unsigned int tap_retries;
	struct hrtimer tap_timer;
} mouse;

/* Touchpads as a mouse of Linux, for a program that reads input devices
 * itself instead of the PS/2 controller: a modern UAE, through SDL, which
 * takes a touchpad for a touch screen and moves no pointer with it. Writing
 * 1 to /sys/module/amithlon_ps2/parameters/pointer makes the device
 * "Amithlon touchpad pointer"; from then on what touch.c makes of a touch
 * surface goes there and not to the PS/2 mouse. Other mice and keyboards
 * are left as they are, and Amithlon itself never asks for it.
 */
#define POINTER_PHYS "amithlon_ps2/pointer"

static struct {
	struct input_dev *dev;
	u8 buttons;			/* held, as BTN_ bits in the PS/2 order */
	u8 tapped;			/* of those, what a tap holds until the timer fires */
	struct hrtimer tap_timer;
} pointer;

/* The keys for the PC itself (amithlon_ps2.h), waiting for /hotkeys. */
#define HOTKEY_QUEUE 16

static struct {
	struct amithlon_ps2_key queue[HOTKEY_QUEUE];
	unsigned int head, count;
	unsigned int readers;		/* open files of the device */
	unsigned int lost_since;	/* not queued since the last record that was */
	unsigned long passed, lost;	/* for /proc/amithlon_ps2 */
	wait_queue_head_t wait;
} hotkeys;

static struct cdev control, hotkey_device;

/* --- byte queues --------------------------------------------------------------- */

static bool queue_put(struct byte_queue *queue, const u8 *bytes, unsigned int count)
{
	if (queue->count + count > sizeof(queue->bytes))
		return false;
	while (count--) {
		queue->bytes[(queue->head + queue->count) % sizeof(queue->bytes)] = *bytes++;
		queue->count++;
	}
	return true;
}

static u8 queue_get(struct byte_queue *queue)
{
	u8 byte = queue->bytes[queue->head];

	queue->head = (queue->head + 1) % sizeof(queue->bytes);
	queue->count--;
	return byte;
}

/* --- the interrupt lines ------------------------------------------------------- */

/* An interrupt, as amithlon_input_irq delivers a real one: the owner gets
 * its signal and the line stays disabled until it says AMITHLON_IRQ_ENABLE.
 * One that arrives in between is delivered then.
 */
static void line_raise(struct line *line)
{
	if (!line->owner)
		return;
	if (line->disabled) {
		line->pending = true;
		return;
	}
	line->disabled = 1;
	line->selected++;
	line->raised++;
	wake_up_interruptible(&line->wait);
	if (line->signal != -1 && pid_alive(line->owner) &&
	    !(READ_ONCE(line->owner->flags) & PF_EXITING))
		send_sig(line->signal, line->owner, 1);
}

static void line_release(struct line *line)
{
	struct task_struct *owner;
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	owner = line->owner;
	line->owner = NULL;
	line->file = NULL;
	line->disabled = line->selected = 0;
	line->pending = false;
	spin_unlock_irqrestore(&lock, flags);
	if (owner) {
		wake_up_interruptible(&line->wait);
		put_task_struct(owner);
	}
}

/* May the keyboard send its next byte? The thread that takes the keyboard
 * interrupts is the one that runs the Amiga; amithlon_key_pace.h has the
 * rule. Before the emulator has asked for the interrupt there is no rule.
 */
static bool keyboard_ready(void)
{
	return !KEYBOARD_LINE->owner || key_pace_ready(&keyboard.pace, KEYBOARD_LINE->owner);
}

/* --- the controller ------------------------------------------------------------ */

/* Moves the next byte into the output register if it is free, keyboard
 * first, and interrupts. "reading" says that this happens inside a read of
 * the data port; see DEFERRED_IRQ_NS.
 */
static void controller_fill(bool reading)
{
	struct line *line;

	if (controller.output_full)
		return;
	if (keyboard.queue.count && !(controller.mode & MODE_KEYBOARD_OFF) && keyboard_ready()) {
		controller.output = queue_get(&keyboard.queue);
		controller.output_from_mouse = false;
		line = (controller.mode & MODE_KEYBOARD_IRQ) ? KEYBOARD_LINE : NULL;
	} else if (mouse.queue.count && !(controller.mode & MODE_MOUSE_OFF)) {
		controller.output = queue_get(&mouse.queue);
		controller.output_from_mouse = true;
		line = (controller.mode & MODE_MOUSE_IRQ) ? MOUSE_LINE : NULL;
	} else {
		if (keyboard.queue.count && !(controller.mode & MODE_KEYBOARD_OFF))
			hrtimer_start(&controller.timer, ns_to_ktime(KEY_PACE_POLL_NS),
				      HRTIMER_MODE_REL);
		return;
	}
	controller.output_full = true;
	if (!line)
		return;
	if (reading) {
		controller.deferred = line;
		hrtimer_start(&controller.timer, ns_to_ktime(DEFERRED_IRQ_NS), HRTIMER_MODE_REL);
	} else {
		line_raise(line);
	}
}

/* Either a deferred interrupt is due, or the keyboard may be ready again. */
static enum hrtimer_restart controller_timer(struct hrtimer *timer)
{
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	if (controller.output_full && controller.deferred)
		line_raise(controller.deferred);
	controller.deferred = NULL;
	controller_fill(false);
	spin_unlock_irqrestore(&lock, flags);
	return HRTIMER_NORESTART;
}

/* An answer of the controller itself. It replaces whatever is waiting. */
static void controller_answer(u8 byte)
{
	controller.output = byte;
	controller.output_full = true;
	controller.output_from_mouse = false;
	controller.deferred = NULL;
}

/* --- the keyboard -------------------------------------------------------------- */

/* Keys 96 to 127 of the Linux numbering that a PC keyboard sends with an
 * 0xe0 prefix. Keys 1 to 88 need no table: Linux numbered them after the
 * codes of scan code set 1.
 */
static const u8 prefixed_keys[32] = {
	[KEY_KPENTER - 96] = 0x1c, [KEY_RIGHTCTRL - 96] = 0x1d, [KEY_KPSLASH - 96] = 0x35,
	[KEY_SYSRQ - 96] = 0x37, [KEY_RIGHTALT - 96] = 0x38, [KEY_HOME - 96] = 0x47,
	[KEY_UP - 96] = 0x48, [KEY_PAGEUP - 96] = 0x49, [KEY_LEFT - 96] = 0x4b,
	[KEY_RIGHT - 96] = 0x4d, [KEY_END - 96] = 0x4f, [KEY_DOWN - 96] = 0x50,
	[KEY_PAGEDOWN - 96] = 0x51, [KEY_INSERT - 96] = 0x52, [KEY_DELETE - 96] = 0x53,
	[KEY_LEFTMETA - 96] = 0x5b, [KEY_RIGHTMETA - 96] = 0x5c, [KEY_COMPOSE - 96] = 0x5d,
};

/* The scan code of a key, going down: 0 bytes if it has none. The codes are
 * those of scan code set 1, which is what the controller's translation
 * makes of the keyboard's set 2 and what the emulator asks for; the
 * untranslated set is not provided.
 */
static unsigned int key_code(unsigned int key, u8 *bytes)
{
	if (key >= 1 && key <= 88) {
		bytes[0] = (u8)key;
		return 1;
	}
	if (key >= 96 && key < 128 && prefixed_keys[key - 96]) {
		bytes[0] = 0xe0;
		bytes[1] = prefixed_keys[key - 96];
		return 2;
	}
	return 0;
}

/* Can the emulator be told about keys now? */
static bool keyboard_open(void)
{
	return keyboard.scanning && KEYBOARD_LINE->owner;
}

/* The keys let go of while the emulator could not be told, now that it can.
 * In the same process they are sent: that is a reset of the Amiga, F12-R,
 * in which the emulator gives the interrupt back and asks for it again,
 * and the keys are usually let go of in between. Its own idea of what is
 * held survives the reset, and with the release of F12 lost it took F12
 * for held: it swallowed what was typed and reset the Amiga at every R, C
 * or K (a tester, 2026-10-28). A new process (F12-C, F12-K) holds nothing
 * yet, and is sent nothing: releases first made it lose the first key
 * typed. Call with the lock held; the caller moves the bytes on
 * (controller_fill()).
 */
static void keyboard_owed(void)
{
	unsigned int key;
	u8 bytes[2];

	if (!keyboard_open())
		return;
	if (task_tgid_nr(KEYBOARD_LINE->owner) == keyboard.down_in) {
		for_each_set_bit(key, keyboard.owed, 128) {
			unsigned int count = key_code(key, bytes);

			bytes[count - 1] |= 0x80;
			if (!queue_put(&keyboard.queue, bytes, count))
				keyboard.dropped++;
		}
	} else {
		bitmap_zero(keyboard.down, 128);
	}
	bitmap_zero(keyboard.owed, 128);
}

/* A key went down or up. */
static void keyboard_key(unsigned int key, bool down)
{
	u8 bytes[2];
	unsigned int count;

	/* F12 is the key of the emulator's own combinations: held with R it
	 * resets the Amiga, with C it starts the emulator again ("hard
	 * reset"), with K too ("restart the emulation from scratch"), as the
	 * Readme of the AmigaOS XL CD says. The emulator itself waits for
	 * them behind Print Screen, 0xe0 0x37, and swallows every key while
	 * that is held (eavesdrop_fn() in its disassembly); Print Screen is
	 * the key for a picture of the screen here (hotkey()), and the Amiga
	 * has no F12. So F12 goes to the emulator as Print Screen.
	 */
	if (key == KEY_F12)
		key = KEY_SYSRQ;
	count = key_code(key, bytes);
	if (!count)
		return;
	/* Not while the keyboard is switched off, nor while no emulator has
	 * the keyboard's interrupt: between the end
	 * of one and the start of the next (F12-C, F12-K) the keys let go of
	 * would wait here, and the new emulator lost the first key typed
	 * after them ("echo" came as "cho"). Only the release of a key the
	 * emulator was told went down is kept, for keyboard_owed().
	 */
	if (!keyboard_open()) {
		if (!down && test_and_clear_bit(key, keyboard.down))
			set_bit(key, keyboard.owed);
		else
			keyboard.dropped++;
		return;
	}
	if (down) {
		if (bitmap_empty(keyboard.down, 128))
			keyboard.down_in = task_tgid_nr(KEYBOARD_LINE->owner);
		set_bit(key, keyboard.down);
		clear_bit(key, keyboard.owed);
	} else {
		bytes[count - 1] |= 0x80;
		clear_bit(key, keyboard.down);
	}
	/* A key that does not fit is lost, like on a keyboard whose buffer is full. */
	if (queue_put(&keyboard.queue, bytes, count))
		controller_fill(false);
	else
		keyboard.dropped++;
}

static void keyboard_answer(const u8 *bytes, unsigned int count)
{
	/* A keyboard that is spoken to stops what it was sending. */
	keyboard.queue.count = 0;
	keyboard.pace.taken = false;
	queue_put(&keyboard.queue, bytes, count);
}

/* A byte written to the keyboard. Returns the LED bits if they were set,
 * otherwise -1.
 */
static int keyboard_command(u8 byte)
{
	static const u8 identity[] = {ACK, 0xab, 0x41}, passed[] = {ACK, 0xaa};
	static const u8 scan_set[] = {ACK, 2}, ack[] = {ACK}, echo[] = {0xee};
	u8 argument_of = keyboard.awaiting_argument;

	keyboard.awaiting_argument = 0;
	if (argument_of) {
		if (argument_of == 0xf0 && byte == 0)
			keyboard_answer(scan_set, 2);
		else
			keyboard_answer(ack, 1);
		return argument_of == 0xed ? byte & 7 : -1;
	}
	switch (byte) {
	case 0xed:	/* set LEDs */
	case 0xf0:	/* scan code set */
	case 0xf3:	/* repeat rate: AmigaOS repeats keys itself, this keyboard never does */
		keyboard.awaiting_argument = byte;
		keyboard_answer(ack, 1);
		break;
	case 0xee:
		keyboard_answer(echo, 1);
		break;
	case 0xf2:
		keyboard_answer(identity, 3);
		break;
	case 0xf4:
	case 0xf5:
		keyboard.scanning = byte == 0xf4;
		keyboard_answer(ack, 1);
		keyboard_owed();
		break;
	case 0xff:
		keyboard.scanning = true;
		keyboard_answer(passed, 2);
		keyboard_owed();
		break;
	default:
		keyboard_answer(ack, 1);
	}
	return -1;
}

/* --- the mouse ----------------------------------------------------------------- */

/* Sends what has accumulated as one packet, unless the emulator is behind
 * with reading; then it stays accumulated and the pointer does not lag.
 */
static void mouse_report(void)
{
	u8 packet[4];
	int dx, dy, dz;

	if (!mouse.reporting) {
		mouse.dx = mouse.dy = mouse.dz = 0;
		mouse.changed = false;
		return;
	}
	if (!mouse.changed || mouse.queue.count)
		return;
	dx = clamp(mouse.dx, -127, 127);
	dy = clamp(mouse.dy, -127, 127);
	dz = clamp(mouse.dz, -7, 7);
	mouse.dx -= dx;
	mouse.dy -= dy;
	mouse.dz -= dz;
	mouse.sent_buttons = mouse.buttons;
	mouse.changed = mouse.dx || mouse.dy || mouse.dz;
	/* Linux counts y downwards and the wheel away from the user; the
	 * mouse counts both the other way. */
	dy = -dy;
	dz = -dz;
	packet[0] = 0x08 | (mouse.buttons & 7) | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0);
	packet[1] = (u8)dx;
	packet[2] = (u8)dy;
	if (mouse.id == 4)
		packet[3] = (dz & 0x0f) | ((mouse.buttons & 0x18) << 1);
	else
		packet[3] = (u8)dz;
	queue_put(&mouse.queue, packet, mouse.id ? 4 : 3);
	controller_fill(false);
}

/* A tap: the buttons go down now and up when the timer fires. */
static void mouse_click(u8 buttons)
{
	mouse.buttons |= buttons;
	mouse.tapped |= buttons;
	mouse.tap_retries = 0;
	mouse.changed = true;
	hrtimer_start(&mouse.tap_timer, ns_to_ktime(TAP_HOLD_NS), HRTIMER_MODE_REL);
}

static enum hrtimer_restart mouse_tap_timer(struct hrtimer *timer)
{
	enum hrtimer_restart result = HRTIMER_NORESTART;
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	if (mouse.reporting && (mouse.tapped & ~mouse.sent_buttons) && mouse.tap_retries++ < TAP_RETRIES) {
		hrtimer_forward_now(timer, ns_to_ktime(TAP_RETRY_NS));
		result = HRTIMER_RESTART;
	} else {
		mouse.buttons &= (u8)~mouse.tapped;
		mouse.tapped = 0;
		mouse.changed = mouse.changed || mouse.buttons != mouse.sent_buttons;
		mouse_report();
	}
	spin_unlock_irqrestore(&lock, flags);
	return result;
}

static void mouse_answer(const u8 *bytes, unsigned int count)
{
	mouse.queue.count = 0;
	queue_put(&mouse.queue, bytes, count);
}

static void mouse_defaults(void)
{
	mouse.reporting = false;
	mouse.rates[0] = mouse.rates[1] = mouse.rates[2] = 100;
	mouse.resolution = 2;
}

static void mouse_command(u8 byte)
{
	static const u8 ack[] = {ACK}, passed[] = {ACK, 0xaa, 0x00};
	u8 argument_of = mouse.awaiting_argument, answer[5] = {ACK};

	mouse.awaiting_argument = 0;
	if (argument_of == 0xf3) {
		mouse.rates[0] = mouse.rates[1];
		mouse.rates[1] = mouse.rates[2];
		mouse.rates[2] = byte;
		/* The sequences by which a driver asks for the wheel, and
		 * then for buttons four and five. The emulator tries the
		 * second one first and settles for what it gets. */
		if (mouse.rates[0] == 200 && mouse.rates[2] == 80) {
			if (mouse.rates[1] == 100 && mouse.id == 0)
				mouse.id = 3;
			else if (mouse.rates[1] == 200)
				mouse.id = 4;
		}
	} else if (argument_of == 0xe8) {
		mouse.resolution = byte & 3;
	}
	if (argument_of) {
		mouse_answer(ack, 1);
		return;
	}
	switch (byte) {
	case 0xe8:	/* resolution */
	case 0xf3:	/* sample rate */
		mouse.awaiting_argument = byte;
		mouse_answer(ack, 1);
		break;
	case 0xe9:	/* status */
		answer[1] = (mouse.reporting ? 0x20 : 0) | (mouse.buttons & 1) << 2 |
			    (mouse.buttons & 2) >> 1 | (mouse.buttons & 4) >> 1;
		answer[2] = mouse.resolution;
		answer[3] = mouse.rates[2];
		mouse_answer(answer, 4);
		break;
	case 0xeb:	/* read one packet: nothing has moved */
		answer[1] = 0x08 | (mouse.buttons & 7);
		mouse_answer(answer, mouse.id ? 5 : 4);
		break;
	case 0xf2:
		answer[1] = mouse.id;
		mouse_answer(answer, 2);
		break;
	case 0xf4:
	case 0xf5:
		mouse.reporting = byte == 0xf4;
		mouse.dx = mouse.dy = mouse.dz = 0;
		mouse.changed = false;
		mouse_answer(ack, 1);
		break;
	case 0xf6:
		mouse_defaults();
		mouse_answer(ack, 1);
		break;
	case 0xff:
		mouse_defaults();
		mouse.id = 0;
		mouse_answer(passed, 3);
		break;
	default:
		mouse_answer(ack, 1);
	}
}

/* --- the two ports, as the emulator uses them ---------------------------------- */

static u8 port_read(u8 port)
{
	u8 byte;

	controller.accesses++;
	if (port == AMITHLON_PS2_COMMAND_PORT)
		return STATUS_SYSTEM | STATUS_UNLOCKED |
		       (controller.output_full ? STATUS_OUTPUT_FULL : 0) |
		       (controller.output_full && controller.output_from_mouse ? STATUS_FROM_MOUSE : 0) |
		       (controller.last_write_command ? STATUS_COMMAND : 0);
	byte = controller.output;
	if (controller.output_full) {
		controller.output_full = false;
		controller.deferred = NULL;
		if (controller.output_from_mouse) {
			controller.mouse_bytes++;
			mouse_report();
		} else {
			controller.keyboard_bytes++;
			if (KEYBOARD_LINE->owner)
				key_pace_taken(&keyboard.pace, KEYBOARD_LINE->owner);
		}
		controller_fill(true);
	}
	return byte;
}

/* Returns the LED bits if the write set them, otherwise -1. */
static int port_write(u8 port, u8 byte)
{
	u8 command = controller.pending_command;
	int leds = -1;

	controller.accesses++;
	controller.last_write_command = port == AMITHLON_PS2_COMMAND_PORT;
	controller.pending_command = 0;
	if (port == AMITHLON_PS2_COMMAND_PORT) {
		switch (byte) {
		case 0x20:
			controller_answer(controller.mode);
			break;
		case 0x60:	/* write the command byte */
		case 0xd1:	/* write the output port: accepted and ignored */
		case 0xd4:	/* the next byte is for the mouse */
			controller.pending_command = byte;
			break;
		case 0xa7:
			controller.mode |= MODE_MOUSE_OFF;
			break;
		case 0xa8:
			controller.mode &= (u8)~MODE_MOUSE_OFF;
			break;
		case 0xa9:	/* test the mouse port */
		case 0xab:	/* test the keyboard port */
			controller_answer(0x00);
			break;
		case 0xaa:	/* self test */
			controller_answer(0x55);
			break;
		case 0xad:
			controller.mode |= MODE_KEYBOARD_OFF;
			break;
		case 0xae:
			controller.mode &= (u8)~MODE_KEYBOARD_OFF;
			break;
		}
	} else if (command == 0x60) {
		controller.mode = byte;
	} else if (command == 0xd4) {
		mouse_command(byte);
	} else if (command != 0xd1) {
		leds = keyboard_command(byte);
	}
	controller_fill(false);
	return leds;
}

static int set_led(struct input_handle *handle, void *data)
{
	int leds = *(int *)data;

	if (test_bit(EV_LED, handle->dev->evbit)) {
		input_inject_event(handle, EV_LED, LED_SCROLLL, !!(leds & 1));
		input_inject_event(handle, EV_LED, LED_NUML, !!(leds & 2));
		input_inject_event(handle, EV_LED, LED_CAPSL, !!(leds & 4));
		input_inject_event(handle, EV_SYN, SYN_REPORT, 0);
	}
	return 0;
}

static struct input_handler bridge_handler;

static long control_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct amithlon_ps2_access access;
	unsigned long flags;
	int leds = -1;

	if (cmd != AMITHLON_PS2_ACCESS)
		return -ENOTTY;
	if (copy_from_user(&access, (void __user *)arg, sizeof(access)))
		return -EFAULT;
	if (access.port != AMITHLON_PS2_DATA_PORT && access.port != AMITHLON_PS2_COMMAND_PORT)
		return -EINVAL;
	spin_lock_irqsave(&lock, flags);
	if (access.write)
		leds = port_write(access.port, access.value);
	else
		access.value = port_read(access.port);
	spin_unlock_irqrestore(&lock, flags);
	if (leds >= 0)
		input_handler_for_each_handle(&bridge_handler, &leds, set_led);
	if (!access.write && copy_to_user((void __user *)arg, &access, sizeof(access)))
		return -EFAULT;
	return 0;
}

static int control_open(struct inode *inode, struct file *file)
{
	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	return nonseekable_open(inode, file);
}

static const struct file_operations control_ops = {
	.owner = THIS_MODULE,
	.open = control_open,
	.unlocked_ioctl = control_ioctl,
};

/* --- /dev/irq1 and /dev/irq12 -------------------------------------------------- */

static int line_open(struct inode *inode, struct file *file)
{
	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	file->private_data = container_of(inode->i_cdev, struct line, cdev);
	return nonseekable_open(inode, file);
}

static int line_close(struct inode *inode, struct file *file)
{
	struct line *line = file->private_data;

	if (line->file == file)
		line_release(line);
	return 0;
}

/* The requests the emulator makes: REQUEST, ENABLE and, when it shuts
 * down, FREE. DISABLE is its counterpart. The rest of the original
 * interface (skipping, consent, statistics, simulation) is not provided.
 */
static long line_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct line *line = file->private_data;
	struct amithlon_irq_request request;
	unsigned long flags;
	long result = 0;

	if (cmd == AMITHLON_IRQ_REQUEST) {
		if (copy_from_user(&request, (void __user *)arg, sizeof(request)))
			return -EFAULT;
		if ((file->f_flags & O_ACCMODE) != O_RDWR)
			return -EACCES;
		if ((request.signal != -1 && (request.signal < 1 || request.signal > _NSIG)) ||
		    ((u32)request.flags & ~AMITHLON_IRQ_FLAGS))
			return -EINVAL;
		spin_lock_irqsave(&lock, flags);
		if (line->file) {
			result = -EBUSY;
		} else {
			get_task_struct(current);
			line->owner = current;
			line->file = file;
			line->signal = request.signal;
			/* A byte that came while nobody had the line, which
			 * is the case for a moment whenever the Amiga is
			 * reset, raised an interrupt that went nowhere, and
			 * there is no further one until that byte has been
			 * read. Raise it again for the new owner.
			 */
			if (controller.output_full &&
			    controller.output_from_mouse == (line == MOUSE_LINE) &&
			    (controller.mode & (line == MOUSE_LINE ? MODE_MOUSE_IRQ : MODE_KEYBOARD_IRQ)))
				line_raise(line);
			if (line == KEYBOARD_LINE) {
				keyboard_owed();
				controller_fill(false);
			}
		}
		spin_unlock_irqrestore(&lock, flags);
		return result;
	}
	if (cmd < AMITHLON_IRQ_FREE || cmd > AMITHLON_IRQ_SIMULATE)
		return -ENOSYS;
	if (line->file != file)
		return -EPERM;
	if (cmd == AMITHLON_IRQ_FREE) {
		line_release(line);
		return 0;
	}
	spin_lock_irqsave(&lock, flags);
	switch (cmd) {
	case AMITHLON_IRQ_ENABLE:
		if (line->disabled && !--line->disabled && line->pending) {
			line->pending = false;
			line_raise(line);
		}
		break;
	case AMITHLON_IRQ_DISABLE:
		line->disabled++;
		break;
	default:
		result = -EOPNOTSUPP;
	}
	spin_unlock_irqrestore(&lock, flags);
	return result;
}

static long line_compat_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	return line_ioctl(file, cmd, (unsigned long)compat_ptr(arg));
}

static __poll_t line_poll(struct file *file, poll_table *wait)
{
	struct line *line = file->private_data;
	unsigned long flags;
	__poll_t result;

	poll_wait(file, &line->wait, wait);
	spin_lock_irqsave(&lock, flags);
	if (line->file != file) {
		result = EPOLLERR | EPOLLNVAL;
	} else {
		result = line->selected ? EPOLLIN | EPOLLRDNORM : 0;
		line->selected = 0;
	}
	spin_unlock_irqrestore(&lock, flags);
	return result;
}

static const struct file_operations line_ops = {
	.owner = THIS_MODULE,
	.open = line_open,
	.release = line_close,
	.unlocked_ioctl = line_ioctl,
	.compat_ioctl = line_compat_ioctl,
	.poll = line_poll,
};

/* --- /ps2-keys: the keys for the PC itself ------------------------------------- */

/* Volume, screen brightness and keyboard light. A PC keyboard sends the
 * volume keys with an 0xe0 prefix, the others not at all, and the
 * emulator's keyboard table has none of them: they were never passed on
 * (keyboard_key() drops every key it has no code for). Now /hotkeys acts on
 * them.
 *
 * And the keys for a picture of the screen: Print Screen, which Linux
 * reports as KEY_SYSRQ (with or without Alt; KEY_PRINT on a few keyboards),
 * and F13, which Apple's keyboards have instead. Print Screen did reach the
 * emulator, as 0xe0 0x37, but the emulator's default key table has no
 * Amiga key for that code, so AmigaOS never saw it; only a key map set
 * with Amithlon's "setconfig keyboardmap" could have given it a meaning.
 * F13 was dropped here like the volume keys.
 *
 * Returns 0 for any other key, 1 for a key that does something once per
 * press, 2 for one that steps a level and may be held.
 */
static int hotkey(unsigned int key)
{
	switch (key) {
	case KEY_MUTE:
	case KEY_KBDILLUMTOGGLE:
	case KEY_SYSRQ:
	case KEY_PRINT:
	case KEY_F13:
		return 1;
	case KEY_VOLUMEDOWN:
	case KEY_VOLUMEUP:
	case KEY_BRIGHTNESSDOWN:
	case KEY_BRIGHTNESSUP:
	case KEY_KBDILLUMDOWN:
	case KEY_KBDILLUMUP:
		return 2;
	}
	return 0;
}

/* Called with the lock held. While nobody reads the device a press is
 * dropped, so that none is acted on long after it was made.
 */
static void hotkey_put(const struct input_dev *dev, unsigned int key, bool repeat)
{
	struct amithlon_ps2_key *record;

	if (!hotkeys.readers)
		return;
	if (hotkeys.count == HOTKEY_QUEUE) {
		hotkeys.lost++;
		hotkeys.lost_since++;
		return;
	}
	record = &hotkeys.queue[(hotkeys.head + hotkeys.count++) % HOTKEY_QUEUE];
	memset(record, 0, sizeof(*record));
	record->code = (u16)key;
	record->repeat = repeat;
	record->lost = (u8)min(hotkeys.lost_since, 255U);
	hotkeys.lost_since = 0;
	strscpy(record->device, dev->name ?: "an input device", sizeof(record->device));
	hotkeys.passed++;
	wake_up_interruptible(&hotkeys.wait);
}

static int hotkeys_open(struct inode *inode, struct file *file)
{
	unsigned long flags;

	if (!capable(CAP_SYS_ADMIN))
		return -EPERM;
	spin_lock_irqsave(&lock, flags);
	hotkeys.readers++;
	spin_unlock_irqrestore(&lock, flags);
	return nonseekable_open(inode, file);
}

static int hotkeys_close(struct inode *inode, struct file *file)
{
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	if (!--hotkeys.readers)
		hotkeys.count = 0;
	spin_unlock_irqrestore(&lock, flags);
	return 0;
}

static ssize_t hotkeys_read(struct file *file, char __user *buffer, size_t size, loff_t *offset)
{
	struct amithlon_ps2_key records[8];
	unsigned int count = 0;
	unsigned long flags;

	if (size < sizeof(records[0]))
		return -EINVAL;
	for (;;) {
		spin_lock_irqsave(&lock, flags);
		while (hotkeys.count && count < size / sizeof(records[0]) && count < ARRAY_SIZE(records)) {
			records[count++] = hotkeys.queue[hotkeys.head];
			hotkeys.head = (hotkeys.head + 1) % HOTKEY_QUEUE;
			hotkeys.count--;
		}
		spin_unlock_irqrestore(&lock, flags);
		if (count)
			break;
		if (file->f_flags & O_NONBLOCK)
			return -EAGAIN;
		if (wait_event_interruptible(hotkeys.wait, READ_ONCE(hotkeys.count)))
			return -ERESTARTSYS;
	}
	if (copy_to_user(buffer, records, count * sizeof(records[0])))
		return -EFAULT;
	return (ssize_t)(count * sizeof(records[0]));
}

static __poll_t hotkeys_poll(struct file *file, poll_table *wait)
{
	poll_wait(file, &hotkeys.wait, wait);
	return READ_ONCE(hotkeys.count) ? EPOLLIN | EPOLLRDNORM : 0;
}

static const struct file_operations hotkeys_ops = {
	.owner = THIS_MODULE,
	.open = hotkeys_open,
	.release = hotkeys_close,
	.read = hotkeys_read,
	.poll = hotkeys_poll,
};

/* --- Linux input devices ------------------------------------------------------- */

/* Keys that are held while the pointer is used: they do not make a touch
 * that follows them a palm.
 */
/* The power button as a key. ACPI's own power button (PNP0C0C, or the fixed
 * one) sends process 1 a signal by itself (CONFIG_ACPI_TINY_POWER_BUTTON in
 * kernel-build/amithlon.config), and /session switches the machine off in
 * good order. Many Intel laptops since about 2019, those with "Modern
 * Standby", report the press elsewhere: to Intel's HID event device
 * (INT33D5 and later), whose driver, intel-hid, makes it KEY_POWER, and on
 * some to the "virtual button" device, intel-vbtn, the same. The ACPI button
 * is there on such a machine but never pressed; an ASUS TUF Dash F15 of 2022
 * could only be switched off by holding the button (2026-10-18). So the key
 * sends the same signal, as from the kernel: amithlon.power_button=off
 * ignores it too. A keyboard's own power key, where one has it, does the
 * same. On a machine that reports a press both ways, the second signal
 * comes while the machine is already being switched off and changes
 * nothing.
 */
#ifdef CONFIG_ACPI_TINY_POWER_BUTTON_SIGNAL
#define POWER_SIGNAL CONFIG_ACPI_TINY_POWER_BUTTON_SIGNAL
#else
#define POWER_SIGNAL 38
#endif

static void power_key(const struct input_dev *dev)
{
	pr_info("amithlon_ps2: power key from %s\n", dev->name ?: "an input device");
	kill_cad_pid(POWER_SIGNAL, 1);
}

/* --- the touchpad pointer ------------------------------------------------------ */

/* Reports the buttons as they now are, and the end of the report. With the
 * lock held. */
static void pointer_buttons(u8 buttons)
{
	input_report_key(pointer.dev, BTN_LEFT, buttons & TOUCH_LEFT);
	input_report_key(pointer.dev, BTN_RIGHT, buttons & TOUCH_RIGHT);
	input_report_key(pointer.dev, BTN_MIDDLE, buttons & TOUCH_MIDDLE);
	input_sync(pointer.dev);
}

/* A tap goes up again 40 ms after it went down: a program that looks at the
 * buttons once a frame would miss a press and release in the same report. */
static enum hrtimer_restart pointer_tap_timer(struct hrtimer *timer)
{
	unsigned long flags;

	spin_lock_irqsave(&lock, flags);
	pointer.tapped = 0;
	if (pointer.dev)
		pointer_buttons(pointer.buttons);
	spin_unlock_irqrestore(&lock, flags);
	return HRTIMER_NORESTART;
}

static int pointer_create(void)
{
	struct input_dev *dev = input_allocate_device();
	unsigned long flags;
	int result;

	if (!dev)
		return -ENOMEM;
	dev->name = "Amithlon touchpad pointer";
	dev->phys = POINTER_PHYS;
	dev->id.bustype = BUS_VIRTUAL;
	input_set_capability(dev, EV_REL, REL_X);
	input_set_capability(dev, EV_REL, REL_Y);
	input_set_capability(dev, EV_REL, REL_WHEEL);
	input_set_capability(dev, EV_KEY, BTN_LEFT);
	input_set_capability(dev, EV_KEY, BTN_RIGHT);
	input_set_capability(dev, EV_KEY, BTN_MIDDLE);
	result = input_register_device(dev);
	if (result) {
		input_free_device(dev);
		return result;
	}
	spin_lock_irqsave(&lock, flags);
	pointer.dev = dev;
	spin_unlock_irqrestore(&lock, flags);
	pr_info("amithlon_ps2: touchpads now move \"%s\", not the PS/2 mouse\n", dev->name);
	return 0;
}

static DEFINE_MUTEX(pointer_mutex);

static int pointer_set(const char *value, const struct kernel_param *parameter)
{
	bool on;
	int result = kstrtobool(value, &on);

	if (result)
		return result;
	if (!on)
		return pointer.dev ? -EBUSY : 0;	/* once there, it stays until unloading */
	mutex_lock(&pointer_mutex);
	result = pointer.dev ? 0 : pointer_create();
	mutex_unlock(&pointer_mutex);
	return result;
}

static int pointer_get(char *buffer, const struct kernel_param *parameter)
{
	return sysfs_emit(buffer, "%c\n", pointer.dev ? 'Y' : 'N');
}

static const struct kernel_param_ops pointer_ops = {
	.set = pointer_set,
	.get = pointer_get,
};
module_param_cb(pointer, &pointer_ops, NULL, 0644);
MODULE_PARM_DESC(pointer, "1: touchpads move a mouse of Linux, \"Amithlon touchpad pointer\", not the PS/2 one");

static bool qualifier(unsigned int key)
{
	return key == KEY_LEFTCTRL || key == KEY_RIGHTCTRL || key == KEY_LEFTSHIFT ||
	       key == KEY_RIGHTSHIFT || key == KEY_LEFTALT || key == KEY_RIGHTALT ||
	       key == KEY_LEFTMETA || key == KEY_RIGHTMETA;
}

static void bridge_event(struct input_handle *handle, unsigned int type, unsigned int code,
			 int value)
{
	struct source *source = container_of(handle, struct source, handle);
	const char *first = NULL;
	unsigned long flags;
	bool power = false;
	u8 button = 0;

	spin_lock_irqsave(&lock, flags);
	if (type == EV_KEY && code == KEY_POWER) {
		/* Not for the Amiga either: see power_key(). */
		if (value != 2 && !source->keys++)
			first = "key";
		power = value == 1;
	} else if (type == EV_KEY && code < BTN_MISC && hotkey(code)) {
		/* Not for the Amiga, and no typing either: a touch right after
		 * one is no palm. */
		if (value != 2 && !source->keys++)
			first = "key";
		if (value == 1 || (value == 2 && hotkey(code) == 2))
			hotkey_put(handle->dev, code, value == 2);
	} else if (type == EV_KEY && code < BTN_MISC) {
		/* value 2 is Linux repeating a held key. */
		if (value != 2) {
			if (!source->keys++)
				first = "key";
			if (value && !qualifier(code)) {
				keyboard.typed = jiffies;
				keyboard.typed_valid = true;
			}
			keyboard_key(code, value);
		}
	} else if (type == EV_KEY) {
		button = touch_button(&source->touch, code, value);
		if (!button) {
			switch (code) {
			case BTN_LEFT:
				button = 0x01;
				break;
			case BTN_RIGHT:
				button = 0x02;
				break;
			case BTN_MIDDLE:
				button = 0x04;
				break;
			case BTN_SIDE:
			case BTN_BACK:
				button = 0x08;
				break;
			case BTN_EXTRA:
			case BTN_FORWARD:
				button = 0x10;
				break;
			}
		}
		if (button && source->touch.surface && pointer.dev) {
			if (!source->buttons++)
				first = "button";
			pointer.buttons = value ? pointer.buttons | button : pointer.buttons & (u8)~button;
			pointer_buttons(pointer.buttons | pointer.tapped);
		} else if (button) {
			if (!source->buttons++)
				first = "button";
			mouse.buttons = value ? mouse.buttons | button : mouse.buttons & (u8)~button;
			mouse.changed = mouse.changed || mouse.buttons != mouse.sent_buttons;
		}
	} else if (type == EV_REL && value) {
		if (!source->movements++)
			first = "movement";
		if (code == REL_X)
			mouse.dx += value;
		else if (code == REL_Y)
			mouse.dy += value;
		else if (code == REL_WHEEL)
			mouse.dz += value;
		mouse.changed = true;
	} else if (type == EV_SYN && code == SYN_REPORT) {
		if (source->touch.surface) {
			struct touch_result result;
			bool typing = keyboard.typed_valid &&
				      time_before(jiffies, keyboard.typed + msecs_to_jiffies(TYPING_MS));

			touch_report(&source->touch, handle->dev, typing, clamp(touch_speed, 10U, 1000U),
				     touch_taps, &result);
			if (source->touch.fingers && !source->touches++)
				first = "touch";
			if (pointer.dev) {
				input_report_rel(pointer.dev, REL_X, result.dx);
				input_report_rel(pointer.dev, REL_Y, result.dy);
				input_report_rel(pointer.dev, REL_WHEEL, result.wheel);
				if (result.click) {
					pointer.tapped |= result.click;
					hrtimer_start(&pointer.tap_timer, ns_to_ktime(TAP_HOLD_NS), HRTIMER_MODE_REL);
				}
				pointer_buttons(pointer.buttons | pointer.tapped);
				result.dx = result.dy = result.wheel = 0;
				result.click = 0;
			}
			mouse.dx += result.dx;
			mouse.dy += result.dy;
			mouse.dz += result.wheel;
			if (result.dx || result.dy || result.wheel)
				mouse.changed = true;
			if (result.click)
				mouse_click(result.click);
		}
		mouse_report();
	}
	spin_unlock_irqrestore(&lock, flags);
	if (first)
		pr_info("amithlon_ps2: first %s from %s\n", first, handle->dev->name ?: "an input device");
	if (power)
		power_key(handle->dev);
}

/* How the device is connected, for the log. */
static const char *bus_name(const struct input_dev *dev)
{
	switch (dev->id.bustype) {
	case BUS_I8042:
		return "PS/2";
	case BUS_USB:
		return "USB";
	case BUS_I2C:
		return "I2C";
	case BUS_BLUETOOTH:
		return "Bluetooth";
	case BUS_VIRTUAL:
		return "virtual";
	case BUS_HOST:
		return "the machine itself";
	default:
		return "another bus";
	}
}

static int bridge_connect(struct input_handler *handler, struct input_dev *dev,
			  const struct input_device_id *id)
{
	struct source *source;
	int result;

	source = kzalloc(sizeof(*source), GFP_KERNEL);
	if (!source)
		return -ENOMEM;
	source->handle.dev = dev;
	source->handle.handler = handler;
	source->handle.name = "amithlon_ps2";
	/* Its own pointer is for others. Its events would come back here, under
	 * the lock they are sent with. */
	if (dev->phys && !strcmp(dev->phys, POINTER_PHYS)) {
		kfree(source);
		return -ENODEV;
	}
	touch_setup(&source->touch, dev);
	/* A device that only reports positions and is no touch surface has
	 * nothing for the Amiga: the motion sensor of a Mac (applesmc), whose
	 * driver reads the sensor twenty times a second while the device is
	 * open, an accelerometer, a joystick without buttons. */
	if (!source->touch.surface && !test_bit(EV_KEY, dev->evbit) && !test_bit(EV_REL, dev->evbit)) {
		pr_info("amithlon_ps2: not using %s (%s): it only reports positions and is no touch surface\n",
			dev->name ?: "an input device", bus_name(dev));
		kfree(source);
		return -ENODEV;
	}
	result = input_register_handle(&source->handle);
	if (result)
		goto free;
	result = input_open_device(&source->handle);
	if (result)
		goto unregister;
	if (source->touch.surface)
		pr_info("amithlon_ps2: using %s (%s; a touch surface with %d by %d units to the millimetre%s)\n",
			dev->name ?: "an input device", bus_name(dev), source->touch.units_x,
			source->touch.units_y,
			source->touch.button_pad ? ", which is its own button" : "");
	else
		pr_info("amithlon_ps2: using %s (%s)\n", dev->name ?: "an input device", bus_name(dev));
	return 0;
unregister:
	input_unregister_handle(&source->handle);
free:
	kfree(source);
	return result;
}

static void bridge_disconnect(struct input_handle *handle)
{
	input_close_device(handle);
	input_unregister_handle(handle);
	kfree(container_of(handle, struct source, handle));
}

/* Everything with keys or buttons, everything that moves, and everything
 * that reports positions. Of the last kind only touch surfaces are
 * understood (touch.c); of a tablet or a joystick only the buttons.
 */
static const struct input_device_id bridge_ids[] = {
	{ .flags = INPUT_DEVICE_ID_MATCH_EVBIT, .evbit = { BIT_MASK(EV_KEY) } },
	{ .flags = INPUT_DEVICE_ID_MATCH_EVBIT, .evbit = { BIT_MASK(EV_REL) } },
	{ .flags = INPUT_DEVICE_ID_MATCH_EVBIT, .evbit = { BIT_MASK(EV_ABS) } },
	{ }
};
MODULE_DEVICE_TABLE(input, bridge_ids);

static struct input_handler bridge_handler = {
	.event = bridge_event,
	.connect = bridge_connect,
	.disconnect = bridge_disconnect,
	.name = "amithlon_ps2",
	.id_table = bridge_ids,
};

/* --- /proc/amithlon_ps2 -------------------------------------------------------- */

static int show_source(struct input_handle *handle, void *data)
{
	const struct source *source = container_of(handle, struct source, handle);

	seq_printf(data, "%s (%s%s): %lu key events, %lu button events, %lu movements, %lu touches\n",
		   handle->dev->name ?: "an input device", bus_name(handle->dev),
		   source->touch.surface ? ", touch surface" : "", source->keys, source->buttons,
		   source->movements, source->touches);
	return 0;
}

/* The counts are read as they are, without the lock: they are for a person. */
static int show(struct seq_file *file, void *unused)
{
	seq_printf(file, "the emulator has used the controller's ports %lu times and taken %lu bytes "
		   "from the keyboard and %lu from the mouse\n",
		   controller.accesses, controller.keyboard_bytes, controller.mouse_bytes);
	seq_printf(file, "keyboard: %s, interrupt %s and raised %lu times, %lu keys not passed on\n",
		   keyboard.scanning ? "sending" : "told not to send",
		   KEYBOARD_LINE->owner ? "requested by the emulator" : "not requested",
		   KEYBOARD_LINE->raised, keyboard.dropped);
	seq_printf(file, "mouse: %s, kind %u, interrupt %s and raised %lu times\n",
		   mouse.reporting ? "reporting" : "not asked to report", mouse.id,
		   MOUSE_LINE->owner ? "requested by the emulator" : "not requested", MOUSE_LINE->raised);
	seq_printf(file, "keys for volume, brightness, keyboard light and pictures: %lu passed to /hotkeys, "
		   "%lu lost%s\n",
		   hotkeys.passed, hotkeys.lost, hotkeys.readers ? "" : "; nobody reads them");
	input_handler_for_each_handle(&bridge_handler, file, show_source);
	return 0;
}

/* --- loading and unloading ----------------------------------------------------- */

static void remove_line(unsigned int index)
{
	cdev_del(&lines[index].cdev);
	unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, irq_numbers[index]), 1);
}

static int add_device(struct cdev *cdev, const struct file_operations *ops, unsigned int minor)
{
	dev_t dev = MKDEV(AMITHLON_MAJOR, minor);
	int result = register_chrdev_region(dev, 1, "amithlon_ps2");

	if (result)
		return result;
	cdev_init(cdev, ops);
	cdev->owner = THIS_MODULE;
	result = cdev_add(cdev, dev, 1);
	if (result)
		unregister_chrdev_region(dev, 1);
	return result;
}

static int __init bridge_init(void)
{
	unsigned int i;
	int result;

	/* The state a PC's firmware leaves behind: both interrupts on, scan
	 * codes translated, the keyboard scanning, the mouse silent. */
	controller.mode = MODE_KEYBOARD_IRQ | MODE_MOUSE_IRQ | MODE_SYSTEM | MODE_TRANSLATE;
	keyboard.scanning = true;
	mouse_defaults();
	hrtimer_setup(&controller.timer, controller_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	hrtimer_setup(&mouse.tap_timer, mouse_tap_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	hrtimer_setup(&pointer.tap_timer, pointer_tap_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	init_waitqueue_head(&hotkeys.wait);

	for (i = 0; i < ARRAY_SIZE(lines); i++) {
		init_waitqueue_head(&lines[i].wait);
		result = add_device(&lines[i].cdev, &line_ops, irq_numbers[i]);
		if (result)
			goto remove_lines;
	}
	result = add_device(&control, &control_ops, AMITHLON_PS2_MINOR);
	if (result)
		goto remove_lines;
	result = add_device(&hotkey_device, &hotkeys_ops, AMITHLON_PS2_KEYS_MINOR);
	if (result)
		goto remove_control;
	result = input_register_handler(&bridge_handler);
	if (result)
		goto remove_hotkeys;
	/* Only for looking at: nothing is wrong without it. */
	proc_create_single("amithlon_ps2", 0444, NULL, show);
	pr_info("amithlon_ps2: keyboards and mice of Linux appear as a PS/2 controller\n");
	return 0;
remove_hotkeys:
	cdev_del(&hotkey_device);
	unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, AMITHLON_PS2_KEYS_MINOR), 1);
remove_control:
	cdev_del(&control);
	unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, AMITHLON_PS2_MINOR), 1);
remove_lines:
	while (i--)
		remove_line(i);
	return result;
}

static void __exit bridge_exit(void)
{
	unsigned int i;

	remove_proc_entry("amithlon_ps2", NULL);
	input_unregister_handler(&bridge_handler);
	hrtimer_cancel(&mouse.tap_timer);
	hrtimer_cancel(&pointer.tap_timer);
	if (pointer.dev)
		input_unregister_device(pointer.dev);
	cdev_del(&hotkey_device);
	unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, AMITHLON_PS2_KEYS_MINOR), 1);
	cdev_del(&control);
	unregister_chrdev_region(MKDEV(AMITHLON_MAJOR, AMITHLON_PS2_MINOR), 1);
	for (i = 0; i < ARRAY_SIZE(lines); i++)
		remove_line(i);
	hrtimer_cancel(&controller.timer);
}
module_init(bridge_init);
module_exit(bridge_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Amithlon: Linux keyboards and mice as the PS/2 controller the emulator drives");
