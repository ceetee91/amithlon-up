/* SPDX-License-Identifier: GPL-2.0-only */
/* amithlon_fb: the accelerated framebuffer device.
 *
 * Two sides:
 *
 *   - the emulator's: /dev/fb0, a node with this module's device number
 *     (made by /coreinit). The emulator sends it the drawing commands of
 *     Amithlon's patched framebuffer drivers (drivers/video/amithlon.h of
 *     the 2001 kernel). The standard framebuffer requests on it never get
 *     here: the supervisor answers them (supervisor/framebuffer.h).
 *   - the supervisor's and the presenter's: /dev/amithlon_fb, whose
 *     mappings are the video memory, and the requests below.
 *
 * The structures of the drawing commands are those of a 32-bit program:
 * the emulator is one. Every field is 32 bits; pointers are 32-bit user
 * addresses.
 */
#ifndef AMITHLON_FB_ABI_H
#define AMITHLON_FB_ABI_H

#include <linux/types.h>
#include <linux/ioctl.h>

/* --- the emulator's commands (plain numbers, as in 2001) ------------------ */

#define AMITHLON_FILL_RECT          91827364U
#define AMITHLON_COPY_RECT          91827365U
#define AMITHLON_BLIT_TEMP          91827366U
#define AMITHLON_SET_CURSOR         91827367U
#define AMITHLON_POS_CURSOR         91827368U
#define AMITHLON_COPY_RECT_COMPLETE 91827369U
#define AMITHLON_DRAW_LINE          91827370U
#define AMITHLON_MATROX_CROSS_4MB   0x76287492U
#define AMITHLON_MAXCLOCK           0x76287493U

/* Coordinates are pixels from the start of video memory, rows being the
 * current mode's xres_virtual pixels long (the 2001 drivers used the
 * engine's pitch and ignored vxres). Colours are in the PC's byte order. */
struct amithlon_fill {
	__u32 sx, sy, width, height;
	__u32 colour;		/* replicated to 32 bits by the emulator */
	__u32 vxres;
};

struct amithlon_copy {
	__u32 sx, sy, dx, dy, width, height, vxres;
};

struct amithlon_blittemplate {
	__u32 sx, sy, width, height;
	__u32 colour0, colour1;	/* 16 bits: colour1 as 0xffRRGGBB, colour0 raw */
	__u32 offset;		/* bit offset of the first pixel in each row */
	__u32 pitch;		/* bytes from one template row to the next */
	__u32 data;		/* user pointer, MSB = leftmost pixel */
	__u8 rop3;		/* the emulator sends 0xcc only */
	__u8 pad[3];
	__u32 vxres;
};

struct amithlon_setcursor {
	__u32 data;		/* user pointer to 64 words: 32 rows of plane 0, plane 1 */
	__u32 red, green, blue;	/* user pointers to 4 bytes each; colour 0 is transparent */
};

struct amithlon_poscursor {
	__u32 x, y, on;
};

struct amithlon_copy_complete {
	__u32 sx, sy, dx, dy, width, height;
	__u32 spitch, dpitch;	/* pixels */
	__u32 op;		/* 0x0c copy, 0x06 xor */
	__u32 oldpitch, Bpp;
};

struct amithlon_line {
	__u32 sx, sy, dx, dy;
	__u32 offset;		/* bytes */
	__u32 Bpp;
	__u32 colour;
	__u32 vxres;
};

/* --- the supervisor's and the presenter's requests ------------------------ */

#define AMITHLON_FB_IOCTL 'A'

/* The mode the emulator has, as the supervisor answered FBIOPUT_VSCREENINFO
 * and FBIOPAN_DISPLAY. The drawing commands are refused until there is one. */
struct amithlon_fb_mode {
	__u32 xres, yres, xres_virtual, bpp, xoffset, yoffset;
	__u32 format;	/* AMITHLON_FORMAT_* */
};

/* The pixel format of a mode of 16 or 32 bits, as Picasso96 numbers them
 * (RGBFB_*): AmigaOS has screens of 15 bits as well as of 16, and of 32 in
 * two byte orders, which the emulator does not tell apart. 0 is the
 * depth's usual format (R5G6B5PC, B8G8R8A8). */
#define AMITHLON_FORMAT_USUAL 0
#define AMITHLON_FORMAT_R5G6B5PC 4
#define AMITHLON_FORMAT_R5G5B5PC 5
#define AMITHLON_FORMAT_A8R8G8B8 6	/* 32 bits, big-endian ARGB: CyberVision's */
#define AMITHLON_FORMAT_B8G8R8A8 9	/* 32 bits, the PC's (the usual one) */
#define AMITHLON_FORMAT_R5G6B5 10	/* big-endian, as on the Amiga */
#define AMITHLON_FORMAT_R5G5B5 11
#define AMITHLON_FB_SET_MODE _IOW(AMITHLON_FB_IOCTL, 1, struct amithlon_fb_mode)

