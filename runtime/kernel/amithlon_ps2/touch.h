/* SPDX-License-Identifier: GPL-2.0-only */
/* amithlon_ps2: touchpads, as the mouse the emulator knows. See touch.c. */
#ifndef AMITHLON_PS2_TOUCH_H
#define AMITHLON_PS2_TOUCH_H

#include <linux/input.h>
#include <linux/types.h>

/* Fingers followed at once. A touchpad reports up to five; the rules in
 * touch.c need three. */
#define TOUCH_FINGERS 5

/* The bits of a PS/2 mouse packet's buttons, as main.c keeps them. */
#define TOUCH_LEFT 0x01
#define TOUCH_RIGHT 0x02
#define TOUCH_MIDDLE 0x04

/* What two fingers on the pad are doing. */
enum touch_pair {
	PAIR_UNDECIDED,		/* they have not moved far enough to tell */
	PAIR_SCROLL,		/* both move: the wheel */
	PAIR_POINT,		/* one rests and one moves: the pointer */
};

/* What is known of one touch surface. */
struct touch {
	bool surface;			/* the device reports fingers by slot */
	bool button_pad;		/* the whole pad is its one button */
	int units_x, units_y;		/* device units per millimetre */
	int limit_x, limit_y;		/* a larger step in one report is not a movement */

	/* Each slot as the last report left it; id -1 for no finger. */
	int id[TOUCH_FINGERS], x[TOUCH_FINGERS], y[TOUCH_FINGERS];

	/* One touch: from the first finger down to the last finger up. */
	bool touching;
	bool ignored;			/* it began while keys were being typed */
	bool pressed;			/* a button of the pad went down during it */
	unsigned int fingers;		/* on the pad now */
	unsigned int most;		/* the most there were at once */
	unsigned long began;		/* jiffies */
	unsigned int travel_x, travel_y;	/* how far all fingers went, in device units */

	/* While exactly two fingers are down. */
	enum touch_pair pair;
	int went_x[TOUCH_FINGERS], went_y[TOUCH_FINGERS];	/* how far each has gone, in device units */
	int held_x, held_y;		/* their movement while that is undecided */

	u8 pad_button;			/* what the pad's button was reported as, while it is down */
	/* What has moved and not yet made a whole count or wheel step. */
	int rest_x, rest_y, rest_wheel;
};

/* What a report of the device comes to for the mouse. */
struct touch_result {
	int dx, dy, wheel;		/* in the units and directions of Linux's REL_ events */
	u8 click;			/* buttons to press and release: a tap */
};

void touch_setup(struct touch *touch, struct input_dev *dev);
u8 touch_button(struct touch *touch, unsigned int code, bool down);
void touch_report(struct touch *touch, const struct input_dev *dev, bool typing, unsigned int speed,
		  bool taps, struct touch_result *result);

#endif
