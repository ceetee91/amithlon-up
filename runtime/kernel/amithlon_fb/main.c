// SPDX-License-Identifier: GPL-2.0-only
/* amithlon_fb: video memory and accelerated drawing for the emulator.
 *
 * The emulator draws its Picasso96 screens into "video memory" that it maps
 * from /dev/fb0, and with the patched drivers of 2001 it could hand fills,
 * copies and text (template blits) to the graphics card, and give the card
 * the mouse pointer. Upstream's port answers the framebuffer requests in
 * the supervisor and gives the emulator shared memory; the drawing
 * commands found no driver and the emulator did everything itself.
 *
 * This module provides:
 *
 *   - the video memory (vram_mb, default 64 MiB), mapped through
 *     /dev/amithlon_fb by the supervisor, the presenter and, redirected by
 *     the supervisor, the emulator. Writes are tracked per page the way
 *     fbdev's deferred I/O tracks them (drivers/video/fbdev/core/fb_defio.c):
 *     a page is mapped read-only, the first write to it is noted, and when
 *     the presenter collects the changes the page is made read-only again;
 *   - /dev/amithlon_fb0, which /coreinit makes /dev/fb0: the emulator's
 *     drawing commands, done here with the processor on the video memory,
 *     synchronously, as the 2001 drivers waited for their engine. Each is
 *     recorded for the presenter. A command that is not done exactly as
 *     the emulator means it is refused with EINVAL, and the emulator then
 *     draws that one itself (docs/W2_FB_DESIGN.md has the evidence).
 *
 * The standard framebuffer requests never come here: the supervisor
 * answers them and tells this module the mode (AMITHLON_FB_SET_MODE).
 */
#include <linux/compat.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pagemap.h>
#include <linux/poll.h>
#include <linux/rmap.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/wait.h>
#include "amithlon_fb_abi.h"

static unsigned int vram_mb = 64;
module_param(vram_mb, uint, 0444);
MODULE_PARM_DESC(vram_mb, "Size of the video memory in MiB (16-256, default 64)");

static bool accel = true;
module_param(accel, bool, 0644);
MODULE_PARM_DESC(accel, "Do the emulator's drawing commands (default 1); 0 refuses them all");

static bool cursor;
module_param(cursor, bool, 0644);
MODULE_PARM_DESC(cursor, "Take the emulator's mouse pointer (only with a presenter that shows it; default 0)");

#define TEMPLATE_MAX_WIDTH 4096U
#define COMMANDS 9	/* AMITHLON_FILL_RECT ... AMITHLON_DRAW_LINE, and one for the rest */

static struct {
	u8 *vram;
	unsigned long bytes, pages;

	/* One address space for every open file of either device, so that
	 * mapping_wrprotect_range() reaches every mapping of the video memory. */
	struct address_space *mapping;
	struct inode *mapping_inode;

	/* Taken by everything that records a change and by the collecting of
	 * them, so that no write is lost between the two (see collect()). */
	struct mutex track;
	unsigned long *dirty;
	struct amithlon_fb_rect rects[AMITHLON_FB_RECTS];
	u32 rect_count, lost, sequence;
	wait_queue_head_t wait;

	/* The emulator's commands, one at a time; also guards the mode and the
	 * template buffer. */
	struct mutex draw;
	struct amithlon_fb_mode mode;
	bool have_mode;
	u8 template_row[TEMPLATE_MAX_WIDTH / 8 + 8];

	spinlock_t cursor_lock;
	struct amithlon_fb_cursor pointer;
	bool pointer_shown;	/* AMITHLON_FB_SET_POINTER */
	u32 pointer_read;	/* the serial GET_CURSOR returned last */

	struct amithlon_fb_stats stats;
} fb;

/* --- changes ------------------------------------------------------------- */

static void mark_bytes(unsigned long first, unsigned long last)
{
	bitmap_set(fb.dirty, first >> PAGE_SHIFT, (last >> PAGE_SHIFT) - (first >> PAGE_SHIFT) + 1);
}

