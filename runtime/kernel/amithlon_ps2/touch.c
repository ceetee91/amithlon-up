// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_ps2: a touchpad as the mouse the emulator knows.
 *
 * A PS/2 mouse says how far it was moved. A current touchpad says where
 * each finger is: the driver (hid-multitouch for the I2C and USB touchpads
 * of laptops since about 2015; also those of older Synaptics, ALPS and Elan
 * pads in their own modes, and bcm5974 for the trackpads of the MacBooks
 * of 2013 to 2015) gives every finger a "slot" with a position and
 * an identity, and the input core keeps the slots' present values. This
 * file makes mouse movement of that, once for every report of the device:
 *
 *   one finger        moves the pointer, by how far the finger went
 *   two fingers       turn the wheel, by how far they went up or down, if
 *                     both move. If one of them rests, which is a thumb on
 *                     the lower edge of the pad, the other moves the
 *                     pointer. Which of the two it is, is decided when
 *                     they have gone PAIR_DECIDE_MM together and holds
 *                     until a finger comes or goes
 *   a short touch     that did not move is a click: left with one finger,
 *                     right with two, middle with three ("tap")
 *   the pad's button  a pad whose whole surface is the button ("click
 *                     pad") is the left button, and the right one when it
 *                     is pressed with two fingers on it. While it is held
 *                     every finger moves the pointer, so that things can
 *                     be dragged, and the Amiga's menus used, with one
 *                     finger holding the pad down and another moving
 *
 * A touch that begins while keys are being typed is ignored to its end:
 * that is the palm of a hand, not a finger. So is a contact the touchpad
 * itself calls a palm.
 *
 * What is not done: dragging by tapping twice, edge scrolling, gestures
 * with three fingers or more, horizontal scrolling (the emulator's mouse
 * has one wheel), acceleration (AmigaOS has its own, in the Input
 * preferences).
 *
 * A touch screen reports fingers the same way and is treated the same
 * way: it works as a large touchpad, not as a screen that is pointed at.
 * The emulator's mouse cannot say where on the screen something is.
 *
 * The amounts. Positions come in the device's own units, with the number
 * of units to a millimetre (a device that does not give it is taken to be
 * 100 mm wide). COUNTS_PER_MM is what a mouse of 250 counts per inch
 * reports; the touch_speed parameter of the module scales it.
 */
#include <linux/input/mt.h>
#include <linux/jiffies.h>
#include <linux/math.h>
#include <linux/minmax.h>
#include <linux/string.h>
#include "touch.h"

#define COUNTS_PER_MM 10
#define WHEEL_STEP_MM 5		/* fingers moved this far turn the wheel by one step */
#define TAP_MS 200		/* a tap is over within this time */
#define TAP_TRAVEL 24		/* and its fingers went no further than this, in 1/16 mm */
#define PAIR_DECIDE_MM 1	/* two fingers have gone this far together: scroll or point? */
#define ASSUMED_WIDTH_MM 100

/* The units of the two axes. Where the device gives one and not the other,
 * the other is taken to be the same: a touchpad's units are square. Where it
 * gives neither (bcm5974, the MacBooks' trackpad driver, is one), the pad is
 * taken to be ASSUMED_WIDTH_MM wide and the units square, so that a finger
 * moving up moves the pointer as far as one moving across, whatever the
 * shape of the pad.
 */
static void units_per_mm(struct input_dev *dev, int *x, int *y)
{
	int given_x = input_abs_get_res(dev, ABS_MT_POSITION_X);
	int given_y = input_abs_get_res(dev, ABS_MT_POSITION_Y);
	int range = input_abs_get_max(dev, ABS_MT_POSITION_X) - input_abs_get_min(dev, ABS_MT_POSITION_X);

	if (given_x <= 0)
		given_x = given_y > 0 ? given_y : max(range / ASSUMED_WIDTH_MM, 1);
	*x = given_x;
	*y = given_y > 0 ? given_y : given_x;
}

