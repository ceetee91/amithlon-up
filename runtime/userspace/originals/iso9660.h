/* SPDX-License-Identifier: GPL-2.0-only */
/* Reads files from an ISO 9660 CD image: the Amithlon or AmigaOS CD the
 * user gives us, whether a file of some 250 MB or the CD drive itself. The
 * image is never loaded whole: everything is read through a callback, a
 * sector or less at a time, into buffers inside struct iso.
 *
 * Names are taken from Rock Ridge (the SUSP "NM" entries, also when a name
 * is continued over several entries or in a continuation area), else from
 * the Joliet tree, else from the plain ISO 9660 names with their ";1" and
 * trailing "." taken off. Nothing on the image is trusted: every length
 * and position is checked against the buffer it points into, and every
 * loop has a bound, so a damaged or hostile image gives an error and never
 * a crash or a hang. Files of several extents are not supported.
 */
#ifndef AMITHLON_ISO9660_H
#define AMITHLON_ISO9660_H

#include <stddef.h>
#include <stdint.h>

void *memcpy(void *to, const void *from, size_t bytes);
void *memset(void *to, int value, size_t bytes);

#define ISO_SECTOR 2048
#define ISO_NAME_MAX 256                     /* longest name, with its NUL */
#define ISO_MAX_DIRECTORY (64UL * 1024 * 1024) /* a bigger directory is taken as damage */
#define ISO_MAX_CE_HOPS 16                   /* continuation areas followed per record */
#define ISO_MAX_SUSP_ENTRIES 1024            /* SUSP entries looked at per record */
#define ISO_MAX_DESCRIPTORS 64               /* volume descriptors looked at */

enum {
    ISO_ERROR_READ = -1,        /* the callback failed or read short */
    ISO_ERROR_FORMAT = -2,      /* not ISO 9660, or damaged */
    ISO_ERROR_NOT_FOUND = -3,
    ISO_ERROR_UNSUPPORTED = -4, /* a file of several extents */
    ISO_ERROR_NOT_DIRECTORY = -5,
};

/* Returns the number of bytes read, or a negative number. */
typedef long (*iso_read_fn)(void *context, void *buffer, unsigned long length, unsigned long long offset);

struct iso_file {
    unsigned long long offset; /* of the data, in bytes from the start of the image */
    unsigned long long size;
    int directory;
};

struct iso {
    iso_read_fn read;
    void *context;
    struct iso_file root;         /* of the primary volume */
    struct iso_file joliet_root;  /* of the Joliet volume, if there is one */
    int joliet;                   /* a Joliet volume was found */
    int rock_ridge;               /* the primary volume has Rock Ridge (NM) names */
    unsigned int susp_skip;       /* bytes before the SUSP entries of a record, from SP */
    unsigned char sector[ISO_SECTOR];   /* the directory sector being looked at */
    unsigned char extra[ISO_SECTOR];    /* continuation areas, and Rock Ridge child links */
};

static inline uint32_t iso_le32(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

/* Reads exactly LENGTH bytes, or fails. */
static inline int iso_read_exact(struct iso *iso, void *buffer, unsigned long length, unsigned long long offset)
{
    long got = iso->read(iso->context, buffer, length, offset);

    return got >= 0 && (unsigned long)got == length ? 0 : ISO_ERROR_READ;
}

static inline unsigned char iso_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 32) : c;
}

/* Compares a name with LENGTH bytes of a path component, exactly or
 * ignoring the case of ASCII letters. */
static inline int iso_same(const char *name, const char *component, unsigned long length, int fold)
{
    unsigned long i;

    for (i = 0; i < length; ++i) {
        unsigned char a = (unsigned char)name[i], b = (unsigned char)component[i];

        if (!a)
            return 0;
        if (a != b && (!fold || iso_lower(a) != iso_lower(b)))
            return 0;
    }
    return name[length] == 0;
}

