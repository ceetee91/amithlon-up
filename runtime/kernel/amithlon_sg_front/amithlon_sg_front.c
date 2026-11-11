// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_sg_front: the generic SCSI devices the emulator uses for the
 * CD-ROM drives.
 *
 * The emulator talks to a drive through the Linux "sg" interface, with
 * the request header a 32-bit program uses. The kernel's own sg driver
 * expects a 32-bit caller to behave differently from what the emulator
 * does, so the emulator gets these devices instead, as /dev/sga and on.
 * Each accepts the write of a request header and the later read of the
 * result, copies command, data and sense between itself and the
 * emulator's memory, and has every command carried out by a helper
 * process, /cdbridge, which uses the real drive's own sg device.
 *
 * These devices are provided:
 *
 *   /dev/amithlon_sg_front0   for the emulator ("front"), one per CD-ROM
 *   /dev/amithlon_sg_front1   unit: as many as the module parameter "units"
 *   ...                       says (1 to ASG_UNITS). /cdinit makes them
 *                             /dev/sga, /dev/sgb and so on, which the
 *                             emulator opens in that order, and its
 *                             cdrom.device numbers the CD-ROM drives it
 *                             finds that way from 0. Each: one open at a
 *                             time; up to eight commands under way. A
 *                             second open by the same process ends the
 *                             first (see front_open).
 *   /dev/amithlon_sg_backend  for the bridge ("backend"), for all units.
 *                             One open at a time.
 *                             include/amithlon_sg_bridge.h describes what
 *                             the bridge fetches and sends.
 *
 * Opening a front device makes the bridge open that unit's real drive, if
 * it has one; closing it makes the bridge close the drive.
 *
 * Which commands are passed on is decided in judge(): all of them except a
 * short list of harmful ones (denied()), or with the module parameter
 * strict=1 only the few that mounting a data CD takes (allowed_strict()).
 * Every command that is not passed on is written to the kernel log with
 * the reason (report()).
 *
 * What a passed command can reach is the unit's one drive: /cdinit and the
 * bridge only ever choose a device that says it is a CD-ROM drive (SCSI
 * type 5), the bridge refuses to go on if the device it has opened says
 * anything else, and so does back_start() here. No command of the emulator
 * can arrive at a disk.
 *
 * All state is protected by "guard", and every change wakes "events", the
 * one wait queue both sides sleep on.
 */
#include <linux/capability.h>
#include <linux/compat.h>
#include <linux/cred.h>
#include <linux/bitops.h>
#include <linux/fs.h>
#include <linux/jhash.h>
#include <linux/log2.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/poll.h>
#include <linux/sched/mm.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <scsi/sg.h>
#include <scsi/scsi_ioctl.h>
#include <scsi/scsi.h>
#include "amithlon_sg_bridge.h"

/* Set by /cdinit when the kernel command line has
 * amithlon.cd_commands=strict.
 */
static bool strict;
module_param(strict, bool, 0444);
MODULE_PARM_DESC(strict, "pass on only the commands that mounting a data CD takes");

/* How many front devices, one per CD-ROM unit of the Amiga; set by /cdinit. */
static unsigned int units = 1;
module_param(units, uint, 0444);
MODULE_PARM_DESC(units, "number of CD-ROM units, 1 to 8: /dev/amithlon_sg_front0 and up");

/* The life of one command:
 *   REQUEST_QUEUED  written by the emulator, not yet fetched by the bridge
 *   DISPATCHED      fetched; the bridge has not said whether the drive took it
 *   ACTIVE          the drive is working on it
 *   READY           done; the result waits for the emulator's read
 *   REQUEST_FAILED  the drive refused it; the emulator's write returns the error
 */
enum request_state { EMPTY, REQUEST_QUEUED, DISPATCHED, ACTIVE, READY, REQUEST_FAILED };

/* The open of the real drive that goes with an open of the front device. */
enum setup_state { SETUP_QUEUED, SETUP_FETCHED, SETUP_READY, SETUP_FAILED };

struct request {
	enum request_state state;
	bool write_returned;	/* the emulator's write() has finished waiting */
	struct asg_work work;
	struct asg_reply reply;
	/* First the data on its way to the drive, until the bridge takes it
	 * (ASG_TAKE); then the data that came from the drive, until the
	 * emulator reads the result. NULL when there is none.
	 */
	u8 *data;
};

struct unit;

/* One open of a front device. */
struct session {
	u64 id;
	struct unit *unit;
	u64 generation;		/* of the backend it belongs to */
	struct mm_struct *mm;	/* the address space the user pointers refer to */
	u32 next_ticket;
	bool force_pack;	/* SG_SET_FORCE_PACK_ID: reads name the command they want */
	bool broken;
	struct request requests[ASG_SLOTS];
	enum setup_state setup;
	int open_result;
	u32 open_mode;
	struct asg_identity identity;
};

/* One CD-ROM unit: its front device and its current open. */
struct unit {
	struct miscdevice device;
	char name[24];
	u32 number;
	struct session *active;
	u64 closed_session;	/* a close the bridge has not been told about yet */
};

struct backend {
	u64 generation;
};

static DEFINE_MUTEX(guard);
static DECLARE_WAIT_QUEUE_HEAD(events);
static struct unit *unit_list;	/* "units" of them */
static bool backend_live;
static u64 generation;		/* counts opens of the backend device */
static u64 sequence;		/* counts opens of the front devices, all units */
static u32 next_unit;		/* where back_fetch() looks first for a command */

static_assert(sizeof(struct asg_work) == 128);
static_assert(sizeof(struct asg_reply) == ASG_REPLY_PREFIX);
static_assert(offsetof(struct asg_reply, version) == 20);
static_assert(sizeof(struct asg_take) == 24);
static_assert(sizeof(struct asg_identity) == 40);
static_assert(sizeof(struct asg_start) == 56);
static_assert(sizeof(struct sg_scsi_id) == 32);
static_assert(sizeof(struct scsi_idlun) == 8);
static_assert(sizeof(unsigned long) == 8);