/* Called once for every input device. */
void touch_setup(struct touch *touch, struct input_dev *dev)
{
	unsigned int i;

	memset(touch, 0, sizeof(*touch));
	for (i = 0; i < TOUCH_FINGERS; i++)
		touch->id[i] = -1;
	if (!dev->mt || !test_bit(EV_ABS, dev->evbit) || !test_bit(ABS_MT_POSITION_X, dev->absbit) ||
	    !test_bit(ABS_MT_POSITION_Y, dev->absbit))
		return;
	touch->surface = true;
	touch->button_pad = test_bit(INPUT_PROP_BUTTONPAD, dev->propbit);
	units_per_mm(dev, &touch->units_x, &touch->units_y);
	/* A finger does not cross a third of the pad between two reports;
	 * a contact that seems to is another finger under the same number. */
	touch->limit_x = max((input_abs_get_max(dev, ABS_MT_POSITION_X) -
			      input_abs_get_min(dev, ABS_MT_POSITION_X)) / 3, 1);
	touch->limit_y = max((input_abs_get_max(dev, ABS_MT_POSITION_Y) -
			      input_abs_get_min(dev, ABS_MT_POSITION_Y)) / 3, 1);
}

/* A button of the device went down or up. Returns the mouse button it is,
 * or 0 for "as any mouse's" (the caller's own table).
 *
 * A touchpad also reports as "buttons" that it is being touched and by how
 * many fingers (BTN_TOUCH, BTN_TOOL_FINGER and so on, which come after the
 * mouse buttons in Linux's numbering). Those are no buttons here: the
 * slots say the same, and a touch that pressed something is not a tap.
 */
u8 touch_button(struct touch *touch, unsigned int code, bool down)
{
	u8 button;

	if (!touch->surface || code < BTN_MOUSE || code > BTN_TASK)
		return 0;
	if (down)
		touch->pressed = true;
	if (code != BTN_LEFT || !touch->button_pad)
		return 0;
	if (down)
		touch->pad_button = touch->fingers >= 2 ? TOUCH_RIGHT : TOUCH_LEFT;
	button = touch->pad_button;
	if (!down)
		touch->pad_button = 0;
	return button;
}

/* Turns a distance in device units into whole steps, keeping the rest. */
static int steps(int *rest, int distance, int multiplier, int divisor)
{
	int whole;

	*rest += distance * multiplier;
	whole = *rest / divisor;
	*rest -= whole * divisor;
	return whole;
}

/* How far, in 1/16 mm, a movement of that many device units is. */
static unsigned int distance(const struct touch *touch, int x, int y)
{
	return (unsigned int)(abs(x) * 16 / touch->units_x + abs(y) * 16 / touch->units_y);
}

/* Two fingers have moved. Returns what they are doing, once that can be
 * told: scrolling if the one that went less far still went a third as far
 * as the other, pointing if it stayed where it was.
 */
static enum touch_pair pair_decide(struct touch *touch)
{
	unsigned int slot, most = 0, least = ~0U, total = 0;

	for (slot = 0; slot < TOUCH_FINGERS; slot++) {
		unsigned int went;

		if (touch->id[slot] < 0)
			continue;
		went = distance(touch, touch->went_x[slot], touch->went_y[slot]);
		most = max(most, went);
		least = min(least, went);
		total += went;
	}
	if (total < PAIR_DECIDE_MM * 16 * 2)
		return PAIR_UNDECIDED;
	return least * 3 >= most ? PAIR_SCROLL : PAIR_POINT;
}

/* A report of the device is complete: the slots now hold where the fingers
 * are. "typing": a key was pressed a moment ago. "speed" is a percentage.
 */