/* A directory record, checked: its length covers what it says it holds. */
struct iso_record {
    const unsigned char *bytes;
    unsigned int length;
    unsigned int name_length;
    const unsigned char *name;
};

static inline int iso_record_check(const unsigned char *bytes, unsigned int room, struct iso_record *record)
{
    unsigned int length = bytes[0];

    if (length < 34 || length > room)
        return ISO_ERROR_FORMAT;
    record->bytes = bytes;
    record->length = length;
    record->name_length = bytes[32];
    record->name = bytes + 33;
    if (33 + record->name_length > length)
        return ISO_ERROR_FORMAT;
    return 0;
}

/* The file a record describes. */
static inline void iso_record_file(const struct iso_record *record, struct iso_file *file)
{
    file->offset = ((unsigned long long)iso_le32(record->bytes + 2) + record->bytes[1]) * ISO_SECTOR;
    file->size = iso_le32(record->bytes + 10);
    file->directory = (record->bytes[25] & 2) != 0;
}

/* What the SUSP entries of a record say. */
struct iso_susp {
    char name[ISO_NAME_MAX];
    unsigned int name_length;
    int has_name;        /* NM entries were found */
    int name_overflow;   /* ... but the name did not fit */
    int name_open;       /* the last NM entry said "continued" */
    int relocated;       /* RE: the real place of this directory is elsewhere */
    int child_link;      /* CL: this "file" is the directory at child_block */
    uint32_t child_block;
    int sp;              /* SP found (only looked at in the root's "." record) */
    unsigned int sp_skip;
    int names_seen;      /* NM entries, of any kind */
};

/* Goes through the SUSP entries in AREA, then through the continuation
 * areas the CE entries point to. AREA must not be iso->extra: continuation
 * areas are read into iso->extra. */
static inline int iso_susp_parse(struct iso *iso, const unsigned char *area, unsigned int length, struct iso_susp *susp)
{
    unsigned int hops = 0, entries = 0;

    memset(susp, 0, sizeof *susp);
    for (;;) {
        unsigned long long ce_offset = 0;
        unsigned int ce_length = 0, at = 0;
        int ce = 0;

        while (at + 4 <= length && entries++ < ISO_MAX_SUSP_ENTRIES) {
            const unsigned char *entry = area + at;
            unsigned int size = entry[2];

            if (size < 4 || at + size > length)
                break;
            if (entry[0] == 'S' && entry[1] == 'T')
                break;
            if (entry[0] == 'C' && entry[1] == 'E' && size >= 28) {
                ce_offset = (unsigned long long)iso_le32(entry + 4) * ISO_SECTOR + iso_le32(entry + 12);
                ce_length = iso_le32(entry + 20);
                ce = 1;
            } else if (entry[0] == 'S' && entry[1] == 'P' && size >= 7 && entry[4] == 0xbe && entry[5] == 0xef) {
                susp->sp = 1;
                susp->sp_skip = entry[6];
            } else if (entry[0] == 'N' && entry[1] == 'M' && size >= 5) {
                unsigned int flags = entry[4], part = size - 5;

                susp->names_seen = 1;
                if (flags & 6) {          /* "." or "..": not a name */
                    at += size;
                    continue;
                }
                if (!susp->has_name || !susp->name_open)
                    susp->name_length = 0, susp->name_overflow = 0;
                susp->has_name = 1;
                if (susp->name_length + part >= ISO_NAME_MAX)
                    susp->name_overflow = 1;
                else {
                    memcpy(susp->name + susp->name_length, entry + 5, part);
                    susp->name_length += part;
                }
                susp->name_open = (flags & 1) != 0;
            } else if (entry[0] == 'C' && entry[1] == 'L' && size >= 12) {
                susp->child_link = 1;
                susp->child_block = iso_le32(entry + 4);
            } else if (entry[0] == 'R' && entry[1] == 'E') {
                susp->relocated = 1;
            }
            at += size;
        }
        if (!ce || ++hops > ISO_MAX_CE_HOPS || entries >= ISO_MAX_SUSP_ENTRIES)
            break;
        if (ce_length > ISO_SECTOR)
            ce_length = ISO_SECTOR;
        if (ce_length < 4)
            break;
        if (iso_read_exact(iso, iso->extra, ce_length, ce_offset))
            return ISO_ERROR_READ;
        area = iso->extra;
        length = ce_length;
    }
    if (susp->has_name) {
        /* A NUL inside a name would cut it short; take it as no name. */
        for (unsigned int i = 0; i < susp->name_length; ++i)
            if (!susp->name[i])
                susp->name_overflow = 1;
        susp->name[susp->name_length] = 0;
    }
    return 0;
}

