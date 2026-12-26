// SPDX-License-Identifier: GPL-2.0-only
/* A test of amithlon_fb, run as /init of a small initramfs in QEMU
 * (tests/fbtest.sh). It is a 32-bit program, as the emulator is, so the
 * drawing commands go through the module's compat path as the emulator's
 * do. It loads the module, makes its nodes, checks:
 *
 *   - fills, overlapping copies and template blits, in 8, 16 and 32 bits,
 *     against what the pixels must be;
 *   - that what must be refused is (JAM1 in 16 bits, other rops, rectangles
 *     outside, the pointer while it is off, commands before a mode);
 *   - write tracking: a write through a mapping is reported once, and a
 *     second write after collecting is reported again;
 *
 * prints one line per check and "fbtest: N failed", and powers off.
 *
 * Built with i686-linux-gnu-gcc -static (glibc): only this test uses a C
 * library.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include "amithlon_fb_abi.h"

static int failed, checks;
static int control = -1, emulator = -1;
static uint8_t *vram;

#define CHECK(what, condition) check(what, (condition), __LINE__)
static void check(const char *what, int ok, int line)
{
	++checks;
	if (!ok)
		++failed;
	printf("fbtest: %-4s %s (line %d)\n", ok ? "ok" : "FAIL", what, line);
}

static int node(const char *name, const char *path)
{
	char file[64], text[16];
	unsigned int major, minor;
	int fd;
	ssize_t got;

	snprintf(file, sizeof(file), "/sys/class/misc/%s/dev", name);
	fd = open(file, O_RDONLY);
	if (fd < 0)
		return -1;
	got = read(fd, text, sizeof(text) - 1);
	close(fd);
	if (got <= 0)
		return -1;
	text[got] = 0;
	if (sscanf(text, "%u:%u", &major, &minor) != 2)
		return -1;
	unlink(path);
	return mknod(path, S_IFCHR | 0600, makedev(major, minor));
}

static int set_mode(uint32_t xres, uint32_t yres, uint32_t bpp)
{
	struct amithlon_fb_mode mode = {.xres = xres, .yres = yres, .xres_virtual = xres, .bpp = bpp};

	return ioctl(control, AMITHLON_FB_SET_MODE, &mode);
}

static int command(unsigned long number, void *argument)
{
	return ioctl(emulator, number, argument) ? -errno : 0;
}

static uint32_t get(uint32_t x, uint32_t y, uint32_t xres, uint32_t bpp)
{
	uint8_t *p = vram + ((size_t)y * xres + x) * (bpp / 8);

	return bpp == 8 ? *p : bpp == 16 ? *(uint16_t *)p : *(uint32_t *)p;
}

static int rect_is(uint32_t x0, uint32_t y0, uint32_t w, uint32_t h, uint32_t xres, uint32_t bpp,
		   uint32_t value)
{
	for (uint32_t y = y0; y < y0 + h; ++y)
		for (uint32_t x = x0; x < x0 + w; ++x)
			if (get(x, y, xres, bpp) != value)
				return 0;
	return 1;
}

static uint64_t pages_bits[65536 / 64];
static struct amithlon_fb_changes changes;

static int collect(void)
{
	memset(pages_bits, 0, sizeof(pages_bits));
	changes.pages = (uint64_t)(uintptr_t)pages_bits;
	changes.page_bits = 65536;
	return ioctl(control, AMITHLON_FB_GET_CHANGES, &changes);
}

static int page_marked(unsigned long page)
{
	return (pages_bits[page / 64] >> (page % 64)) & 1;
}

static int pages_marked(void)
{
	int n = 0;

	for (unsigned int i = 0; i < 65536 / 64; ++i)
		n += __builtin_popcountll(pages_bits[i]);
	return n;
}

static void drawing(uint32_t bpp)
{
	const uint32_t xres = 640, yres = 480;
	uint32_t c = bpp == 8 ? 0x5a5a5a5a : bpp == 16 ? 0xf81ff81f : 0x00123456;
	uint32_t value = bpp == 8 ? 0x5a : bpp == 16 ? 0xf81f : 0x00123456;
	char what[64];

	CHECK("mode taken", set_mode(xres, yres, bpp) == 0);
	memset(vram, 0, (size_t)xres * yres * 4);

	struct amithlon_fill fill = {.sx = 10, .sy = 20, .width = 100, .height = 50, .colour = c};
	snprintf(what, sizeof(what), "fill in %u bits", bpp);
	CHECK(what, command(AMITHLON_FILL_RECT, &fill) == 0 && rect_is(10, 20, 100, 50, xres, bpp, value) &&
		    get(9, 20, xres, bpp) == 0 && get(110, 20, xres, bpp) == 0 && get(10, 70, xres, bpp) == 0);

	/* Overlapping copy, downwards and to the right by a few pixels. */
	struct amithlon_copy copy = {.sx = 10, .sy = 20, .dx = 15, .dy = 25, .width = 100, .height = 50};
	snprintf(what, sizeof(what), "overlapping copy in %u bits", bpp);
	CHECK(what, command(AMITHLON_COPY_RECT, &copy) == 0 && rect_is(15, 25, 100, 50, xres, bpp, value) &&
		    rect_is(10, 20, 100, 5, xres, bpp, value) && get(114, 74, xres, bpp) == value);
	/* And back upwards. */
	struct amithlon_copy back = {.sx = 15, .sy = 25, .dx = 12, .dy = 22, .width = 100, .height = 50};
	snprintf(what, sizeof(what), "overlapping copy up in %u bits", bpp);
	CHECK(what, command(AMITHLON_COPY_RECT, &back) == 0 && rect_is(12, 22, 100, 50, xres, bpp, value));

	/* A template: rows of 0xa5 (10100101), 8 pixels wide, starting 3 bits in. */
	static uint8_t template_data[16][4];
	for (int r = 0; r < 16; ++r) {
		template_data[r][0] = 0x14;	/* 000 10100 */
		template_data[r][1] = 0xa0;	/*     101 00000 -> bits 3..10 = 10100101 */
	}
	uint32_t fg = bpp == 16 ? 0xff00ff00 /* green as 0xffRRGGBB */ : bpp == 8 ? 7 : 0x00ff00;
	uint32_t want_fg = bpp == 16 ? 0x07e0 : fg, bg = bpp == 8 ? 3 : bpp == 16 ? 0x001f : 0x0000ff;
	struct amithlon_blittemplate t = {
		.sx = 200, .sy = 200, .width = 8, .height = 16, .colour0 = bg, .colour1 = fg, .offset = 3,
		.pitch = 4, .data = (uint32_t)(uintptr_t)template_data, .rop3 = 0xcc,
	};
	static const int pattern[8] = {1, 0, 1, 0, 0, 1, 0, 1};
	int ok = command(AMITHLON_BLIT_TEMP, &t) == 0;
	for (int y = 0; y < 16 && ok; ++y)
		for (int x = 0; x < 8; ++x)
			ok &= get(200 + (uint32_t)x, 200 + (uint32_t)y, xres, bpp) == (pattern[x] ? want_fg : bg);
	snprintf(what, sizeof(what), "template (JAM2) in %u bits", bpp);
	CHECK(what, ok);

	t.rop3 = 0x66;
	snprintf(what, sizeof(what), "template with another rop refused in %u bits", bpp);
	CHECK(what, command(AMITHLON_BLIT_TEMP, &t) == -EINVAL);
	if (bpp == 16) {
		t.rop3 = 0xcc;
		t.colour0 = 0;
		CHECK("template with colour0 0 in 16 bits (JAM1?) refused", command(AMITHLON_BLIT_TEMP, &t) == -EINVAL);
	}

	struct amithlon_fill outside = {.sx = 600, .sy = 0, .width = 100, .height = 1, .colour = c};
	snprintf(what, sizeof(what), "fill beyond the row refused in %u bits", bpp);
	CHECK(what, command(AMITHLON_FILL_RECT, &outside) == -EINVAL);
	struct amithlon_fill below = {.sx = 0, .sy = 200000, .width = 1, .height = 1, .colour = c};
	snprintf(what, sizeof(what), "fill beyond video memory refused in %u bits", bpp);
	CHECK(what, command(AMITHLON_FILL_RECT, &below) == -EINVAL);
}

