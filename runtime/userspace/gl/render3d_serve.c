/* SPDX-License-Identifier: GPL-2.0-only */
/* Serving the 3D doorbell: a thread of amithlon-gl that takes the commands
 * of the emulator's Warp3D code from its ring and executes them.
 *
 * The ring and everything its commands point at are in the emulator's
 * memory, at the Amiga addresses: /proc/<pid>/mem reads and writes them.
 * That covers every kind of Amiga memory alike (the kernel's access hook
 * of /dev/amithlon_ram, /dev/mem, the video memory), and a write into video
 * memory goes through the emulator's own mapping of it, so amithlon_fb sees
 * it and the presenter shows it.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>
#include <GLES3/gl3.h>

#include "../../include/amithlon_3d_ring.h"
#include "../../include/amithlon_fb_abi.h"
#include "render3d.h"

struct server {
    EGLDisplay display;
    int doorbell, memory;
    uint32_t pid;
};

static int memory_read(void *self, uint32_t address, void *to, size_t bytes)
{
    struct server *s = self;

    while (bytes) {
        ssize_t got = pread(s->memory, to, bytes, (off_t)address);

        if (got <= 0)
            return -1;
        to = (uint8_t *)to + got;
        address += (uint32_t)got;
        bytes -= (size_t)got;
    }
    return 0;
}

static pthread_mutex_t memory_lock = PTHREAD_MUTEX_INITIALIZER;
static int memory_lock_file = -1;   /* --3d-only: the presenter is another process */

void render3d_memory_lock(void)
{
    pthread_mutex_lock(&memory_lock);
    if (memory_lock_file >= 0)
        while (flock(memory_lock_file, LOCK_EX) && errno == EINTR)
            ;
}

void render3d_memory_unlock(void)
{
    if (memory_lock_file >= 0)
        flock(memory_lock_file, LOCK_UN);
    pthread_mutex_unlock(&memory_lock);
}

static int memory_write(void *self, uint32_t address, const void *from, size_t bytes)
{
    struct server *s = self;
    int result = 0;

    render3d_memory_lock();
    while (bytes) {
        ssize_t put = pwrite(s->memory, from, bytes, (off_t)address);

        if (put <= 0) {
            result = -1;
            break;
        }
        from = (const uint8_t *)from + put;
        address += (uint32_t)put;
        bytes -= (size_t)put;
    }
    render3d_memory_unlock();
    return result;
}

static uint64_t seconds(void)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec;
}

static void *serve(void *argument)
{
    struct server *s = argument;
    struct r3d_memory memory = {memory_read, memory_write, s};
    struct render3d *renderer;
    struct amithlon_3d_work work;
    uint32_t generation = 0, position = 0;
    int usable = 0;
    uint8_t *buffer = 0;
    size_t buffer_size = 0;
    uint64_t since = seconds();
    char why[256];

    renderer = render3d_new(s->display, why, sizeof(why));
    if (!renderer) {
        render3d_log("3D: no renderer: %s\n", why);
        close(s->doorbell);
        return 0;
    }
    if (ioctl(s->doorbell, AMITHLON_3D_SERVE)) {
        render3d_log("3D: the doorbell has another server already (%s)\n", strerror(errno));
        return 0;
    }
    render3d_log("3D: renderer ready, %s\n", (const char *)glGetString(GL_RENDERER));
    for (;;) {
        struct pollfd wait = {.fd = s->doorbell, .events = POLLIN};

        if (seconds() - since >= 60) {
            struct render3d_stats st;

            render3d_take_stats(renderer, &st);
            if (st.commands)
                render3d_log("3D: in the last minute %lu commands, %lu draws of %lu vertices, %lu flushes, "
                             "%lu loads, %lu texture images\n",
                             (unsigned long)st.commands, (unsigned long)st.draws, (unsigned long)st.vertices,
                             (unsigned long)st.flushes, (unsigned long)st.loads, (unsigned long)st.textures);
            since = seconds();
        }
        if (poll(&wait, 1, 1000) < 0 && errno != EINTR)
            break;
        if (ioctl(s->doorbell, AMITHLON_3D_GET_WORK, &work))
            break;
        if (work.generation != generation) {
            /* a new ring: the emulator started its Warp3D anew */
            generation = work.generation;
            position = 0;
            render3d_reset(renderer);
            if (work.pid != s->pid) {
                char path[32];

                if (s->memory >= 0)
                    close(s->memory);
                snprintf(path, sizeof(path), "/proc/%u/mem", work.pid);
                s->memory = open(path, O_RDWR | O_CLOEXEC);
                s->pid = work.pid;
                if (s->memory < 0)
                    render3d_log("3D: %s cannot be opened: %s\n", path, strerror(errno));
                else
                    render3d_log("3D: a ring of %u KiB at 0x%08x in process %u\n", work.size >> 10,
                                 work.address, work.pid);
            }
            usable = !(work.size & (work.size - 1)) && work.size >= 4096 && !(work.address & 7);
            if (!usable)
                render3d_log("3D: the ring (0x%08x, %u bytes) is not usable\n", work.address, work.size);
            if (work.size > buffer_size) {
                free(buffer);
                buffer = malloc(work.size);
                buffer_size = buffer ? work.size : 0;
            }
        }
        if (work.submitted == position)
            continue;
        while (position != work.submitted) {
            uint32_t offset = position & (work.size - 1), chunk = work.submitted - position;

            if (!usable || s->memory < 0 || !buffer) {
                position = work.submitted;
                break;
            }
            if (chunk > work.size - offset)
                chunk = work.size - offset;
            if (chunk > work.size) {    /* more than the ring: the client is confused */
                position = work.submitted;
                break;
            }
            if (memory_read(s, work.address + offset, buffer, chunk)) {
                render3d_log("3D: the ring cannot be read (%s)\n", strerror(errno));
                position = work.submitted;
                break;
            }
            render3d_execute(renderer, &memory, buffer, chunk);
            position += chunk;
        }
        render3d_batch_done(renderer);
        if (ioctl(s->doorbell, AMITHLON_3D_COMPLETE, &position))
            break;
    }
    render3d_log("3D: the doorbell failed (%s); no more 3D\n", strerror(errno));
    return 0;
}

static int serve_open(struct server *s, EGLDisplay display)
{
    s->display = display;
    s->memory = -1;
    s->doorbell = open("/dev/amithlon_3d", O_RDWR | O_CLOEXEC);
    if (s->doorbell < 0) {
        render3d_log("3D: /dev/amithlon_3d: %s; no 3D\n", strerror(errno));
        return -1;
    }
    return 0;
}

int render3d_serve_start(EGLDisplay display)
{
    static struct server server;
    pthread_t thread;
    pthread_attr_t attributes;

    if (serve_open(&server, display))
        return -1;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread, &attributes, serve, &server)) {
        close(server.doorbell);
        return -1;
    }
    return 0;
}

int render3d_serve_alone(EGLDisplay display, const char *lock_file)
{
    static struct server server;

    /* Opened here and not inherited: a flock() belongs to the open file, and
     * with the presenter's own one the two would hold it together. */
    memory_lock_file = open(lock_file, O_RDWR | O_CLOEXEC);
    if (memory_lock_file < 0) {
        render3d_log("3D: %s: %s; no 3D\n", lock_file, strerror(errno));
        return -1;
    }
    if (serve_open(&server, display))
        return -1;
    serve(&server);
    return -1;      /* it only comes back when it cannot go on */
}