/* The size of the request header the calling program uses: 64 bytes for a
 * 32-bit program, 88 for a 64-bit one. 0 for an x32 program, which is not
 * supported.
 */
static u32 caller_width(void)
{
	if (in_ia32_syscall())
		return 64;
	return in_compat_syscall() ? 0 : 88;
}

/* A pointer field of a request header, which is one word in the 32-bit
 * layout and two in the 64-bit one, at different positions.
 */
static void __user *header_pointer(const u32 *h, u32 width, unsigned int narrow, unsigned int wide)
{
	u64 value = width == 64 ? h[narrow] : (u64)h[wide] | ((u64)h[wide + 1] << 32);

	return (void __user *)(unsigned long)value;
}

/* --- which commands are passed on ------------------------------------------- */

/* The most data a command of the strict list transfers: 8 CD sectors. */
#define STRICT_DATA 16384

/* SEND KEY of the DVD command set; the kernel's headers know the number as
 * a command of other kinds of device.
 */
#define MMC_SEND_KEY 0xa3

/* The commands that are never passed on, with the reason, or NULL. The
 * drive is the user's own and the original Amithlon passed everything, so
 * the list has only what can leave a drive useless or changed for good, and
 * what is not a command for the drive at all. Everything else that the
 * SCSI and MMC standards define for a CD/DVD drive goes through, which
 * includes all that reads (data, audio, subchannels, the table of
 * contents), plays, ejects, locks the tray, sets modes, and writes: WRITE,
 * SEND CUE SHEET, CLOSE TRACK/SESSION, BLANK (A1h, which only for a disk
 * would be an ATA command in disguise), FORMAT UNIT (CD-RW and DVD+RW are
 * formatted with it), RESERVE and RELEASE (gone at the next power-off), and
 * a SEND DIAGNOSTIC that only asks for the self-test. Command numbers that
 * the standards leave free below C0h go through too: a drive answers those
 * itself.
 */
static const char *denied(const u8 *c)
{
	switch (c[0]) {
	case WRITE_BUFFER:
		return "WRITE BUFFER is how a drive's firmware is replaced";
	case ATA_16:
		return "ATA PASS-THROUGH carries any ATA command, firmware download and security lock among them";
	case SECURITY_PROTOCOL_OUT:
		return "SECURITY PROTOCOL OUT can lock a device";
	case PERSISTENT_RESERVE_OUT:
		return "PERSISTENT RESERVE OUT leaves a reservation that outlasts a power-off";
	case SEND_DIAGNOSTIC:
		if (c[3] || c[4])
			return "SEND DIAGNOSTIC with parameters: they are the manufacturer's own";
		break;
	case MMC_SEND_KEY:
		if ((c[10] & 0x3f) == 6)
			return "SEND KEY that sets the DVD region, which a drive allows five times in its life";
		break;
	}
	if (c[0] >= 0xc0)
		return "C0h to FFh are each manufacturer's own commands, on a drive of today for its firmware and calibration";
	return NULL;
}

/* With strict=1: the commands that are passed on to the drive are the ones
 * the emulator has been seen to send when it mounts and reads a data CD.
 * All of them only read from the drive.
 */
static bool allowed_strict(const struct asg_work *w)
{
	static const u8 odd_mode_sense[10] = { 0x1a, 8, 5, 0, 128, 0, 0x14, 0xb8, 0, 1 };
	static const u8 zero[10];
	const u32 *h = w->header;
	const u8 *c = w->command;
	u32 length = h[2] & 255;	/* of the command */
	u32 bytes = h[3];		/* of data to transfer */
	u32 flags = h[w->width == 64 ? 8 : 11];
	unsigned int i;

	/* The header itself: version 'S', no scatter list, no flags, and
	 * sizes that fit a request slot.
	 */
	if (h[0] != 'S' || (h[2] >> 16) || ((h[2] >> 8) & 255) > ASG_SENSE ||
	    flags || !length || length > 16 || bytes > STRICT_DATA)
		return false;

	if (c[0] == TEST_UNIT_READY)
		return length == 6 && !bytes && h[1] == (u32)SG_DXFER_NONE && !memcmp(c, zero, 6);

	/* Everything else reads data from the drive. */
	if (h[1] != (u32)SG_DXFER_FROM_DEV)
		return false;

	switch (c[0]) {
	case READ_TOC:
		/* The table of contents, or the session information, in the
		 * one size the emulator asks for.
		 */
		return length == 10 && bytes == 804 && (c[1] == 0 || c[1] == 2) &&
		       !memcmp(c + 2, zero, 5) && c[7] == 3 && c[8] == 0x24 &&
		       (c[9] == 0 || c[9] == 0x40);
	case READ_10:
		/* One to eight sectors of 2048 bytes, anywhere on the disc. */
		return length == 10 && !c[1] && !c[6] && !c[7] && c[8] >= 1 && c[8] <= 8 &&
		       !c[9] && bytes == (u32)c[8] * 2048;
	case INQUIRY:
		return length == 6 && !c[1] && !c[2] && !c[3] && c[4] == bytes && bytes <= 255 && !c[5];
	case READ_CAPACITY:
		return length == 10 && bytes == 8 && !memcmp(c + 1, zero, 9);
	case MODE_SENSE:
		/* The emulator sends this one request with a length of 10
		 * and four bytes after the command that mean nothing.
		 */
		if (length == 10 && bytes == 128 && !memcmp(c, odd_mode_sense, 10))
			return true;
		/* Otherwise: all pages, current values. */
		if ((length != 6 && length != 10) || c[1] || c[2] != 0x3f || c[3] ||
		    c[4] != bytes || bytes > 255 || c[5])
			return false;
		for (i = 6; i < length; i++)
			if (c[i])
				return false;
		return true;
	}
	return false;
}

static const char *direction_name(u32 direction)
{
	switch ((int)direction) {
	case SG_DXFER_NONE:
		return "no data";
	case SG_DXFER_TO_DEV:
		return "data to the drive";
	case SG_DXFER_FROM_DEV:
		return "data from the drive";
	case SG_DXFER_TO_FROM_DEV:
		return "data to and from the drive";
	}
	return "an unknown direction of data";
}