void touch_report(struct touch *touch, const struct input_dev *dev, bool typing, unsigned int speed,
		  bool taps, struct touch_result *result)
{
	const struct input_mt *mt = dev->mt;
	unsigned int slot, fingers = 0;
	int moved_x = 0, moved_y = 0;
	bool same = true;

	memset(result, 0, sizeof(*result));
	for (slot = 0; slot < TOUCH_FINGERS; slot++) {
		int id = -1, x = 0, y = 0;

		if (slot < (unsigned int)mt->num_slots && input_mt_is_active(&mt->slots[slot]) &&
		    (!test_bit(ABS_MT_TOOL_TYPE, dev->absbit) ||
		     input_mt_get_value(&mt->slots[slot], ABS_MT_TOOL_TYPE) != MT_TOOL_PALM)) {
			id = input_mt_get_value(&mt->slots[slot], ABS_MT_TRACKING_ID);
			x = input_mt_get_value(&mt->slots[slot], ABS_MT_POSITION_X);
			y = input_mt_get_value(&mt->slots[slot], ABS_MT_POSITION_Y);
			fingers++;
			/* The same finger as in the report before: it has moved. */
			if (id == touch->id[slot] && abs(x - touch->x[slot]) <= touch->limit_x &&
			    abs(y - touch->y[slot]) <= touch->limit_y) {
				moved_x += x - touch->x[slot];
				moved_y += y - touch->y[slot];
				touch->travel_x += (unsigned int)abs(x - touch->x[slot]);
				touch->travel_y += (unsigned int)abs(y - touch->y[slot]);
				touch->went_x[slot] += abs(x - touch->x[slot]);
				touch->went_y[slot] += abs(y - touch->y[slot]);
			}
		}
		if (id != touch->id[slot])
			same = false;
		touch->id[slot] = id;
		touch->x[slot] = x;
		touch->y[slot] = y;
	}
	touch->fingers = fingers;

	if (!fingers) {
		/* The last finger is up. Was that a tap? */
		if (touch->touching && taps && !touch->ignored && !touch->pressed &&
		    distance(touch, (int)touch->travel_x, (int)touch->travel_y) <= TAP_TRAVEL &&
		    time_before_eq(jiffies, touch->began + msecs_to_jiffies(TAP_MS)))
			result->click = touch->most == 1 ? TOUCH_LEFT : touch->most == 2 ? TOUCH_RIGHT :
					touch->most == 3 ? TOUCH_MIDDLE : 0;
		touch->touching = false;
		return;
	}
	if (!touch->touching) {
		touch->touching = true;
		touch->ignored = typing;
		touch->pressed = touch->pad_button != 0;
		touch->began = jiffies;
		touch->most = 0;
		touch->travel_x = touch->travel_y = 0;
		touch->rest_x = touch->rest_y = touch->rest_wheel = 0;
	}
	touch->most = max(touch->most, fingers);
	if (!same) {
		/* A finger has come or gone: two fingers start afresh. */
		touch->pair = PAIR_UNDECIDED;
		memset(touch->went_x, 0, sizeof(touch->went_x));
		memset(touch->went_y, 0, sizeof(touch->went_y));
		touch->held_x = touch->held_y = 0;
	}
	if (touch->ignored)
		return;
	if (fingers == 2 && !touch->pad_button) {
		if (touch->pair == PAIR_UNDECIDED) {
			/* Kept until it is known what it was. */
			touch->held_x += moved_x;
			touch->held_y += moved_y;
			touch->pair = pair_decide(touch);
			if (touch->pair == PAIR_UNDECIDED)
				return;
			moved_x = touch->held_x;
			moved_y = touch->held_y;
		}
		if (touch->pair == PAIR_SCROLL) {
			/* Both fingers were added up, so half of it is how far
			 * the pair went. Fingers moving down turn the wheel
			 * towards the user, which Linux counts as negative. */
			result->wheel = -steps(&touch->rest_wheel, moved_y, 1,
					       touch->units_y * WHEEL_STEP_MM * 2);
			return;
		}
	} else if (fingers != 1 && !touch->pad_button) {
		return;
	}
	result->dx = steps(&touch->rest_x, moved_x, COUNTS_PER_MM * (int)speed, touch->units_x * 100);
	result->dy = steps(&touch->rest_y, moved_y, COUNTS_PER_MM * (int)speed, touch->units_y * 100);
}