/* Called with fb.track held. */
static void record_rect(u16 op, u32 x, u32 y, u32 width, u32 height, u32 sx, u32 sy)
{
	if (fb.rect_count == AMITHLON_FB_RECTS) {
		fb.lost = 1;
		return;
	}
	fb.rects[fb.rect_count++] = (struct amithlon_fb_rect){
		.op = op, .x = x, .y = y, .width = width, .height = height, .sx = sx, .sy = sy,
	};
}

/* The bytes of a rectangle in video memory: rows of the current mode.
 * Returns false if any part lies outside. */
static bool rect_bytes(u32 x, u32 y, u32 width, u32 height, unsigned long *first,
		       unsigned long *last)
{
	u64 Bpp = fb.mode.bpp / 8, pitch = (u64)fb.mode.xres_virtual * Bpp;
	u64 start, end;

	if (!width || !height || x >= fb.mode.xres_virtual || width > fb.mode.xres_virtual - x)
		return false;
	start = (u64)y * pitch + (u64)x * Bpp;
	end = ((u64)y + height - 1) * pitch + ((u64)x + width) * Bpp - 1;
	if (end >= fb.bytes)
		return false;
	*first = (unsigned long)start;
	*last = (unsigned long)end;
	return true;
}

static void changed(u16 op, u32 x, u32 y, u32 width, u32 height, u32 sx, u32 sy)
{
	unsigned long first, last;

	if (!rect_bytes(x, y, width, height, &first, &last))
		return;
	mutex_lock(&fb.track);
	mark_bytes(first, last);
	record_rect(op, x, y, width, height, sx, sy);
	mutex_unlock(&fb.track);
	wake_up_interruptible(&fb.wait);
}

/* AMITHLON_FB_GET_CHANGES. The pages found written are made read-only to
 * every mapping before their bits are cleared, with fb.track held: a write
 * in between waits in page_mkwrite() for fb.track and then sets its bit
 * again, so it is reported next time and never lost. */
static long collect(struct amithlon_fb_changes __user *user)
{
	struct amithlon_fb_changes *changes;
	unsigned long *found, bits = fb.pages, page;
	u32 page_bits;
	long result = 0;

	if (get_user(page_bits, &user->page_bits))
		return -EFAULT;
	if (page_bits < bits)
		return -EINVAL;
	changes = kzalloc(sizeof(*changes), GFP_KERNEL);
	found = bitmap_zalloc(bits, GFP_KERNEL);
	if (!changes || !found) {
		result = -ENOMEM;
		goto out;
	}
	if (copy_from_user(changes, user, offsetof(struct amithlon_fb_changes, rect_count))) {
		result = -EFAULT;
		goto out;
	}

	mutex_lock(&fb.track);
	bitmap_copy(found, fb.dirty, bits);
	/* Each page locked while it is made read-only: a write fault holds the
	 * lock from vram_page_mkwrite() until its PTE is writable. Without it,
	 * a page whose bit was set but whose PTE was not yet writable would be
	 * found clean here, its bit cleared, and then made writable for good:
	 * no write to it would ever fault, nor be shown, again. */
	if (fb.mapping)
		for_each_set_bit(page, found, bits) {
			struct page *p = vmalloc_to_page(fb.vram + (page << PAGE_SHIFT));

			lock_page(p);
			mapping_wrprotect_range(fb.mapping, page, page_to_pfn(p), 1);
			unlock_page(p);
		}
	bitmap_andnot(fb.dirty, fb.dirty, found, bits);
	changes->rect_count = fb.rect_count;
	changes->lost = fb.lost;
	memcpy(changes->rects, fb.rects, fb.rect_count * sizeof(fb.rects[0]));
	if (fb.rect_count || fb.lost || !bitmap_empty(found, bits))
		++fb.sequence;
	changes->sequence = fb.sequence;
	fb.rect_count = 0;
	fb.lost = 0;
	mutex_unlock(&fb.track);

	if (copy_to_user(u64_to_user_ptr(changes->pages), found, BITS_TO_LONGS(bits) * sizeof(long)) ||
	    copy_to_user(&user->rect_count, &changes->rect_count,
			 sizeof(*changes) - offsetof(struct amithlon_fb_changes, rect_count)))
		result = -EFAULT;
out:
	bitmap_free(found);
	kfree(changes);
	return result;
}