/* The plain ISO 9660 name, without ";1" and a trailing ".". */
static inline void iso_plain_name(const struct iso_record *record, char *name)
{
    unsigned int length = 0;

    for (unsigned int i = 0; i < record->name_length && length < ISO_NAME_MAX - 1; ++i) {
        unsigned char c = record->name[i];

        if (c == ';' || !c)
            break;
        name[length++] = (char)c;
    }
    if (length && name[length - 1] == '.')
        --length;
    name[length] = 0;
}

/* A Joliet name (UCS-2, big-endian), as Latin-1, characters beyond that
 * shown as "?", without ";1" and a trailing ".". */
static inline void iso_joliet_name(const struct iso_record *record, char *name)
{
    unsigned int length = 0;

    for (unsigned int i = 0; i + 1 < record->name_length && length < ISO_NAME_MAX - 1; i += 2) {
        unsigned int c = (unsigned int)record->name[i] << 8 | record->name[i + 1];

        if (c == ';' || !c)
            break;
        name[length++] = (char)(c < 256 ? c : '?');
    }
    if (length && name[length - 1] == '.')
        --length;
    name[length] = 0;
}

/* Called for every entry of a directory but "." and "..", with its name
 * and where it is. Returns nonzero to stop. It may itself walk or look up
 * other directories. */
typedef int (*iso_visit_fn)(void *ctx, const char *name, const struct iso_file *file, int multi_extent);

/* Goes through the records of DIR, in the Joliet tree if JOLIET. Returns 0
 * at the end, what VISIT returned if it stopped, or a negative error. */
static inline int iso_walk(struct iso *iso, const struct iso_file *dir, int joliet, iso_visit_fn visit, void *ctx)
{
    unsigned long long done = 0;
    char name[ISO_NAME_MAX];
    unsigned char sector[ISO_SECTOR]; /* here, so that VISIT may walk other directories */
    int continued = 0;                /* the last record was a part of a file, not its end */

    if (!dir->directory)
        return ISO_ERROR_NOT_DIRECTORY;
    if (dir->size > ISO_MAX_DIRECTORY)
        return ISO_ERROR_FORMAT;
    while (done < dir->size) {
        unsigned int room = dir->size - done < ISO_SECTOR ? (unsigned int)(dir->size - done) : ISO_SECTOR;
        unsigned int at = 0;

        if (iso_read_exact(iso, sector, room, dir->offset + done))
            return ISO_ERROR_READ;
        /* Records do not cross sectors: a length of 0 is padding up to the next. */
        while (at < room && sector[at]) {
            struct iso_record record;
            struct iso_file file;
            int result, multi;

            if (iso_record_check(sector + at, room - at, &record))
                return ISO_ERROR_FORMAT;
            at += record.length;
            if (record.name_length == 1 && record.name[0] <= 1)
                continue; /* "." and ".." */
            iso_record_file(&record, &file);
            /* Every record of a file of several extents but the last has
             * the flag; the last is a part too. */
            multi = (record.bytes[25] & 0x80) != 0 || continued;
            continued = (record.bytes[25] & 0x80) != 0;
            if (joliet)
                iso_joliet_name(&record, name);
            else if (!iso->rock_ridge)
                iso_plain_name(&record, name);
            else {
                struct iso_susp susp;
                unsigned int start = 33 + record.name_length + (record.name_length % 2 ? 0 : 1) + iso->susp_skip;

                if (start < record.length) {
                    unsigned char copy[256];

                    memcpy(copy, record.bytes + start, record.length - start);
                    if (iso_susp_parse(iso, copy, record.length - start, &susp))
                        return ISO_ERROR_READ;
                } else
                    memset(&susp, 0, sizeof susp);
                if (susp.relocated)
                    continue; /* shown where its CL entry is */
                if (susp.has_name && !susp.name_overflow && susp.name_length)
                    memcpy(name, susp.name, susp.name_length + 1);
                else
                    iso_plain_name(&record, name);
                if (susp.child_link) {
                    struct iso_record dot;

                    if (iso_read_exact(iso, iso->extra, ISO_SECTOR, (unsigned long long)susp.child_block * ISO_SECTOR) ||
                        iso_record_check(iso->extra, ISO_SECTOR, &dot))
                        return ISO_ERROR_FORMAT;
                    iso_record_file(&dot, &file);
                    file.directory = 1;
                }
            }
            if (!name[0])
                continue;
            result = visit(ctx, name, &file, multi);
            if (result)
                return result;
        }
        done += room;
    }
    return 0;
}