/* What has been written to the log so far: each kind of refused command
 * with the number of times it came, and each command number that was
 * passed on.
 */
struct refused {
	u32 key, count;
};

static DEFINE_SPINLOCK(log_guard);
static struct refused refused[64];
static DECLARE_BITMAP(passed, 256);

/* Writes a command that is not passed on to the kernel log, which on a
 * real machine ends up in amithlon/log.txt on the boot medium (the log
 * writer of /init copies every kernel message there, whatever loglevel= is):
 * the reason, the whole command, its direction and size, and what the
 * emulator gets for an answer. "outcome" is a negative errno value if its
 * write() fails, 1 if the command is answered as a drive that does not
 * know it would.
 *
 * Software that is refused a command tends to repeat it, a CD file system
 * for ever. So a command of one kind (the same number, direction, lengths
 * and reason) is written the first time, and then the 2nd, 4th, 8th time
 * and so on, with the count. If more than 64 kinds come, the rest are
 * written at the kernel's usual limited rate.
 */
static void report(const struct asg_work *w, const char *reason, int outcome)
{
	const u32 *h = w->header;
	u32 length = min(h[ASG_HEADER_LENGTHS] & 255, 16U);
	u32 fields[5] = { w->command[0], h[ASG_HEADER_DIRECTION], h[ASG_HEADER_LENGTHS] & 255,
			  h[ASG_HEADER_BYTES], (u32)outcome };
	u32 key = jhash2(fields, ARRAY_SIZE(fields), jhash(reason, strlen(reason), 0)) | 1;
	u32 count = 0;
	char answer[80];
	unsigned int i;

	spin_lock(&log_guard);
	for (i = 0; i < ARRAY_SIZE(refused); i++) {
		if (!refused[i].key)
			refused[i].key = key;
		if (refused[i].key == key) {
			count = ++refused[i].count;
			break;
		}
	}
	spin_unlock(&log_guard);
	if (count && !is_power_of_2(count))
		return;

	if (outcome > 0)
		strscpy(answer, "answered as a drive that does not know the command would (sense 5/20/00)");
	else
		snprintf(answer, sizeof(answer), "the emulator's request fails with error %d", -outcome);
	if (count)
		pr_warn("amithlon_sg_front: command %02x not passed to the drive: %s. Command bytes %*ph, %s, %u bytes; %s (%u so far)\n",
			w->command[0], reason, (int)length, w->command,
			direction_name(h[ASG_HEADER_DIRECTION]), h[ASG_HEADER_BYTES], answer, count);
	else
		pr_warn_ratelimited("amithlon_sg_front: command %02x not passed to the drive: %s. Command bytes %*ph, %s, %u bytes; %s\n",
				    w->command[0], reason, (int)length, w->command,
				    direction_name(h[ASG_HEADER_DIRECTION]), h[ASG_HEADER_BYTES], answer);
}

/* Decides about a request: 0 to pass it on, a negative errno value to make
 * the emulator's write() fail, 1 to answer it without the drive, with the
 * sense data of a command the drive does not have. Whatever is not passed
 * on is reported.
 */
static int judge(const struct asg_work *w)
{
	const u32 *h = w->header;
	u32 direction = h[ASG_HEADER_DIRECTION];
	u32 length = h[ASG_HEADER_LENGTHS] & 255;
	u32 flags = h[w->width == 64 ? 8 : 11];
	const char *reason = NULL;
	int outcome = 0;

	if (strict) {
		if (allowed_strict(w))
			return 0;
		/* As it has always been: the write fails. */
		report(w, "amithlon.cd_commands=strict is set and this is not on its list", -EOPNOTSUPP);
		return -EOPNOTSUPP;
	}

	/* What the request itself must be like: version 'S', no scatter
	 * list, no way of transfer this device does not have, a command of
	 * 6 to 16 bytes, a known direction, and no more data than a request
	 * slot holds. The errors are the sg driver's own for the same.
	 */
	if (h[0] != 'S') {
		reason = "the request is not of version 3 of the sg interface";
		outcome = -ENOSYS;
	} else if (h[ASG_HEADER_LENGTHS] >> 16) {
		reason = "the request has a scatter list, which this device does not take";
		outcome = -EOPNOTSUPP;
	} else if (flags & ~(u32)SG_FLAG_DIRECT_IO) {
		reason = "the request has flags that this device does not know";
		outcome = -EOPNOTSUPP;
	} else if (length < 6 || length > 16) {
		reason = "the command is not 6 to 16 bytes long";
		outcome = -EMSGSIZE;
	} else if ((int)direction != SG_DXFER_NONE && !ASG_TO_DRIVE(direction) &&
		   !ASG_FROM_DRIVE(direction)) {
		reason = "the direction of the data is not given";
		outcome = -EOPNOTSUPP;
	} else if ((int)direction != SG_DXFER_NONE && h[ASG_HEADER_BYTES] > ASG_DATA) {
		reason = "more data than one command can carry here (1048576 bytes)";
		outcome = -ENOMEM;
	} else {
		reason = denied(w->command);
		outcome = reason ? 1 : 0;
	}
	if (reason) {
		report(w, reason, outcome);
	} else if (!test_and_set_bit(w->command[0], passed)) {
		/* Once per command number: what the software on the Amiga uses. */
		pr_info("amithlon_sg_front: first command %02x for the drive: bytes %*ph, %s, %u bytes, time limit %u ms\n",
			w->command[0], (int)length, w->command, direction_name(direction),
			h[ASG_HEADER_BYTES], h[w->width == 64 ? 7 : 10]);
	}
	return outcome;
}

/* The answer to a command that is on the list of denied(): the status
 * CHECK CONDITION with the sense data "illegal request, invalid command
 * operation code", as the sg driver hands it back. A drive answers a
 * command it does not have in the same way, and software for CD drives
 * has always had to cope with that.
 */
