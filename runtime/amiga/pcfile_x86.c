// SPDX-License-Identifier: GPL-2.0-only
/* The x86 half of PCGet, PCPut and PCDir (amiga/pcfile.s): files of the PC
 * side, read and written from an Amiga Shell.
 *
 * AmigaOS loads this into the emulator, the way the x86 half of every
 * Amithlon driver is loaded (docs/ARCHITECTURE.md, 2.4), and the 68k
 * program calls the functions below. They work on one directory of the
 * Linux side and on nothing else: /shared, which /init makes a name for
 * the directory amithlon/shared on the boot medium (diskinit.c). A name
 * that would lead out of it is refused.
 *
 * Nothing of the emulator's C library is used; the system calls are made
 * directly, as a 32-bit program makes them. mksetupcd.py compiles this
 * with the host's gcc -m32 into pcfile.elf.
 *
 * Amiga addresses are valid addresses here (the emulator's memory is laid
 * out that way), so a pointer from the 68k side is used as it comes.
 */
typedef unsigned int u32;

#define AMIGA __attribute__((regparm(3)))	/* how 68k code's d0, d1 and d2 arrive */

#define SHARED "/shared/"
#define NAME_MAX 255

#define SYS_read 3
#define SYS_write 4
#define SYS_open 5
#define SYS_close 6
#define SYS_unlink 10
#define SYS_fsync 118
#define SYS_stat64 195
#define SYS_getdents64 220

#define O_RDONLY 0
#define O_WRONLY 1
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_LARGEFILE 0100000
#define O_DIRECTORY 0200000
#define EINTR 4
#define ENAMETOOLONG 36

int pc_open(const char *name, u32 writing) AMIGA;
int pc_read(int fd, void *buffer, u32 bytes) AMIGA;
int pc_write(int fd, const void *buffer, u32 bytes) AMIGA;
int pc_close(int fd, u32 written) AMIGA;
int pc_delete(const char *name) AMIGA;
int pc_list(char *text, u32 size) AMIGA;
int pc_speed_name(char *text, u32 size, const u32 *stamp) AMIGA;
int pc_speed_header(char *text, u32 size, const u32 *stamp) AMIGA;

static int call(int number, u32 a, u32 b, u32 c)
{
	int result;

	do
		__asm__ volatile("int $0x80" : "=a"(result) : "a"(number), "b"(a), "c"(b), "d"(c) : "memory");
	while (result == -EINTR);
	return result;
}

/* "/shared/" and the name, if the name stays inside: no "..", and "/"
 * only between the names of directories. Returns 0, or the error.
 */
static int inside(char *path, const char *name)
{
	u32 used = sizeof(SHARED) - 1, start = 1;

	__builtin_memcpy(path, SHARED, sizeof(SHARED));
	if (!name || !*name)
		return -ENAMETOOLONG;
	for (; *name; ++name) {
		if (used == sizeof(SHARED) + NAME_MAX - 1)
			return -ENAMETOOLONG;
		if (start && (*name == '/' || (name[0] == '.' && name[1] == '.' && (!name[2] || name[2] == '/'))))
			return -ENAMETOOLONG;
		start = *name == '/';
		path[used++] = *name;
	}
	path[used] = 0;
	return start ? -ENAMETOOLONG : 0;
}

/* Opens a file of the shared directory, to read it or to write it anew.
 * Returns a descriptor, or a negative Linux error number.
 */
AMIGA int pc_open(const char *name, u32 writing)
{
	char path[sizeof(SHARED) + NAME_MAX];
	int result = inside(path, name);

	if (result)
		return result;
	return call(SYS_open, (u32)path,
		    O_LARGEFILE | (writing ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY), 0644);
}

/* Returns the bytes read, 0 at the end, or a negative error number. */
AMIGA int pc_read(int fd, void *buffer, u32 bytes)
{
	return call(SYS_read, (u32)fd, (u32)buffer, bytes);
}

/* Writes all of it. Returns 0, or a negative error number. */
AMIGA int pc_write(int fd, const void *buffer, u32 bytes)
{
	while (bytes) {
		int written = call(SYS_write, (u32)fd, (u32)buffer, bytes);

		if (written <= 0)
			return written ? written : -5;
		buffer = (const char *)buffer + written;
		bytes -= (u32)written;
	}
	return 0;
}

/* Closes the file; one that was written is first put on the medium, so
 * that it is there when the command has ended. Returns 0 or the error.
 */
