/* SPDX-License-Identifier: GPL-2.0-only */
/* 68k: MiniGL (amiga/minigl, libmgl.a) on our Warp3D.library. Opens a
 * double-buffered 16-bit screen and draws, in four quarters: a flat quad, a
 * depth-tested pair, a texture, and a perspective quad that is clipped at
 * the edges of the view, with a back-facing one culled over it. Reads the
 * pixels back with glReadPixels and prints "mgl_test: PASS" or the failed
 * checks. With a number of seconds as its argument it shows the picture
 * that long. */
#include <stdio.h>
#include <stdlib.h>
#include <proto/dos.h>
#include <mgl/gl.h>

static int failures, checks;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok)
        failures++;
    printf("mgl_test: %s %s\n", ok ? "ok  " : "FAIL", what);
}

/* The pixel at GL window coordinates (x, y) is near rgb. */
static int pixel_is(int x, int y, unsigned int rgb, char *line)
{
    GLubyte p[4];
    int ok = 1;

    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    for (int i = 0; i < 3; ++i) {
        int want = (int)(rgb >> (16 - 8 * i) & 255), d = p[i] - want;

        if (d > 24 || d < -24)
            ok = 0;
    }
    sprintf(line, "(%d, %d) is %02x%02x%02x, wants %06x", x, y, p[0], p[1], p[2], rgb);
    return ok;
}

static void quad(float x0, float y0, float x1, float y1, float z)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex3f(x0, y0, z);
    glTexCoord2f(1, 0); glVertex3f(x1, y0, z);
    glTexCoord2f(1, 1); glVertex3f(x1, y1, z);
    glTexCoord2f(0, 1); glVertex3f(x0, y1, z);
    glEnd();
}

int main(int argc, char **argv)
{
    int hold = argc > 1 ? atoi(argv[1]) : 0;
    char line[96];
    void *context;
    GLuint name;
    static const GLubyte texels[16] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255};
    MGLLockInfo info;

    MGLInit();
    mglChooseNumberOfBuffers(2);
    mglChoosePixelDepth(16);
    mglLockMode(MGL_LOCK_SMART);
    context = mglCreateContext(0, 0, 640, 480);
    check("a context", context != 0);
    if (!context)
        goto end;
    printf("mgl_test: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

    glViewport(0, 0, 640, 480);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 640, 0, 480, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0, 0, 1, 1);
    glClearDepth(1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    /* bottom left: red */
    glColor3f(1, 0, 0);
    quad(0, 0, 320, 240, 0);
    check(line, pixel_is(20, 20, 0xff0000, line));
    check(line, pixel_is(600, 450, 0x0000ff, line));

    /* top left: green in front (eye z 0.5) of red drawn later (eye z -0.5) */
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glColor3f(0, 1, 0);
    quad(0, 240, 320, 480, 0.5f);
    glColor3f(1, 0, 0);
    quad(0, 240, 320, 480, -0.5f);
    check(line, pixel_is(160, 360, 0x00ff00, line));
    glDisable(GL_DEPTH_TEST);

    /* bottom right: a 2x2 texture, nearest */
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_2D, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_2D);
    glColor3f(1, 1, 1);
    quad(320, 0, 640, 240, 0);
    glDisable(GL_TEXTURE_2D);
    check(line, pixel_is(400, 60, 0xff0000, line));
    check(line, pixel_is(560, 60, 0x00ff00, line));
    check(line, pixel_is(400, 180, 0x0000ff, line));
    check(line, pixel_is(560, 180, 0xffff00, line));

    /* top right: perspective; the quad goes past the right and top edges
     * of the view, and a back-facing quad over it is culled */
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(60, 640.0 / 480.0, 1, 100);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glColor3f(1, 1, 0);
    quad(0.3f, 0.3f, 5, 5, -3);
    glEnable(GL_CULL_FACE);
    glColor3f(1, 0, 1);
    glBegin(GL_QUADS);  /* clockwise: the back */
    glVertex3f(0.3f, 0.3f, -2); glVertex3f(0.3f, 5, -2); glVertex3f(5, 5, -2); glVertex3f(5, 0.3f, -2);
    glEnd();
    glDisable(GL_CULL_FACE);
    check(line, pixel_is(480, 360, 0xffff00, line));
    check(line, pixel_is(636, 476, 0xffff00, line));
    /* a triangle through the near plane: clipped, not lost */
    glColor3f(0, 1, 1);
    glBegin(GL_TRIANGLES);
    glVertex3f(-0.2f, -0.2f, -3); glVertex3f(0.2f, -0.2f, -3); glVertex3f(0, 0.2f, 5);
    glEnd();
    check(line, pixel_is(320, 205, 0x00ffff, line));

    sprintf(line, "glGetError is %u", glGetError());
    check(line, glGetError() == GL_NO_ERROR);
    check("mglLockBack", mglLockBack(&info) && info.base_address && info.width == 640);
    mglUnlockDisplay();
    mglSwitchDisplay();
    if (hold)
        Delay(hold * 50);
    mglDeleteContext();
end:
    MGLTerm();
    printf("mgl_test: %d of %d checks failed\n", failures, checks);
    if (!failures)
        printf("mgl_test: PASS\n");
    return failures ? 10 : 0;
}