static void answer_unknown(struct asg_reply *reply, const struct asg_work *w)
{
	static const u8 sense[18] = { 0x70, 0, ILLEGAL_REQUEST, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x20 };
	u32 word = w->width == 64 ? 11 : 16;
	u32 room = min((w->header[ASG_HEADER_LENGTHS] >> 8) & 255, (u32)sizeof(sense));

	memset(reply, 0, sizeof(*reply));
	reply->session = w->session;
	reply->ticket = w->ticket;
	reply->op = ASG_DONE;
	reply->result = (int)w->width;
	reply->version = ASG_REPLY_VERSION;
	memcpy(reply->header, w->header, w->width);
	/* status (CHECK CONDITION), the same as the sg driver's "masked
	 * status" (1), message status, bytes of sense data
	 */
	reply->header[word] = SAM_STAT_CHECK_CONDITION | (1 << 8) | (room << 24);
	/* host status, driver status ("there is sense data", 8) */
	reply->header[word + 1] = 8 << 16;
	reply->header[word + 2] = w->header[ASG_HEADER_BYTES];	/* bytes not transferred */
	reply->header[word + 3] = 0;				/* duration */
	reply->header[word + 4] = SG_INFO_CHECK;
	memcpy(reply->sense, sense, room);
}

/* User pointers in a request are only good in the process that opened the
 * device.
 */
static int check_mm(struct session *s)
{
	return current->mm == s->mm ? 0 : -EXDEV;
}

/* Called with guard held. */
static bool alive(struct session *s)
{
	return !s->broken && backend_live && s->generation == generation;
}

/* Called with guard held: the command of this slot is over. */
static void slot_free(struct request *r)
{
	kvfree(r->data);
	r->data = NULL;
	r->state = EMPTY;
}

/* Called with guard held: the number of results the emulator can read. */
static unsigned int waiting(struct session *s)
{
	unsigned int i, count = 0;

	for (i = 0; i < ASG_SLOTS; i++)
		if (s->requests[i].state == READY && s->requests[i].write_returned)
			count++;
	return count;
}

/* Called with guard held: the oldest finished command, or the one with
 * this pack_id if it is not -1.
 */
static struct request *find_ready(struct session *s, int pack)
{
	struct request *best = NULL;
	unsigned int i;

	for (i = 0; i < ASG_SLOTS; i++) {
		struct request *r = &s->requests[i];
		u32 pack_word = r->work.width == 64 ? 9 : 12;

		if (r->state != READY || !r->write_returned ||
		    (pack != -1 && (int)r->work.header[pack_word] != pack))
			continue;
		if (!best || r->work.ticket < best->work.ticket)
			best = r;
	}
	return best;
}

/* The three conditions the front side sleeps on. */
static bool write_done(struct session *s, struct request *r)
{
	bool done;

	mutex_lock(&guard);
	done = !alive(s) || r->state == ACTIVE || r->state == READY || r->state == REQUEST_FAILED;
	mutex_unlock(&guard);
	return done;
}

static bool read_done(struct session *s, int pack)
{
	bool done;

	mutex_lock(&guard);
	done = !alive(s) || find_ready(s, pack);
	mutex_unlock(&guard);
	return done;
}

static bool setup_done(struct session *s)
{
	bool done;

	mutex_lock(&guard);
	done = !alive(s) || s->setup == SETUP_READY || s->setup == SETUP_FAILED;
	mutex_unlock(&guard);
	return done;
}

/* Called with guard held: this open of a front device is over. If the
 * bridge is still there it has to hear about it, to close the drive.
 */
static void session_end_locked(struct session *s)
{
	struct unit *u = s->unit;

	if (u && u->active == s) {
		if (alive(s))
			u->closed_session = s->id;
		u->active = NULL;
	}
	s->broken = true;
}

/* Called with guard held: the open of a front device with this number,
 * if it is still the current one of its unit, or NULL. Session numbers are
 * counted over all units, so the number alone says which.
 */
static struct session *session_find(u64 id)
{
	unsigned int i;

	for (i = 0; i < units; i++)
		if (unit_list[i].active && unit_list[i].active->id == id)
			return unit_list[i].active;
	return NULL;
}

/* --- the front devices ---------------------------------------------------- */

static bool close_delivered(struct unit *u)
{
	bool done;

	mutex_lock(&guard);
	done = !u->closed_session;
	mutex_unlock(&guard);
	return done;
}

/* Succeeds once the bridge has opened the real drive, with the result of
 * that open.
 *
 * When the Amiga is reset, the emulator kills the threads that used the
 * drive and opens it again without closing the descriptor it had: the sg
 * driver of Linux 2.4 allowed any number of opens. Here an open by the
 * process that already has the device ends that earlier open, as if it
 * had been closed, and waits for the bridge to close the real drive
 * before it goes on. (With -EBUSY as the answer the Amiga had no CD-ROM
 * drive after a reset.)
 */
static int front_open(struct inode *inode, struct file *file)
{
	/* misc_open() has left the device here. */
	struct unit *u = container_of(file->private_data, struct unit, device);
	struct session *s;
	int result = 0;

	if (!capable(CAP_SYS_RAWIO) || !current->mm)
		return -EPERM;
	s = kvzalloc(sizeof(*s), GFP_KERNEL);
	if (!s)
		return -ENOMEM;
	mutex_lock(&guard);
	if (backend_live && u->active && u->active->mm == current->mm) {
		pr_info("amithlon_sg_front: unit %u opened again by the process that has it (an Amiga reset); the earlier open is ended\n",
			u->number);
		session_end_locked(u->active);
		mutex_unlock(&guard);
		wake_up_all(&events);
		if (wait_event_killable(events, close_delivered(u))) {
			kvfree(s);
			return -EINTR;
		}
		mutex_lock(&guard);
	}
	if (!backend_live) {
		result = -ENXIO;
	} else if (u->active) {
		result = -EBUSY;
	} else if (u->closed_session) {
		result = -EAGAIN;	/* the bridge is still closing the drive */
	} else if (sequence == U64_MAX) {
		result = -EOVERFLOW;
	} else {
		s->id = ++sequence;
		s->unit = u;
		s->generation = generation;
		s->mm = current->mm;
		mmgrab(s->mm);
		s->next_ticket = 1;
		s->open_mode = file->f_flags & O_ACCMODE;
		s->setup = SETUP_QUEUED;
		u->active = s;
		file->private_data = s;
	}
	mutex_unlock(&guard);
	if (result) {
		kvfree(s);
		return result;
	}

	wake_up_all(&events);
	result = wait_event_killable(events, setup_done(s));
	mutex_lock(&guard);
	if (!result)
		result = alive(s) ? s->open_result : -EPIPE;
	if (result) {
		session_end_locked(s);
		file->private_data = &u->device;
	}
	mutex_unlock(&guard);
	if (result) {
		wake_up_all(&events);
		mmdrop(s->mm);
		kvfree(s);
		return result;
	}
	return nonseekable_open(inode, file);
}