int main(void)
{
	long fd;

	mount("proc", "/proc", "proc", 0, 0);
	mount("sysfs", "/sys", "sysfs", 0, 0);
	mkdir("/dev", 0755);
	setvbuf(stdout, 0, _IONBF, 0);

	fd = open("/amithlon_fb.ko", O_RDONLY);
	CHECK("module loaded", fd >= 0 && syscall(SYS_finit_module, fd, "", 0) == 0);
	CHECK("nodes made", node("amithlon_fb", "/dev/amithlon_fb") == 0 && node("amithlon_fb0", "/dev/fb0") == 0);
	control = open("/dev/amithlon_fb", O_RDWR);
	emulator = open("/dev/fb0", O_RDWR);
	CHECK("devices open", control >= 0 && emulator >= 0);

	struct amithlon_fill early = {.width = 1, .height = 1};
	CHECK("commands refused before a mode", command(AMITHLON_FILL_RECT, &early) == -EINVAL);

	vram = mmap(0, 64 << 20, PROT_READ | PROT_WRITE, MAP_SHARED, control, 0);
	CHECK("video memory mapped", vram != MAP_FAILED);
	if (vram == MAP_FAILED)
		goto end;
	int readonly = open("/dev/amithlon_fb", O_RDONLY);
	void *view = mmap(0, 1 << 20, PROT_READ, MAP_SHARED, readonly, 0);
	CHECK("read-only shared mapping of a read-only descriptor", view != MAP_FAILED);
	CHECK("private mapping refused", mmap(0, 4096, PROT_READ, MAP_PRIVATE, control, 0) == MAP_FAILED);

	drawing(8);
	drawing(16);
	drawing(32);

	/* Write tracking. */
	collect();
	CHECK("nothing pending after collecting", collect() == 0 && pages_marked() == 0 && changes.rect_count == 0);
	vram[5 * 4096 + 17] = 1;
	CHECK("a write through a mapping is reported", collect() == 0 && page_marked(5) && pages_marked() == 1);
	CHECK("and only once", collect() == 0 && pages_marked() == 0);
	vram[5 * 4096 + 18] = 2;
	CHECK("a second write is reported again", collect() == 0 && page_marked(5) && pages_marked() == 1);
	CHECK("the read-only view sees the writes", ((volatile uint8_t *)view)[5 * 4096 + 18] == 2);

	set_mode(640, 480, 16);
	collect();
	struct amithlon_fill fill = {.sx = 0, .sy = 10, .width = 640, .height = 1, .colour = 0xffffffff};
	command(AMITHLON_FILL_RECT, &fill);
	CHECK("a fill is reported as a rectangle and its page", collect() == 0 && changes.rect_count == 1 &&
	      changes.rects[0].op == AMITHLON_FB_OP_FILL && changes.rects[0].y == 10 &&
	      page_marked(10 * 1280 / 4096));

	struct amithlon_poscursor pos = {.x = 1, .y = 2, .on = 1};
	CHECK("pointer refused while cursor=0", command(AMITHLON_POS_CURSOR, &pos) == -EINVAL);
	CHECK("COPY_RECT_COMPLETE refused", command(AMITHLON_COPY_RECT_COMPLETE, &pos) == -EINVAL);

	/* The pointer, once a presenter has said that it shows it. */
	uint32_t shown = 1, words[64] = {0};
	uint8_t red[4] = {0, 0x11, 0x22, 0x33}, green[4] = {0, 0x44, 0x55, 0x66}, blue[4] = {0, 0x77, 0x88, 0x99};
	struct amithlon_setcursor set = {(uint32_t)(uintptr_t)words, (uint32_t)(uintptr_t)red,
					 (uint32_t)(uintptr_t)green, (uint32_t)(uintptr_t)blue};
	static struct amithlon_fb_cursor cursor;
	struct pollfd wait = {.fd = control, .events = POLLPRI};

	words[0] = 0x80000000u;		/* row 0, plane 0: x 0 has colour 1 */
	words[1] = 0x40000000u;		/* row 0, plane 1: x 1 has colour 2 */
	CHECK("pointer taken after SET_POINTER", ioctl(control, AMITHLON_FB_SET_POINTER, &shown) == 0 &&
	      command(AMITHLON_SET_CURSOR, &set) == 0 && command(AMITHLON_POS_CURSOR, &pos) == 0);
	CHECK("a pointer change is POLLPRI", poll(&wait, 1, 0) == 1 && (wait.revents & POLLPRI));
	CHECK("pointer image and place", ioctl(control, AMITHLON_FB_GET_CURSOR, &cursor) == 0 &&
	      cursor.image[0] == 0xff114477u && cursor.image[1] == 0xff225588u && cursor.image[2] == 0 &&
	      cursor.x == 1 && cursor.y == 2 && cursor.visible == 1);
	wait.revents = 0;
	CHECK("no POLLPRI once read", poll(&wait, 1, 0) == 0);
	shown = 0;
	CHECK("pointer refused again after SET_POINTER 0",
	      ioctl(control, AMITHLON_FB_SET_POINTER, &shown) == 0 && command(AMITHLON_POS_CURSOR, &pos) == -EINVAL);

	/* The 3D doorbell. */
	CHECK("doorbell node made", node("amithlon_3d", "/dev/amithlon_3d") == 0);
	int client = open("/dev/amithlon_3d", O_RDWR), server = open("/dev/amithlon_3d", O_RDWR);
	int other = open("/dev/amithlon_3d", O_RDWR);
	uint32_t seq = 1;
	struct amithlon_3d_ring ring = {.address = 0x10000000u, .size = 65536};
	struct amithlon_3d_work work;
	struct pollfd ready = {.fd = server, .events = POLLIN};

	CHECK("doorbell devices open", client >= 0 && server >= 0 && other >= 0);
	CHECK("no server: SUBMIT and WAIT say ENOTCONN",
	      ioctl(client, AMITHLON_3D_SUBMIT, &seq) == -1 && errno == ENOTCONN &&
	      ioctl(client, AMITHLON_3D_WAIT, &seq) == -1 && errno == ENOTCONN);
	CHECK("one server only", ioctl(server, AMITHLON_3D_SERVE) == 0 &&
	      ioctl(other, AMITHLON_3D_SERVE) == -1 && errno == EBUSY);
	CHECK("a client cannot take the work", ioctl(client, AMITHLON_3D_GET_WORK, &work) == -1 && errno == EPERM);
	CHECK("the ring reaches the server", ioctl(client, AMITHLON_3D_SET_RING, &ring) == 0 &&
	      ioctl(server, AMITHLON_3D_GET_WORK, &work) == 0 && work.address == ring.address &&
	      work.size == ring.size && work.generation == 1 && work.pid == (uint32_t)getpid() &&
	      poll(&ready, 1, 0) == 0);
	seq = 5;
	CHECK("SUBMIT wakes the server", ioctl(client, AMITHLON_3D_SUBMIT, &seq) == 0 && poll(&ready, 1, 0) == 1 &&
	      ioctl(server, AMITHLON_3D_GET_WORK, &work) == 0 && work.submitted == 5);
	CHECK("COMPLETE ends the wait", ioctl(server, AMITHLON_3D_COMPLETE, &seq) == 0 &&
	      ioctl(client, AMITHLON_3D_WAIT, &seq) == 0 && poll(&ready, 1, 0) == 0);
	seq = 6;
	CHECK("a stuck server: EAGAIN after 2 s", ioctl(client, AMITHLON_3D_SUBMIT, &seq) == 0 &&
	      ioctl(client, AMITHLON_3D_WAIT, &seq) == -1 && errno == EAGAIN);
	close(server);
	CHECK("server gone: ENOTCONN", ioctl(client, AMITHLON_3D_WAIT, &seq) == -1 && errno == ENOTCONN);
	CHECK("then another may serve", ioctl(other, AMITHLON_3D_SERVE) == 0);
	close(other);
	close(client);

	struct amithlon_fb_stats stats;
	CHECK("statistics", ioctl(control, AMITHLON_FB_GET_STATS, &stats) == 0 && stats.done[0] >= 3 &&
	      stats.write_faults >= 2);
end:
	printf("fbtest: %d of %d checks failed\n", failed, checks);
	sync();
	reboot(RB_POWER_OFF);
	return 0;
}