/* --- the video memory's mappings ----------------------------------------- */

static vm_fault_t vram_fault(struct vm_fault *vmf)
{
	struct page *page;

	if (vmf->pgoff >= fb.pages)
		return VM_FAULT_SIGBUS;
	page = vmalloc_to_page(fb.vram + (vmf->pgoff << PAGE_SHIFT));
	get_page(page);
	vmf->page = page;
	return 0;
}

/* The first write to a page since the presenter last collected. */
static vm_fault_t vram_page_mkwrite(struct vm_fault *vmf)
{
	if (vmf->pgoff >= fb.pages)
		return VM_FAULT_SIGBUS;
	mutex_lock(&fb.track);
	set_bit(vmf->pgoff, fb.dirty);
	++fb.stats.write_faults;
	/* Locked until the PTE is writable, so that collect() cannot make it
	 * read-only in between and miss this write (as fb_defio does). */
	lock_page(vmf->page);
	mutex_unlock(&fb.track);
	wake_up_interruptible(&fb.wait);
	return VM_FAULT_LOCKED;
}

static const struct vm_operations_struct vram_vm_ops = {
	.fault = vram_fault,
	.page_mkwrite = vram_page_mkwrite,
};

static int vram_mmap(struct file *file, struct vm_area_struct *vma)
{
	unsigned long pages = vma_pages(vma);

	if (vma->vm_pgoff >= fb.pages || pages > fb.pages - vma->vm_pgoff)
		return -EINVAL;
	/* Shared only. A shared mapping of a file opened read-only has
	 * VM_MAYSHARE without VM_SHARED. */
	if (!(vma->vm_flags & VM_MAYSHARE))
		return -EINVAL;
	vma->vm_ops = &vram_vm_ops;
	vm_flags_set(vma, VM_DONTEXPAND | VM_DONTDUMP);
	return 0;
}

/* Every open file shares the address space of the first one. */
static int share_mapping_open(struct inode *inode, struct file *file)
{
	mutex_lock(&fb.track);
	if (!fb.mapping) {
		fb.mapping_inode = file_inode(file);
		ihold(fb.mapping_inode);
		fb.mapping = fb.mapping_inode->i_mapping;
	}
	file->f_mapping = fb.mapping;
	mutex_unlock(&fb.track);
	return 0;
}

/* --- drawing ------------------------------------------------------------- */

static inline u8 *pixel(u32 x, u32 y)
{
	return fb.vram + ((unsigned long)y * fb.mode.xres_virtual + x) * (fb.mode.bpp / 8);
}

static long fill(const struct amithlon_fill *f)
{
	unsigned long first, last;

	if (!rect_bytes(f->sx, f->sy, f->width, f->height, &first, &last))
		return -EINVAL;
	for (u32 row = 0; row < f->height; ++row) {
		u8 *line = pixel(f->sx, f->sy + row);

		switch (fb.mode.bpp) {
		case 8:
			memset(line, (int)(f->colour & 0xff), f->width);
			break;
		case 16:
			memset16((u16 *)line, (u16)f->colour, f->width);
			break;
		default:
			memset32((u32 *)line, f->colour, f->width);
		}
	}
	changed(AMITHLON_FB_OP_FILL, f->sx, f->sy, f->width, f->height, 0, 0);
	return 0;
}