static int front_release(struct inode *inode, struct file *file)
{
	struct session *s = file->private_data;
	unsigned int i;

	mutex_lock(&guard);
	session_end_locked(s);
	for (i = 0; i < ASG_SLOTS; i++)
		slot_free(&s->requests[i]);
	mutex_unlock(&guard);
	wake_up_all(&events);
	mmdrop(s->mm);
	kvfree(s);
	return 0;
}

/* A request: the header, which points to the command and to the data.
 * Returns when the drive has accepted or refused the command, not when it
 * has finished.
 */
static ssize_t front_write(struct file *file, const char __user *buffer, size_t count, loff_t *position)
{
	struct session *s = file->private_data;
	struct asg_work work = { 0 };
	struct request *r = NULL;
	u32 width = caller_width();
	u8 *data = NULL;
	unsigned int i;
	int verdict;
	long result;

	result = check_mm(s);
	if (result)
		return result;
	if (!width || count != width)
		return -EINVAL;
	work.width = width;
	if (copy_from_user(work.header, buffer, width))
		return -EFAULT;
	/* A command of a length that judge() will refuse is fetched as far
	 * as it fits, for the log.
	 */
	if (copy_from_user(work.command, header_pointer(work.header, width, 5, 6),
			   min(work.header[ASG_HEADER_LENGTHS] & 255, 16U)))
		return -EFAULT;
	verdict = judge(&work);
	if (verdict < 0)
		return verdict;
	/* The data that goes to the drive is taken now: only here is the
	 * emulator's memory at hand.
	 */
	if (!verdict && ASG_TO_DRIVE(work.header[ASG_HEADER_DIRECTION]) && work.header[ASG_HEADER_BYTES]) {
		data = kvmalloc(work.header[ASG_HEADER_BYTES], GFP_KERNEL);
		if (!data)
			return -ENOMEM;
		if (copy_from_user(data, header_pointer(work.header, width, 4, 4),
				   work.header[ASG_HEADER_BYTES])) {
			kvfree(data);
			return -EFAULT;
		}
	}

	mutex_lock(&guard);
	if (!alive(s)) {
		result = -EPIPE;
		goto unlock;
	}
	if (s->next_ticket == U32_MAX) {
		result = -EOVERFLOW;
		goto unlock;
	}
	for (i = 0; i < ASG_SLOTS; i++) {
		if (s->requests[i].state == EMPTY) {
			r = &s->requests[i];
			break;
		}
	}
	if (!r) {
		result = -EAGAIN;
		goto unlock;
	}
	memset(r, 0, sizeof(*r));
	work.session = s->id;
	work.unit = s->unit->number;
	work.ticket = s->next_ticket++;
	work.op = ASG_COMMAND;
	r->work = work;
	if (verdict) {
		/* Answered here; the bridge never hears of it. */
		answer_unknown(&r->reply, &work);
		r->write_returned = true;
		r->state = READY;
		mutex_unlock(&guard);
		wake_up_all(&events);
		return width;
	}
	r->data = data;
	r->state = REQUEST_QUEUED;
	mutex_unlock(&guard);
	wake_up_all(&events);

	result = wait_event_killable(events, write_done(s, r));
	mutex_lock(&guard);
	r->write_returned = true;
	if (!result) {
		if (!alive(s)) {
			result = -EPIPE;
		} else if (r->state == REQUEST_FAILED) {
			result = r->reply.result;
			slot_free(r);
		} else {
			result = width;
		}
	}
	/* If a fatal signal ended the wait, a refused command still has to
	 * give its slot back: nobody will read a result for it.
	 */
	if (result && r->state == REQUEST_FAILED)
		slot_free(r);
	mutex_unlock(&guard);
	wake_up_all(&events);
	return result;
unlock:
	mutex_unlock(&guard);
	kvfree(data);
	return result;
}

/* The result of a finished command: data and sense are copied to where the
 * request's header pointed, and the header comes back with the status
 * filled in.
 */