/* Looks at the root's "." record, where SP says the volume uses SUSP and
 * how many bytes come before the entries of every other record, and at the
 * root's first records: if they have NM entries, the volume has Rock Ridge
 * names. (Some images have SUSP and Rock Ridge entries, but no names.) */
static inline int iso_detect_rock_ridge(struct iso *iso)
{
    unsigned int room = iso->root.size < ISO_SECTOR ? (unsigned int)iso->root.size : ISO_SECTOR, at = 0, records = 0;

    if (room < 34 || iso_read_exact(iso, iso->sector, room, iso->root.offset))
        return ISO_ERROR_READ;
    while (at < room && iso->sector[at] && records < 16) {
        struct iso_record record;
        struct iso_susp susp;
        unsigned char copy[256];
        unsigned int start;

        if (iso_record_check(iso->sector + at, room - at, &record))
            return ISO_ERROR_FORMAT;
        start = 33 + record.name_length + (record.name_length % 2 ? 0 : 1) + (records ? iso->susp_skip : 0);
        if (start < record.length) {
            memcpy(copy, record.bytes + start, record.length - start);
            if (iso_susp_parse(iso, copy, record.length - start, &susp))
                return ISO_ERROR_READ;
            if (!records && susp.sp)
                iso->susp_skip = susp.sp_skip;
            if (susp.names_seen) {
                iso->rock_ridge = 1;
                return 0;
            }
        }
        at += record.length;
        ++records;
    }
    return 0;
}

/* Reads the volume descriptors. Returns 0, or a negative error. */
static inline int iso_open(struct iso *iso, iso_read_fn read, void *context)
{
    int primary = 0;

    memset(iso, 0, sizeof *iso);
    iso->read = read;
    iso->context = context;
    for (unsigned int i = 0; i < ISO_MAX_DESCRIPTORS; ++i) {
        const unsigned char *d = iso->sector;
        struct iso_record root;

        if (iso_read_exact(iso, iso->sector, ISO_SECTOR, (16ULL + i) * ISO_SECTOR))
            return primary ? 0 : ISO_ERROR_READ;
        if (d[1] != 'C' || d[2] != 'D' || d[3] != '0' || d[4] != '0' || d[5] != '1')
            return ISO_ERROR_FORMAT;
        if (d[0] == 255)
            break;
        if (d[0] != 1 && d[0] != 2)
            continue;
        if (iso_record_check(d + 156, 34, &root))
            return ISO_ERROR_FORMAT;
        if (d[0] == 1 && !primary) {
            iso_record_file(&root, &iso->root);
            iso->root.directory = 1;
            primary = 1;
        } else if (d[0] == 2 && !iso->joliet && d[88] == '%' && d[89] == '/' &&
                   (d[90] == '@' || d[90] == 'C' || d[90] == 'E')) {
            iso_record_file(&root, &iso->joliet_root);
            iso->joliet_root.directory = 1;
            iso->joliet = 1;
        }
    }
    if (!primary)
        return ISO_ERROR_FORMAT;
    if (iso->root.size > ISO_MAX_DIRECTORY)
        return ISO_ERROR_FORMAT;
    return iso_detect_rock_ridge(iso);
}