/* Source and destination may overlap, as on the cards' blitters. */
static long copy(const struct amithlon_copy *c)
{
	unsigned long first, last;
	size_t row_bytes = (size_t)c->width * (fb.mode.bpp / 8);

	if (!rect_bytes(c->sx, c->sy, c->width, c->height, &first, &last) ||
	    !rect_bytes(c->dx, c->dy, c->width, c->height, &first, &last))
		return -EINVAL;
	if (c->dy > c->sy) {
		for (u32 row = c->height; row--;)
			memmove(pixel(c->dx, c->dy + row), pixel(c->sx, c->sy + row), row_bytes);
	} else {
		for (u32 row = 0; row < c->height; ++row)
			memmove(pixel(c->dx, c->dy + row), pixel(c->sx, c->sy + row), row_bytes);
	}
	changed(AMITHLON_FB_OP_COPY, c->dx, c->dy, c->width, c->height, c->sx, c->sy);
	return 0;
}

/* A colour of a template in a 16-bit mode, as a pixel of RGB565PC. The
 * emulator (picasso_BlitTemplate) sends each pen either as 0xffRRGGBB or as
 * the pixel value: a screen_test of 2026-12-27 got colour0 0xfff80000 (red)
 * and colour1 0x0000ffff (white) for white text on red. */