static ssize_t front_read(struct file *file, char __user *buffer, size_t count, loff_t *position)
{
	struct session *s = file->private_data;
	struct asg_reply copy;
	struct request *r;
	u32 width = caller_width();
	u32 status_word, sense_bytes, data_bytes;
	u8 *data = NULL;
	int input[2], pack = -1;
	long result;

	result = check_mm(s);
	if (result)
		return result;
	if (!width || count != width)
		return -EINVAL;
	if (copy_from_user(input, buffer, sizeof(input)))
		return -EFAULT;
	if (input[0] != 'S' || input[1] >= 0)
		return -EINVAL;
	mutex_lock(&guard);
	result = s->force_pack;
	mutex_unlock(&guard);
	if (result && get_user(pack, (int __user *)(buffer + (width == 64 ? 36 : 48))))
		return -EFAULT;

	for (;;) {
		mutex_lock(&guard);
		if (!alive(s)) {
			result = -EPIPE;
			goto unlock;
		}
		r = find_ready(s, pack);
		if (r)
			break;
		mutex_unlock(&guard);
		if (file->f_flags & O_NONBLOCK) {
			result = -EAGAIN;
			goto done;
		}
		result = wait_event_interruptible(events, read_done(s, pack));
		if (result)
			goto done;
	}
	if (r->work.width != width) {
		result = -EPROTO;
		goto unlock;
	}
	copy = r->reply;
	/* The data goes with the result; the slot is free for the next
	 * command.
	 */
	data = r->data;
	r->data = NULL;
	r->state = EMPTY;
	mutex_unlock(&guard);
	wake_up_all(&events);

	result = copy.result;
	if (result < 0)
		goto done;
	/* The number of sense bytes is in the top byte of the status word.
	 * Data is there if the command reads from the drive and the drive
	 * was asked: a command answered by answer_unknown() has none.
	 */
	status_word = width == 64 ? 11 : 16;
	sense_bytes = copy.header[status_word] >> 24;
	data_bytes = data && ASG_FROM_DRIVE(copy.header[ASG_HEADER_DIRECTION]) ?
		     copy.header[ASG_HEADER_BYTES] : 0;
	if ((data_bytes &&
	     copy_to_user(header_pointer(copy.header, width, 4, 4), data, data_bytes)) ||
	    (sense_bytes &&
	     copy_to_user(header_pointer(copy.header, width, 6, 8), copy.sense, sense_bytes)) ||
	    copy_to_user(buffer, copy.header, width))
		result = -EFAULT;
	goto done;
unlock:
	mutex_unlock(&guard);
done:
	kvfree(data);
	return result;
}

static __poll_t front_poll(struct file *file, poll_table *table)
{
	struct session *s = file->private_data;
	__poll_t mask = 0;
	unsigned int i;

	poll_wait(file, &events, table);
	mutex_lock(&guard);
	if (!alive(s)) {
		mask = EPOLLERR | EPOLLHUP;
	} else {
		if (waiting(s))
			mask |= EPOLLIN | EPOLLRDNORM;
		for (i = 0; i < ASG_SLOTS; i++) {
			if (s->requests[i].state == EMPTY) {
				mask |= EPOLLOUT | EPOLLWRNORM;
				break;
			}
		}
	}
	mutex_unlock(&guard);
	return mask;
}

/* The few sg ioctls the emulator uses. */
static long front_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct session *s = file->private_data;
	void __user *ptr = (void __user *)arg;
	int value;

	if (cmd == SG_GET_SCSI_ID || cmd == SCSI_IOCTL_GET_IDLUN) {
		/* Answered with what the real drive told the bridge. */
		struct asg_identity copy;
		int result = 0;

		mutex_lock(&guard);
		if (!alive(s) || s->setup != SETUP_READY)
			result = -EPIPE;
		else
			copy = s->identity;
		mutex_unlock(&guard);
		if (result)
			return result;
		if (cmd == SG_GET_SCSI_ID)
			return copy_to_user(ptr, &copy, sizeof(struct sg_scsi_id)) ? -EFAULT : 0;
		return copy_to_user(ptr, &copy.dev_id, sizeof(struct scsi_idlun)) ? -EFAULT : 0;
	}
	if (cmd == SG_GET_NUM_WAITING) {
		mutex_lock(&guard);
		value = (int)waiting(s);
		mutex_unlock(&guard);
		return put_user(value, (int __user *)ptr);
	}
	if (cmd == SG_SET_FORCE_PACK_ID || cmd == SG_SET_COMMAND_Q) {
		if (get_user(value, (int __user *)ptr))
			return -EFAULT;
		if (cmd == SG_SET_COMMAND_Q)
			return value == 1 ? 0 : -EOPNOTSUPP;	/* queuing is always on */
		if (value != 0 && value != 1)
			return -EINVAL;
		mutex_lock(&guard);
		s->force_pack = value != 0;
		mutex_unlock(&guard);
		return 0;
	}
	/* The emulator has not been seen to ask for anything else. */
	pr_info_ratelimited("amithlon_sg_front: request %#x (ioctl) is not provided\n", cmd);
	return -ENOTTY;
}

/* --- the backend device --------------------------------------------------- */

/* Called with guard held. Only the process that opened the backend may use
 * it, and only while its open is the current one.
 */
static bool backend_allowed(struct file *file)
{
	struct backend *b = file->private_data;

	return file->f_cred == current_real_cred() && backend_live && b->generation == generation;
}