/* What has changed since the last call, for the presenter:
 *
 *   pages: one bit per page of video memory, written by the emulator
 *     through a mapping or by a drawing command. Collecting the bits makes
 *     the pages read-only to the emulator again, so the next write is seen.
 *   rects: the drawing commands done since, in order; a copy is reported
 *     with its source, so a presenter that keeps the picture on the GPU can
 *     repeat it there. "lost" is set if more were done than fit.
 */
#define AMITHLON_FB_RECTS 256
enum amithlon_fb_op { AMITHLON_FB_OP_FILL = 1, AMITHLON_FB_OP_COPY, AMITHLON_FB_OP_TEMPLATE,
		      AMITHLON_FB_OP_LINE };
struct amithlon_fb_rect {
	__u16 op, reserved;
	__u32 x, y, width, height;	/* destination */
	__u32 sx, sy;			/* source of a copy */
};
struct amithlon_fb_changes {
	__u64 pages;		/* user pointer to (video memory / 4096) bits */
	__u32 page_bits;	/* in: how many bits fit there */
	__u32 rect_count;	/* out */
	__u32 lost;		/* out */
	__u32 sequence;		/* out: counts calls that found anything */
	struct amithlon_fb_rect rects[AMITHLON_FB_RECTS];
};
#define AMITHLON_FB_GET_CHANGES _IOWR(AMITHLON_FB_IOCTL, 2, struct amithlon_fb_changes)

/* The pointer set by the emulator: 32x32 ARGB8888, colour 0 transparent. */
struct amithlon_fb_cursor {
	__u32 serial;		/* changes whenever image or position changes */
	__s32 x, y;
	__u32 visible;
	__u32 image[32 * 32];
};
#define AMITHLON_FB_GET_CURSOR _IOR(AMITHLON_FB_IOCTL, 3, struct amithlon_fb_cursor)

/* Counts, for the session log and for tests. */
struct amithlon_fb_stats {
	__u64 done[8];		/* per command, indexed by command - AMITHLON_FILL_RECT */
	__u64 refused[8];
	__u64 pixels[8];
	__u64 write_faults;
};
#define AMITHLON_FB_GET_STATS _IOR(AMITHLON_FB_IOCTL, 4, struct amithlon_fb_stats)

/* 1: a presenter shows the pointer (a KMS cursor), so the emulator's
 * SET_CURSOR and POS_CURSOR are taken; 0: they are refused (the default
 * unless the module was loaded with cursor=1). The emulator asks once, when
 * it starts, so a presenter says this before. Pointer changes that
 * GET_CURSOR has not yet returned make the control device report POLLPRI. */
#define AMITHLON_FB_SET_POINTER _IOW(AMITHLON_FB_IOCTL, 5, __u32)
/* The mode last set, on /dev/amithlon_fb0 too (amithlon-ppc's swapping
 * window); ENODATA before the first. */
#define AMITHLON_FB_GET_MODE _IOR(AMITHLON_FB_IOCTL, 6, struct amithlon_fb_mode)

/* /dev/amithlon_3d: the doorbell between the Warp3D code in the emulator
 * (the client, warp3d.elf, i386) and the 3D renderer (the server). The
 * commands are in a ring in Amiga memory, which the server reads through
 * /dev/amithlon_ram; this device only says where the ring is, how far it is
 * filled (submitted) and how far it is done. Sequence numbers wrap; "a is
 * at least b" means (__s32)(a - b) >= 0. */
struct amithlon_3d_ring {
	__u32 address;		/* Amiga address of the ring */
	__u32 size;		/* its size in bytes */
};
struct amithlon_3d_work {
	__u32 address, size;	/* the ring, as the client set it (0, 0: none) */
	__u32 submitted;	/* the client filled it up to this */
	__u32 done;		/* the server finished up to this */
	__u32 generation;	/* counts SET_RING calls: a new ring, read from its start */
	__u32 pid;		/* the process that set the ring: the ring and every address
				 * in it are in its memory (/proc/<pid>/mem) */
};
#define AMITHLON_3D_IOCTL 'W'
/* client */
#define AMITHLON_3D_SET_RING _IOW(AMITHLON_3D_IOCTL, 1, struct amithlon_3d_ring)
#define AMITHLON_3D_SUBMIT _IOW(AMITHLON_3D_IOCTL, 2, __u32)
/* Waits until done is at least the number: EAGAIN after 2 s (the server is
 * stuck; the client may wait again or give up), ENOTCONN if there is no
 * server or it went away. */
#define AMITHLON_3D_WAIT _IOW(AMITHLON_3D_IOCTL, 3, __u32)
/* server: one at a time (EBUSY); its descriptor polls readable while
 * submitted is not done, and its close releases waiting clients. */
#define AMITHLON_3D_SERVE _IO(AMITHLON_3D_IOCTL, 4)
#define AMITHLON_3D_GET_WORK _IOR(AMITHLON_3D_IOCTL, 5, struct amithlon_3d_work)
#define AMITHLON_3D_COMPLETE _IOW(AMITHLON_3D_IOCTL, 6, __u32)

#endif