/* Which tree names are taken from. */
static inline const struct iso_file *iso_tree(const struct iso *iso, int *joliet)
{
    *joliet = !iso->rock_ridge && iso->joliet;
    return *joliet ? &iso->joliet_root : &iso->root;
}

struct iso_find {
    const char *component;
    unsigned long length;
    int fold;
    int found, multi;
    struct iso_file file;
};

static inline int iso_find_visit(void *ctx, const char *name, const struct iso_file *file, int multi)
{
    struct iso_find *find = ctx;

    if (!iso_same(name, find->component, find->length, find->fold))
        return 0;
    find->found = 1;
    find->multi = multi;
    find->file = *file;
    return 1;
}

/* Finds a file by its path, components separated by "/". Returns 0 and
 * fills in FILE, or a negative error: ISO_ERROR_UNSUPPORTED for a file of
 * several extents. */
static inline int iso_lookup(struct iso *iso, const char *path, struct iso_file *file)
{
    int joliet;
    struct iso_file at = *iso_tree(iso, &joliet);

    while (*path) {
        struct iso_find find;
        int result = 0;

        while (*path == '/')
            ++path;
        if (!*path)
            break;
        find.component = path;
        find.length = 0;
        while (path[find.length] && path[find.length] != '/')
            ++find.length;
        if (find.length >= ISO_NAME_MAX)
            return ISO_ERROR_NOT_FOUND;
        if (!at.directory)
            return ISO_ERROR_NOT_DIRECTORY;
        /* Rock Ridge names are matched exactly first; all are matched
         * ignoring case after that. */
        find.found = 0;
        for (find.fold = iso->rock_ridge && !joliet ? 0 : 1; find.fold < 2 && !find.found; ++find.fold) {
            result = iso_walk(iso, &at, joliet, iso_find_visit, &find);
            if (result < 0)
                return result;
        }
        if (!find.found)
            return ISO_ERROR_NOT_FOUND;
        if (find.multi)
            return ISO_ERROR_UNSUPPORTED;
        at = find.file;
        path += find.length;
    }
    *file = at;
    return 0;
}

struct iso_list_state {
    int (*callback)(void *ctx, const char *name, const struct iso_file *f);
    void *ctx;
};

static inline int iso_list_visit(void *ctx, const char *name, const struct iso_file *file, int multi)
{
    struct iso_list_state *state = ctx;

    if (multi)
        return 0;
    return state->callback(state->ctx, name, file);
}

/* Calls CALLBACK for every entry of a directory (NULL for the root), with
 * the name iso_lookup() would match, but for files of several extents,
 * which are left out. CALLBACK returns nonzero to stop; it
 * may call iso_list() and iso_lookup() itself, to go through a tree.
 * Returns 0, what CALLBACK returned, or a negative error. */
static inline int iso_list(struct iso *iso, const struct iso_file *dir,
                           int (*callback)(void *ctx, const char *name, const struct iso_file *f), void *ctx)
{
    struct iso_list_state state = { callback, ctx };
    int joliet;
    const struct iso_file *root = iso_tree(iso, &joliet);

    return iso_walk(iso, dir ? dir : root, joliet, iso_list_visit, &state);
}

#endif