AMIGA int pc_close(int fd, u32 written)
{
	int result = written ? call(SYS_fsync, (u32)fd, 0, 0) : 0;
	int closed = call(SYS_close, (u32)fd, 0, 0);

	return result ? result : closed;
}

AMIGA int pc_delete(const char *name)
{
	char path[sizeof(SHARED) + NAME_MAX];
	int result = inside(path, name);

	return result ? result : call(SYS_unlink, (u32)path, 0, 0);
}

struct entry {
	unsigned long long inode, offset;
	unsigned short length;
	unsigned char type;
	char name[];
};

/* The 32-bit stat64 structure, as far as it is used. */
struct status {
	char before[16];
	u32 mode;
	char between[24];
	unsigned long long size;
	char after[44];
} __attribute__((packed));

static u32 number(char *text, unsigned long long value)
{
	char digits[24];
	u32 count = 0, used = 0;

	do {
		/* Without the compiler's helper for 64-bit division. */
		unsigned long long quotient = 0, rest = 0;

		for (int bit = 63; bit >= 0; --bit) {
			rest = rest << 1 | (value >> bit & 1);
			if (rest >= 10) {
				rest -= 10;
				quotient |= 1ULL << bit;
			}
		}
		digits[count++] = (char)('0' + rest);
		value = quotient;
	} while (value);
	while (count)
		text[used++] = digits[--count];
	return used;
}

/* Writes the list of the shared directory as text: a line for each file,
 * its size in bytes and its name, "(dir)" for a directory. Returns the
 * length of the text, or a negative error number. What does not fit is
 * left out, and the last line says so.
 */
AMIGA int pc_list(char *text, u32 size)
{
	static const char more[] = "(more)\n";
	char entries[4096], path[sizeof(SHARED) + NAME_MAX];
	int fd = call(SYS_open, (u32)SHARED, O_RDONLY | O_DIRECTORY | O_LARGEFILE, 0), got;
	u32 used = 0;

	if (fd < 0)
		return fd;
	if (size < sizeof(more))
		size = sizeof(more);
	size -= sizeof(more);
	while ((got = call(SYS_getdents64, (u32)fd, (u32)entries, sizeof(entries))) > 0) {
		for (int at = 0; at < got;) {
			const struct entry *entry = (const void *)(entries + at);
			struct status status;
			u32 length = 0;

			at += entry->length;
			while (entry->name[length])
				++length;
			if (entry->name[0] == '.' || length > NAME_MAX)
				continue;
			if (used + 32 + length > size) {
				__builtin_memcpy(text + used, more, sizeof(more) - 1);
				used += sizeof(more) - 1;
				got = 0;
				break;
			}
			__builtin_memcpy(path, SHARED, sizeof(SHARED) - 1);
			__builtin_memcpy(path + sizeof(SHARED) - 1, entry->name, length + 1);
			if (call(SYS_stat64, (u32)path, (u32)&status, 0))
				continue;
			if ((status.mode & 0170000) == 0040000) {
				__builtin_memcpy(text + used, "     (dir)", 10);
				used += 10;
			} else {
				char digits[24];
				u32 count = number(digits, status.size);

				for (u32 pad = count; pad < 10; ++pad)
					text[used++] = ' ';
				__builtin_memcpy(text + used, digits, count);
				used += count;
			}
			text[used++] = ' ';
			__builtin_memcpy(text + used, entry->name, length);
			used += length;
			text[used++] = '\n';
		}
		if (!got)
			break;
	}
	(void)call(SYS_close, (u32)fd, 0, 0);
	return got < 0 ? got : (int)used;
}

/* For C:Speed (amiga/speed.s), which saves what it measured as a file of
 * the shared directory, named after the machine and the time.
 */

/* Text that is added to as long as it fits; always ends in a 0. */
struct text {
	char *at;
	u32 used, size;
};

static void add(struct text *text, const char *from, u32 length)
{
	while (length-- && *from && text->used + 1 < text->size)
		text->at[text->used++] = *from++;
	text->at[text->used] = 0;
}

static void add_number(struct text *text, u32 value, u32 digits)
{
	char out[12];
	u32 count = 0;

	do {
		out[count++] = (char)('0' + value % 10);
		value /= 10;
	} while (value || count < digits);
	while (count) {
		char digit = out[--count];

		add(text, &digit, 1);
	}
}

/* The names of the machine and its processor, which /diskinit leaves in
 * /machine, one to a line: maker, model, version, processor (diskinit.c,
 * machine_report). Each field is empty if it is not there.
 */