static int back_open(struct inode *inode, struct file *file)
{
	struct backend *b;
	int result = 0;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	b = kzalloc(sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;
	mutex_lock(&guard);
	if (backend_live) {
		result = -EBUSY;
	} else if (generation == U64_MAX) {
		result = -EOVERFLOW;
	} else {
		b->generation = ++generation;
		file->private_data = b;
		backend_live = true;
	}
	mutex_unlock(&guard);
	if (result) {
		kfree(b);
		return result;
	}
	return nonseekable_open(inode, file);
}

/* Without the bridge nothing can be carried out: an open front device
 * fails from here on.
 */
static int back_release(struct inode *inode, struct file *file)
{
	struct backend *b = file->private_data;

	mutex_lock(&guard);
	if (b->generation == generation) {
		unsigned int i;

		backend_live = false;
		for (i = 0; i < units; i++) {
			unit_list[i].closed_session = 0;
			if (unit_list[i].active)
				unit_list[i].active->broken = true;
		}
	}
	mutex_unlock(&guard);
	wake_up_all(&events);
	kfree(b);
	return 0;
}

/* Called with guard held: the oldest command of this open that waits for
 * the bridge, or NULL.
 */
static struct request *oldest_queued(struct session *s)
{
	struct request *r = NULL;
	unsigned int i;

	if (!s || !alive(s))
		return NULL;
	for (i = 0; i < ASG_SLOTS; i++) {
		struct request *candidate = &s->requests[i];

		if (candidate->state == REQUEST_QUEUED && (!r || candidate->work.ticket < r->work.ticket))
			r = candidate;
	}
	return r;
}

/* Readable when ASG_FETCH would return something. */
static __poll_t back_poll(struct file *file, poll_table *table)
{
	__poll_t mask = 0;
	unsigned int i;

	poll_wait(file, &events, table);
	mutex_lock(&guard);
	if (!backend_allowed(file)) {
		mask = EPOLLERR | EPOLLHUP;
	} else {
		for (i = 0; i < units && !mask; i++) {
			struct session *s = unit_list[i].active;

			if (unit_list[i].closed_session || (s && alive(s) && s->setup == SETUP_QUEUED) ||
			    oldest_queued(s))
				mask = EPOLLIN;
		}
	}
	mutex_unlock(&guard);
	return mask;
}

/* ASG_FETCH: the next thing for the bridge to do, in this order: a close
 * (of any unit), an open, the oldest queued command of a unit, the units
 * taken in turn. -EAGAIN if there is nothing.
 */
static long back_fetch(struct file *file, void __user *ptr)
{
	struct asg_work work = { 0 };
	struct request *r = NULL;
	struct session *s;
	unsigned int i;
	int result = 0;

	mutex_lock(&guard);
	if (!backend_allowed(file)) {
		result = -EPERM;
		goto unlock;
	}
	for (i = 0; i < units && !work.op; i++) {
		if (unit_list[i].closed_session) {
			work.session = unit_list[i].closed_session;
			work.unit = i;
			work.op = ASG_CLOSE;
		}
	}
	for (i = 0; i < units && !work.op; i++) {
		s = unit_list[i].active;
		if (s && alive(s) && s->setup == SETUP_QUEUED) {
			work.session = s->id;
			work.unit = i;
			work.op = ASG_OPEN;
			work.width = 0;
			work.header[0] = s->open_mode;
			s->setup = SETUP_FETCHED;
		}
	}
	for (i = 0; i < units && !work.op; i++) {
		u32 number = (next_unit + i) % units;

		r = oldest_queued(unit_list[number].active);
		if (r) {
			work = r->work;
			r->state = DISPATCHED;
			next_unit = (number + 1) % units;
		}
	}
	if (!work.op)
		result = -EAGAIN;
unlock:
	mutex_unlock(&guard);
	if (result)
		return result;

	if (copy_to_user(ptr, &work, sizeof(work))) {
		/* The bridge did not get it: put it back. */
		mutex_lock(&guard);
		s = work.op == ASG_CLOSE ? NULL : session_find(work.session);
		if (s && work.op == ASG_OPEN && s->setup == SETUP_FETCHED)
			s->setup = SETUP_QUEUED;
		if (s) {
			for (i = 0; i < ASG_SLOTS; i++) {
				if (s->requests[i].work.ticket == work.ticket &&
				    s->requests[i].state == DISPATCHED)
					s->requests[i].state = REQUEST_QUEUED;
			}
		}
		mutex_unlock(&guard);
		return -EFAULT;
	}
	if (work.op == ASG_CLOSE) {
		mutex_lock(&guard);
		if (unit_list[work.unit].closed_session == work.session)
			unit_list[work.unit].closed_session = 0;
		mutex_unlock(&guard);
		/* An open may be waiting for exactly this. */
		wake_up_all(&events);
	}
	return 0;
}

/* A write to the backend: one struct asg_reply, and after the ASG_DONE of
 * a command that has read from the drive, the data. -ESTALE if the command
 * or its session is gone.
 */
static ssize_t back_write(struct file *file, const char __user *buffer, size_t count, loff_t *position)
{
	struct asg_reply copy, *reply = &copy;
	struct request *r = NULL;
	struct session *active;
	u32 width, status_word, bytes;
	u8 *data = NULL;
	unsigned int i;
	long result = 0;

	if (count < ASG_REPLY_PREFIX || count > ASG_REPLY_PREFIX + ASG_DATA)
		return -EMSGSIZE;
	if (copy_from_user(reply, buffer, ASG_REPLY_PREFIX))
		return -EFAULT;
	if (reply->version != ASG_REPLY_VERSION)
		return -EPROTO;
	bytes = (u32)(count - ASG_REPLY_PREFIX);
	if (reply->op == ASG_ACK || (reply->op == ASG_DONE && reply->result < 0)) {
		if (bytes)
			return -EINVAL;
	} else if (reply->op == ASG_DONE) {
		/* That this header is the request's own is checked below. */
		if (bytes != (ASG_FROM_DRIVE(reply->header[ASG_HEADER_DIRECTION]) ?
			      reply->header[ASG_HEADER_BYTES] : 0))
			return -EINVAL;
	} else {
		return -EINVAL;
	}
	if (bytes) {
		data = kvmalloc(bytes, GFP_KERNEL);
		if (!data)
			return -ENOMEM;
		if (copy_from_user(data, buffer + ASG_REPLY_PREFIX, bytes)) {
			kvfree(data);
			return -EFAULT;
		}
	}

	mutex_lock(&guard);
	if (!backend_allowed(file)) {
		result = -EPERM;
		goto unlock;
	}
	active = session_find(reply->session);
	if (!active || !alive(active)) {
		result = -ESTALE;
		goto unlock;
	}
	for (i = 0; i < ASG_SLOTS; i++) {
		if (active->requests[i].state != EMPTY &&
		    active->requests[i].work.ticket == reply->ticket)
			r = &active->requests[i];
	}
	if (!r) {
		result = -ESTALE;
		goto unlock;
	}
	width = r->work.width;
	status_word = width == 64 ? 11 : 16;
	if (reply->op == ASG_ACK && r->state == DISPATCHED) {
		if (reply->result == (int)width) {
			r->state = ACTIVE;
		} else if (reply->result < 0) {
			r->reply = *reply;
			/* If the emulator's write has already given up
			 * waiting, nobody will collect the error.
			 */
			if (r->write_returned)
				slot_free(r);
			else
				r->state = REQUEST_FAILED;
		} else {
			result = -EPROTO;
		}
	} else if (reply->op == ASG_DONE && r->state == ACTIVE) {
		/* A successful result must be the request's own header with
		 * only the result fields changed, and must not claim more
		 * sense data than the request had room for.
		 */
		if (reply->result == (int)width &&
		    (memcmp(reply->header, r->work.header, status_word * sizeof(u32)) ||
		     (width == 88 && reply->header[21] != r->work.header[21]) ||
		     (reply->header[status_word] >> 24) > ((reply->header[2] >> 8) & 255) ||
		     (reply->header[status_word] >> 24) > ASG_SENSE)) {
			result = -EPROTO;
			goto unlock;
		}
		if (reply->result >= 0 && reply->result != (int)width) {
			result = -EPROTO;
			goto unlock;
		}
		r->reply = *reply;
		/* Whatever the command sent to the drive and the bridge did
		 * not take is of no use any more.
		 */
		kvfree(r->data);
		r->data = data;
		data = NULL;
		r->state = READY;
	} else {
		result = -EINVAL;
	}
unlock:
	mutex_unlock(&guard);
	wake_up_all(&events);
	kvfree(data);
	return result ? result : (ssize_t)count;
}

/* ASG_TAKE: the data that the command just fetched sends to the drive. */
static long back_take(struct file *file, void __user *ptr)
{
	struct asg_take take;
	struct session *active;
	u8 *data = NULL;
	unsigned int i;
	long result = -ESTALE;

	if (copy_from_user(&take, ptr, sizeof(take)))
		return -EFAULT;
	mutex_lock(&guard);
	active = session_find(take.session);
	if (!backend_allowed(file)) {
		result = -EPERM;
	} else if (active && alive(active)) {
		for (i = 0; i < ASG_SLOTS; i++) {
			struct request *r = &active->requests[i];

			if (r->state != DISPATCHED || r->work.ticket != take.ticket)
				continue;
			if (!r->data || take.bytes != r->work.header[ASG_HEADER_BYTES]) {
				result = -EINVAL;
			} else {
				data = r->data;
				r->data = NULL;
				result = 0;
			}
		}
	}
	mutex_unlock(&guard);
	if (!result && copy_to_user(u64_to_user_ptr(take.buffer), data, take.bytes))
		result = -EFAULT;
	kvfree(data);
	return result;
}

/* ASG_START: the result of opening the real drive. */
static long back_start(struct file *file, void __user *ptr)
{
	struct asg_start start;
	struct session *active;
	long result = 0;

	if (copy_from_user(&start, ptr, sizeof(start)))
		return -EFAULT;
	if (start.reserved || start.result > 0)
		return -EINVAL;
	mutex_lock(&guard);
	active = session_find(start.session);
	if (!backend_allowed(file)) {
		result = -EPERM;
	} else if (!active || !alive(active)) {
		result = -ESTALE;
	} else if (active->setup != SETUP_FETCHED) {
		result = -EALREADY;
	} else {
		/* The one thing that keeps every command of the emulator
		 * away from the machine's disks: the bridge's device must be
		 * a CD-ROM drive. /cdinit chose it for that and the bridge
		 * has looked too.
		 */
		if (!start.result && start.identity.type != TYPE_ROM) {
			pr_err("amithlon_sg_front: the bridge's device is of SCSI type %d, not a CD-ROM drive (5); it is not used\n",
			       start.identity.type);
			start.result = -ENODEV;
		}
		active->open_result = start.result;
		if (!start.result)
			active->identity = start.identity;
		active->setup = start.result ? SETUP_FAILED : SETUP_READY;
	}
	mutex_unlock(&guard);
	wake_up_all(&events);
	return result;
}

static long back_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *ptr = (void __user *)arg;

	if (cmd == ASG_FETCH)
		return back_fetch(file, ptr);
	if (cmd == ASG_START)
		return back_start(file, ptr);
	if (cmd == ASG_TAKE)
		return back_take(file, ptr);
	return -ENOTTY;
}

