/* SPDX-License-Identifier: GPL-2.0-only
 * The Print Screen key in the GPU presenter: the supervisor's code for it
 * (supervisor/picture.h, picture_take.h), on what it needs from there. The
 * child process that writes the files is a fork of a program with threads:
 * it may use nothing that another thread could have locked, so no stdio
 * and no malloc.
 */
#include <linux/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>

#define DISPLAY_MAX_WIDTH 8192U
#define DISPLAY_MAX_HEIGHT 8192U
#define monotonic_ns() now_ns()
#define same_bytes(a, b, size) (!memcmp(a, b, size))
/* As the supervisor's: the result, or a negative errno value. */
#define sys(...) picture_result(syscall(__VA_ARGS__))

static long picture_result(long result)
{
    return result == -1 ? -errno : result;
}

__attribute__((format(printf, 3, 4)))
static unsigned int format(char *text, size_t size, const char *how, ...)
{
    va_list list;
    int length;

    va_start(list, how);
    length = vsnprintf(text, size, how, list);
    va_end(list);
    return length < 0 ? 0 : (size_t)length < size ? (unsigned int)length : (unsigned int)size - 1;
}

__attribute__((format(printf, 1, 2)))
static void print(const char *how, ...)
{
    char line[512];
    va_list list;
    int length;

    va_start(list, how);
    length = vsnprintf(line, sizeof(line), how, list);
    va_end(list);
    if (length > 0)
        (void)sys(__NR_write, 1, line, (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1);
}

#include "../supervisor/picture.h"
#include "../supervisor/picture_take.h"

/* Was Print Screen pressed? The supervisor blocked the signal before it
 * started this program. */
static int picture_wanted(void)
{
    static const struct timespec none;
    sigset_t set;

    picture_reap();
    sigemptyset(&set);
    sigaddset(&set, PICTURE_SIGNAL);
    return sigtimedwait(&set, 0, &none) == PICTURE_SIGNAL;
}

/* Takes the pictures, with the frame that was just drawn and is not yet
 * handed to the screen. */
static void picture_of_frame(int card, uint32_t width, uint32_t height)
{
    size_t bytes = (size_t)width * height * 4;
    uint32_t *frame = malloc(bytes), *turned = malloc(bytes);

    if (frame && turned) {
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, (GLsizei)width, (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, frame);
        for (uint32_t y = 0; y < height; ++y) {     /* OpenGL's rows go up */
            const uint32_t *in = frame + (size_t)(height - 1 - y) * width;
            uint32_t *out = turned + (size_t)y * width;

            for (uint32_t x = 0; x < width; ++x)
                out[x] = (in[x] & 0xff) << 16 | (in[x] & 0xff00) | (in[x] >> 16 & 0xff);
        }
        picture_take(card, &(struct picture_pixels){.rows = (const __u8 *)turned, .width = width, .height = height,
                                                    .stride = width * 4, .bpp = 32});
    } else {
        print("display: no memory for a picture of the screen\n");
    }
    free(frame);
    free(turned);
}