static void machine(char fields[4][80])
{
	char text[4 * 80];
	int fd = call(SYS_open, (u32)"/machine", O_RDONLY, 0), got = fd < 0 ? 0 : call(SYS_read, (u32)fd, (u32)text, sizeof(text) - 1);
	u32 field = 0, used = 0;

	if (fd >= 0)
		(void)call(SYS_close, (u32)fd, 0, 0);
	for (u32 f = 0; f < 4; ++f)
		fields[f][0] = 0;
	for (int at = 0; at < got && field < 4; ++at) {
		if (text[at] == '\n') {
			fields[field++][used] = 0;
			used = 0;
		} else if (used + 1 < 80)
			fields[field][used++] = text[at];
	}
}

/* Days since 1 January 1978 (the Amiga's DateStamp) as year, month and
 * day, by the usual count in eras of 400 years from 1 March 0000.
 */
static void civil(u32 days, u32 *year, u32 *month, u32 *day)
{
	u32 z = days + 2922 + 719468, era = z / 146097, of_era = z - era * 146097;
	u32 years = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
	u32 of_year = of_era - (365 * years + years / 4 - years / 100), m = (5 * of_year + 2) / 153;

	*day = of_year - (153 * m + 2) / 5 + 1;
	*month = m < 10 ? m + 3 : m - 9;
	*year = years + era * 400 + (*month <= 2);
}

/* stamp: an Amiga DateStamp (days, minutes of the day, ticks), in the
 * Amiga's memory and so with the 68k's order of bytes. Writes
 * "2026-10-17 14:05" or, with "join", "2026-10-17-1405".
 */
static void add_time(struct text *text, const u32 *stamp, int join)
{
	u32 days = __builtin_bswap32(stamp[0]), minutes = __builtin_bswap32(stamp[1]), year, month, day;

	civil(days, &year, &month, &day);
	add_number(text, year, 4);
	add(text, "-", 1);
	add_number(text, month, 2);
	add(text, "-", 1);
	add_number(text, day, 2);
	add(text, join ? "-" : " ", 1);
	add_number(text, minutes / 60 % 24, 2);
	if (!join)
		add(text, ":", 1);
	add_number(text, minutes % 60, 2);
}

/* A name for the file: "speed-Dell-Precision-M4600-2026-10-17-1405.txt".
 * Of the machine's names only letters, digits, "." and "_" are kept, a
 * "-" for anything else. Returns the length.
 */
AMIGA int pc_speed_name(char *out, u32 size, const u32 *stamp)
{
	char fields[4][80], words[200];
	struct text text = {out, 0, size}, all = {words, 0, sizeof(words)};
	u32 length = 0, dash = 1;

	machine(fields);
	for (length = 0; fields[0][length] && fields[0][length] != ' '; ++length)
		;
	add(&all, fields[0], length);	/* "Dell", not "Dell Inc." */
	add(&all, " ", 1);
	add(&all, fields[1][0] || length ? fields[1] : "PC", 80);
	add(&text, "speed-", 6);
	for (const char *at = words; *at && text.used < 6 + 48; ++at) {
		char c = *at;
		int keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
			   c == '_';

		if (keep)
			add(&text, &c, 1);
		else if (!dash)
			add(&text, "-", 1);
		dash = !keep;
	}
	if (!dash)
		add(&text, "-", 1);
	add_time(&text, stamp, 1);
	add(&text, ".txt", 4);
	return (int)text.used;
}

/* The first lines of the file and of what Speed prints: the time, the
 * machine and its processor. Returns the length.
 */
AMIGA int pc_speed_header(char *out, u32 size, const u32 *stamp)
{
	char fields[4][80];
	struct text text = {out, 0, size};

	machine(fields);
	add(&text, "Speed of Amithlon, ", 19);
	add_time(&text, stamp, 0);
	add(&text, "\nmachine          ", 18);
	add(&text, fields[0][0] || fields[1][0] ? fields[0] : "?", 80);
	add(&text, " ", 1);
	add(&text, fields[1], 80);
	if (fields[2][0]) {
		add(&text, " (", 2);
		add(&text, fields[2], 80);
		add(&text, ")", 1);
	}
	add(&text, "\nprocessor        ", 18);
	add(&text, fields[3][0] ? fields[3] : "?", 80);
	add(&text, "\n", 1);
	return (int)text.used;
}