static const struct file_operations front_ops = {
	.owner = THIS_MODULE,
	.open = front_open,
	.release = front_release,
	.write = front_write,
	.read = front_read,
	.poll = front_poll,
	.unlocked_ioctl = front_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static const struct file_operations back_ops = {
	.owner = THIS_MODULE,
	.open = back_open,
	.release = back_release,
	.write = back_write,
	.poll = back_poll,
	.unlocked_ioctl = back_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static struct miscdevice back_device = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "amithlon_sg_backend",
	.fops = &back_ops,
	.mode = 0600,
};

static void fronts_remove(unsigned int count)
{
	while (count)
		misc_deregister(&unit_list[--count].device);
	kfree(unit_list);
	unit_list = NULL;
}

static int __init asg_init(void)
{
	unsigned int i;
	int result;

	if (units < 1 || units > ASG_UNITS) {
		pr_err("amithlon_sg_front: units=%u: there can be 1 to %d\n", units, ASG_UNITS);
		return -EINVAL;
	}
	unit_list = kcalloc(units, sizeof(*unit_list), GFP_KERNEL);
	if (!unit_list)
		return -ENOMEM;
	result = misc_register(&back_device);
	if (result) {
		fronts_remove(0);
		return result;
	}
	for (i = 0; i < units; i++) {
		struct unit *u = &unit_list[i];

		u->number = i;
		snprintf(u->name, sizeof(u->name), "amithlon_sg_front%u", i);
		u->device.minor = MISC_DYNAMIC_MINOR;
		u->device.name = u->name;
		u->device.fops = &front_ops;
		u->device.mode = 0600;
		result = misc_register(&u->device);
		if (result) {
			fronts_remove(i);
			misc_deregister(&back_device);
			return result;
		}
	}
	if (strict)
		pr_info("amithlon_sg_front: %u unit%s; strict: only the commands that mounting a data CD takes are passed to the drive\n",
			units, units == 1 ? "" : "s");
	else
		pr_info("amithlon_sg_front: %u unit%s; every command is passed to the drive, up to %d bytes of data each way, except the few that could harm it\n",
			units, units == 1 ? "" : "s", ASG_DATA);
	return 0;
}

static void __exit asg_exit(void)
{
	fronts_remove(units);
	misc_deregister(&back_device);
}

module_init(asg_init);
module_exit(asg_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Amithlon CD-ROM bridge: an sg device for the emulator, served by a helper process");