static u32 colour16(u32 c)
{
	if (c >> 24 != 0xff)
		return c & 0xffff;
	return ((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 0x001f);
}

/* A one-bit template drawn in two colours (Picasso96's JAM2). The emulator
 * also sends JAM1 (background left alone) in 16-bit modes, with colour0 0,
 * which cannot be told apart from JAM2 with a black background: both are
 * refused and drawn by the emulator. */
static long template(const struct amithlon_blittemplate *t)
{
	unsigned long first, last;
	const u8 __user *data = u64_to_user_ptr((u64)t->data);
	u32 fg, bg, row_bytes;

	if (t->rop3 != 0xcc || t->width > TEMPLATE_MAX_WIDTH || t->offset >= 32 ||
	    !rect_bytes(t->sx, t->sy, t->width, t->height, &first, &last))
		return -EINVAL;
	switch (fb.mode.bpp) {
	case 8:
		fg = t->colour1 & 0xff;
		bg = t->colour0 & 0xff;
		break;
	case 16:
		if (!t->colour0)
			return -EINVAL;
		/* The emulator's colours are those of RGB565PC, the one format
		 * of 16 bits it knows; in the others (screens of 15 bits, the
		 * big-endian ones) the template is left to it. */
		if (fb.mode.format != AMITHLON_FORMAT_USUAL && fb.mode.format != AMITHLON_FORMAT_R5G6B5PC)
			return -EINVAL;
		fg = colour16(t->colour1);
		bg = colour16(t->colour0);
		break;
	default:
		fg = t->colour1;
		bg = t->colour0;
	}
	row_bytes = (t->offset + t->width + 7) / 8;

	for (u32 row = 0; row < t->height; ++row) {
		u8 *line = pixel(t->sx, t->sy + row);

		if (copy_from_user(fb.template_row, data + (unsigned long)row * t->pitch, row_bytes))
			return -EFAULT;	/* the rows drawn so far are reported below */
		for (u32 x = 0; x < t->width; ++x) {
			u32 bit = t->offset + x;
			u32 colour = fb.template_row[bit >> 3] & (0x80 >> (bit & 7)) ? fg : bg;

			switch (fb.mode.bpp) {
			case 8:
				line[x] = (u8)colour;
				break;
			case 16:
				((u16 *)line)[x] = (u16)colour;
				break;
			default:
				((u32 *)line)[x] = colour;
			}
		}
	}
	changed(AMITHLON_FB_OP_TEMPLATE, t->sx, t->sy, t->width, t->height, 0, 0);
	return 0;
}

static bool pointer_taken(void)
{
	return cursor || READ_ONCE(fb.pointer_shown);
}

/* SET_CURSOR: 32 rows of two planes, MSB leftmost; colour 0 transparent. */
static long cursor_set(const struct amithlon_setcursor *s)
{
	u32 words[64], image_row[32];
	u8 red[4], green[4], blue[4];
	unsigned long flags;

	if (copy_from_user(words, u64_to_user_ptr((u64)s->data), sizeof(words)) ||
	    copy_from_user(red, u64_to_user_ptr((u64)s->red), 4) ||
	    copy_from_user(green, u64_to_user_ptr((u64)s->green), 4) ||
	    copy_from_user(blue, u64_to_user_ptr((u64)s->blue), 4))
		return -EFAULT;
	spin_lock_irqsave(&fb.cursor_lock, flags);
	for (u32 y = 0; y < 32; ++y) {
		for (u32 x = 0; x < 32; ++x) {
			u32 v = !!(words[2 * y] & (1U << (31 - x))) + 2 * !!(words[2 * y + 1] & (1U << (31 - x)));

			image_row[x] = v ? 0xff000000U | (u32)red[v] << 16 | (u32)green[v] << 8 | blue[v] : 0;
		}
		memcpy(&fb.pointer.image[y * 32], image_row, sizeof(image_row));
	}
	++fb.pointer.serial;
	spin_unlock_irqrestore(&fb.cursor_lock, flags);
	wake_up_interruptible(&fb.wait);
	return 0;
}

static long cursor_position(const struct amithlon_poscursor *p)
{
	unsigned long flags;

	spin_lock_irqsave(&fb.cursor_lock, flags);
	fb.pointer.x = (s32)p->x;
	fb.pointer.y = (s32)p->y;
	fb.pointer.visible = !!p->on;
	++fb.pointer.serial;
	spin_unlock_irqrestore(&fb.cursor_lock, flags);
	wake_up_interruptible(&fb.wait);
	return 0;
}

/* --- /dev/amithlon_fb0: the emulator's /dev/fb0 -------------------------- */

/* AMITHLON_FB_GET_MODE: the mode the supervisor set, for amithlon-ppc. */
static long get_mode(void __user *argument)
{
	struct amithlon_fb_mode mode;
	bool have;

	mutex_lock(&fb.draw);
	mode = fb.mode;
	have = fb.have_mode;
	mutex_unlock(&fb.draw);
	if (!have)
		return -ENODATA;
	return copy_to_user(argument, &mode, sizeof(mode)) ? -EFAULT : 0;
}

static long emulator_command(unsigned int command, void __user *argument)
{
	union {
		struct amithlon_fill fill;
		struct amithlon_copy copy;
		struct amithlon_blittemplate template;
		struct amithlon_setcursor setcursor;
		struct amithlon_poscursor poscursor;
	} a;
	unsigned int index = command >= AMITHLON_FILL_RECT && command <= AMITHLON_DRAW_LINE ?
			     command - AMITHLON_FILL_RECT : COMMANDS - 1;
	u32 pixels = 0;
	long result;

	mutex_lock(&fb.draw);
	if (!accel || !fb.have_mode) {
		result = -EINVAL;
		goto done;
	}
	switch (command) {
	case AMITHLON_FILL_RECT:
		result = copy_from_user(&a.fill, argument, sizeof(a.fill)) ? -EFAULT : fill(&a.fill);
		pixels = a.fill.width * a.fill.height;
		break;
	case AMITHLON_COPY_RECT:
		result = copy_from_user(&a.copy, argument, sizeof(a.copy)) ? -EFAULT : copy(&a.copy);
		pixels = a.copy.width * a.copy.height;
		break;
	case AMITHLON_BLIT_TEMP:
		result = copy_from_user(&a.template, argument, sizeof(a.template)) ? -EFAULT :
			 template(&a.template);
		pixels = a.template.width * a.template.height;
		break;
	case AMITHLON_SET_CURSOR:
		result = !pointer_taken() ? -EINVAL :
			 copy_from_user(&a.setcursor, argument, sizeof(a.setcursor)) ? -EFAULT :
			 cursor_set(&a.setcursor);
		break;
	case AMITHLON_POS_CURSOR:
		result = !pointer_taken() ? -EINVAL :
			 copy_from_user(&a.poscursor, argument, sizeof(a.poscursor)) ? -EFAULT :
			 cursor_position(&a.poscursor);
		break;
	default:
		/* COPY_RECT_COMPLETE, DRAW_LINE, MAXCLOCK, CROSS_4MB: the
		 * emulator of the CD never sends them; refusing is what every
		 * card without them did. */
		result = -EINVAL;
	}
done:
	if (result)
		++fb.stats.refused[index];
	else {
		++fb.stats.done[index];
		fb.stats.pixels[index] += pixels;
	}
	mutex_unlock(&fb.draw);
	return result;
}

static long emulator_ioctl(struct file *file, unsigned int command, unsigned long argument)
{
	if (command == AMITHLON_FB_GET_MODE)
		return get_mode((void __user *)argument);
	return emulator_command(command, (void __user *)argument);
}

#ifdef CONFIG_COMPAT
static long emulator_compat_ioctl(struct file *file, unsigned int command, unsigned long argument)
{
	if (command == AMITHLON_FB_GET_MODE)
		return get_mode(compat_ptr((compat_uptr_t)argument));
	return emulator_command(command, compat_ptr((compat_uptr_t)argument));
}
#endif

static const struct file_operations emulator_fops = {
	.owner = THIS_MODULE,
	.open = share_mapping_open,
	.mmap = vram_mmap,
	.unlocked_ioctl = emulator_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = emulator_compat_ioctl,
#endif
};

/* --- /dev/amithlon_fb: the supervisor's and the presenter's -------------- */

static long control_ioctl(struct file *file, unsigned int command, unsigned long argument)
{
	void __user *user = (void __user *)argument;

	switch (command) {
	case AMITHLON_FB_GET_MODE:
		return get_mode(user);
	case AMITHLON_FB_SET_MODE: {
		struct amithlon_fb_mode mode;

		if (copy_from_user(&mode, user, sizeof(mode)))
			return -EFAULT;
		if ((mode.bpp != 8 && mode.bpp != 16 && mode.bpp != 32) || !mode.xres_virtual ||
		    mode.xres_virtual > 16384)
			return -EINVAL;
		mutex_lock(&fb.draw);
		fb.mode = mode;
		fb.have_mode = true;
		mutex_unlock(&fb.draw);
		return 0;
	}
	case AMITHLON_FB_SET_POINTER: {
		u32 shown;

		if (get_user(shown, (u32 __user *)user))
			return -EFAULT;
		WRITE_ONCE(fb.pointer_shown, !!shown);
		return 0;
	}
	case AMITHLON_FB_GET_CHANGES:
		return collect(user);
	case AMITHLON_FB_GET_CURSOR: {
		struct amithlon_fb_cursor *copy_of = kmalloc(sizeof(*copy_of), GFP_KERNEL);
		unsigned long flags;
		long result = 0;

		if (!copy_of)
			return -ENOMEM;
		spin_lock_irqsave(&fb.cursor_lock, flags);
		*copy_of = fb.pointer;
		fb.pointer_read = fb.pointer.serial;
		spin_unlock_irqrestore(&fb.cursor_lock, flags);
		if (copy_to_user(user, copy_of, sizeof(*copy_of)))
			result = -EFAULT;
		kfree(copy_of);
		return result;
	}
	case AMITHLON_FB_GET_STATS: {
		struct amithlon_fb_stats stats;

		mutex_lock(&fb.draw);
		stats = fb.stats;
		mutex_unlock(&fb.draw);
		mutex_lock(&fb.track);
		stats.write_faults = fb.stats.write_faults;
		mutex_unlock(&fb.track);
		return copy_to_user(user, &stats, sizeof(stats)) ? -EFAULT : 0;
	}
	}
	return -ENOTTY;
}

/* POLLIN when anything was written or drawn since the last
 * AMITHLON_FB_GET_CHANGES; POLLPRI when the pointer changed since the last
 * AMITHLON_FB_GET_CURSOR. */
static __poll_t control_poll(struct file *file, poll_table *wait)
{
	__poll_t mask = 0;
	unsigned long flags;

	poll_wait(file, &fb.wait, wait);
	mutex_lock(&fb.track);
	if (fb.rect_count || fb.lost || !bitmap_empty(fb.dirty, fb.pages))
		mask |= EPOLLIN | EPOLLRDNORM;
	mutex_unlock(&fb.track);
	spin_lock_irqsave(&fb.cursor_lock, flags);
	if (fb.pointer.serial != fb.pointer_read)
		mask |= EPOLLPRI;
	spin_unlock_irqrestore(&fb.cursor_lock, flags);
	return mask;
}

static const struct file_operations control_fops = {
	.owner = THIS_MODULE,
	.open = share_mapping_open,
	.mmap = vram_mmap,
	.poll = control_poll,
	.unlocked_ioctl = control_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

/* ---- /dev/amithlon_3d: the doorbell of the 3D renderer -------------------- */

static struct {
	struct mutex lock;
	wait_queue_head_t wait;		/* clients wait for done, the server for submitted */
	struct file *server;
	/* The ring's server has gone. What it knew of the ring's commands
	 * (contexts, textures) went with it, so another server cannot go on
	 * with the ring: clients get -ENOTCONN until they set a new one. */
	bool orphaned;
	struct amithlon_3d_work work;
} doorbell;

static bool seq_reached(u32 a, u32 b)
{
	return (s32)(a - b) >= 0;
}

static long doorbell_ioctl(struct file *file, unsigned int command, unsigned long argument)
{
	void __user *user = (void __user *)argument;
	long result = 0;
	u32 value;

	switch (command) {
	case AMITHLON_3D_SET_RING: {
		struct amithlon_3d_ring ring;

		if (copy_from_user(&ring, user, sizeof(ring)))
			return -EFAULT;
		mutex_lock(&doorbell.lock);
		doorbell.work.address = ring.address;
		doorbell.work.size = ring.size;
		doorbell.work.submitted = doorbell.work.done = 0;
		++doorbell.work.generation;
		doorbell.orphaned = false;
		doorbell.work.pid = task_tgid_vnr(current);
		mutex_unlock(&doorbell.lock);
		wake_up_interruptible(&doorbell.wait);
		return 0;
	}
	case AMITHLON_3D_SUBMIT:
		if (get_user(value, (u32 __user *)user))
			return -EFAULT;
		mutex_lock(&doorbell.lock);
		result = doorbell.server && !doorbell.orphaned ? 0 : -ENOTCONN;
		if (!result)
			doorbell.work.submitted = value;
		mutex_unlock(&doorbell.lock);
		wake_up_interruptible(&doorbell.wait);
		return result;
	case AMITHLON_3D_WAIT: {
		long left;

		if (get_user(value, (u32 __user *)user))
			return -EFAULT;
		left = wait_event_interruptible_timeout(doorbell.wait,
			!READ_ONCE(doorbell.server) || READ_ONCE(doorbell.orphaned) ||
			seq_reached(READ_ONCE(doorbell.work.done), value), 2 * HZ);
		if (left < 0)
			return left;
		mutex_lock(&doorbell.lock);
		result = seq_reached(doorbell.work.done, value) ? 0 :
			 !doorbell.server || doorbell.orphaned ? -ENOTCONN : -EAGAIN;
		mutex_unlock(&doorbell.lock);
		return result;
	}
	case AMITHLON_3D_SERVE:
		mutex_lock(&doorbell.lock);
		if (doorbell.server && doorbell.server != file)
			result = -EBUSY;
		else
			doorbell.server = file;
		mutex_unlock(&doorbell.lock);
		return result;
	case AMITHLON_3D_GET_WORK: {
		struct amithlon_3d_work work;

		mutex_lock(&doorbell.lock);
		result = doorbell.server == file ? 0 : -EPERM;
		work = doorbell.work;
		if (doorbell.orphaned)	/* no ring yet, for this server */
			memset(&work, 0, sizeof(work));
		mutex_unlock(&doorbell.lock);
		if (result)
			return result;
		return copy_to_user(user, &work, sizeof(work)) ? -EFAULT : 0;
	}
	case AMITHLON_3D_COMPLETE:
		if (get_user(value, (u32 __user *)user))
			return -EFAULT;
		mutex_lock(&doorbell.lock);
		result = doorbell.server == file ? 0 : -EPERM;
		if (!result)
			doorbell.work.done = value;
		mutex_unlock(&doorbell.lock);
		wake_up_interruptible(&doorbell.wait);
		return result;
	}
	return -ENOTTY;
}

static __poll_t doorbell_poll(struct file *file, poll_table *wait)
{
	__poll_t mask = 0;

	poll_wait(file, &doorbell.wait, wait);
	mutex_lock(&doorbell.lock);
	if (doorbell.server == file && !doorbell.orphaned && doorbell.work.submitted != doorbell.work.done)
		mask = EPOLLIN | EPOLLRDNORM;
	mutex_unlock(&doorbell.lock);
	return mask;
}

static int doorbell_release(struct inode *inode, struct file *file)
{
	mutex_lock(&doorbell.lock);
	if (doorbell.server == file) {
		doorbell.server = NULL;
		doorbell.orphaned = doorbell.work.generation != 0;
	}
	mutex_unlock(&doorbell.lock);
	wake_up_interruptible(&doorbell.wait);
	return 0;
}

static const struct file_operations doorbell_fops = {
	.owner = THIS_MODULE,
	.poll = doorbell_poll,
	.release = doorbell_release,
	.unlocked_ioctl = doorbell_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static struct miscdevice doorbell_device = {
	.minor = MISC_DYNAMIC_MINOR, .name = "amithlon_3d", .fops = &doorbell_fops, .mode = 0666,
};

static struct miscdevice emulator_device = {
	.minor = MISC_DYNAMIC_MINOR, .name = "amithlon_fb0", .fops = &emulator_fops, .mode = 0666,
};
static struct miscdevice control_device = {
	.minor = MISC_DYNAMIC_MINOR, .name = "amithlon_fb", .fops = &control_fops, .mode = 0600,
};

static int __init amithlon_fb_init(void)
{
	int error;

	if (vram_mb < 16 || vram_mb > 256)
		return -EINVAL;
	fb.bytes = (unsigned long)vram_mb << 20;
	fb.pages = fb.bytes >> PAGE_SHIFT;
	mutex_init(&fb.track);
	mutex_init(&fb.draw);
	spin_lock_init(&fb.cursor_lock);
	init_waitqueue_head(&fb.wait);
	mutex_init(&doorbell.lock);
	init_waitqueue_head(&doorbell.wait);
	fb.vram = vmalloc_user(fb.bytes);
	fb.dirty = bitmap_zalloc(fb.pages, GFP_KERNEL);
	if (!fb.vram || !fb.dirty) {
		error = -ENOMEM;
		goto fail;
	}
	error = misc_register(&control_device);
	if (error)
		goto fail;
	error = misc_register(&emulator_device);
	if (error) {
		misc_deregister(&control_device);
		goto fail;
	}
	error = misc_register(&doorbell_device);
	if (error) {
		misc_deregister(&emulator_device);
		misc_deregister(&control_device);
		goto fail;
	}
	pr_info("amithlon_fb: %u MiB of video memory; drawing commands %s, pointer %s\n", vram_mb,
		accel ? "on" : "off", cursor ? "on" : "off");
	return 0;
fail:
	bitmap_free(fb.dirty);
	vfree(fb.vram);
	return error;
}

static void __exit amithlon_fb_exit(void)
{
	misc_deregister(&doorbell_device);
	misc_deregister(&emulator_device);
	misc_deregister(&control_device);
	if (fb.mapping_inode)
		iput(fb.mapping_inode);
	bitmap_free(fb.dirty);
	vfree(fb.vram);
}

module_init(amithlon_fb_init);
module_exit(amithlon_fb_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Amithlon video memory with tracked writes, the emulator's drawing commands, and the 3D doorbell");
