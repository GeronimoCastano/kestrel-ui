/* The software rasterizer (raster.c) draws quads as the GPU shader does: antialiased rounded
 * corners, gradient stops, blurred shadows and sampled images. */
#include "../src/internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define W 64
#define H 64

static int failures;
static unsigned char frame[W * H * 4];

static void clear(void) {
    for (int i = 0; i < W * H * 4; i += 4) {
        frame[i] = frame[i + 1] = frame[i + 2] = 0;
        frame[i + 3] = 255;
    }
}

static const unsigned char *at(int x, int y) { return frame + ((size_t)y * W + (size_t)x) * 4; }

static void expect(const char *what, int x, int y, int channel, int lo, int hi) {
    int value = at(x, y)[channel];
    if (value < lo || value > hi) {
        fprintf(stderr, "%s: pixel %d,%d channel %d is %d, expected %d..%d\n", what, x, y, channel, value, lo, hi);
        failures++;
    }
}

static KuiQuad quad(int kind, float x, float y, float w, float h) {
    KuiQuad q;
    memset(&q, 0, sizeof(q));
    q.kind = kind;
    q.x = x; q.y = y; q.w = w; q.h = h;
    q.clip[0] = 0; q.clip[1] = 0; q.clip[2] = W; q.clip[3] = H;
    q.u1 = 1.0f; q.v1 = 1.0f;
    q.color[0] = q.color[1] = q.color[2] = q.color[3] = 1.0f;
    return q;
}

int main(void) {
    KuiAppRec app;
    memset(&app, 0, sizeof(app));
    app.width = W;
    app.height = H;

    /* A white box with 16 px corners: the corner pixel stays black, the middle is white and the
     * arc's edge is partly covered. */
    clear();
    KuiQuad box = quad(0, 8, 8, 48, 48);
    for (int i = 0; i < 4; i++) box.radii[i] = 16.0f;
    kui_raster_quads(&app, frame, W, H, &box, 1);
    expect("corner outside the arc", 8, 8, 0, 0, 0);
    expect("box middle", 32, 32, 0, 255, 255);
    expect("straight edge", 32, 8, 0, 250, 255);
    /* 16 * (1 - 1/sqrt 2) = 4.7 px in along the diagonal is where the arc crosses it. */
    expect("arc edge is antialiased", 12, 12, 0, 40, 220);

    /* A horizontal gradient from red to blue: red at the left, an even mix in the middle. */
    clear();
    KuiQuad gradient = quad(1, 0, 0, 64, 64);
    gradient.color[0] = 1.0f; gradient.color[1] = 0.0f; gradient.color[2] = 0.0f;
    gradient.color2[0] = 0.0f; gradient.color2[1] = 0.0f; gradient.color2[2] = 1.0f; gradient.color2[3] = 1.0f;
    gradient.u1 = 0.0f; gradient.v1 = 0.0f; /* no middle stops */
    gradient.gradient[0] = 1.0f;
    kui_raster_quads(&app, frame, W, H, &gradient, 1);
    expect("gradient start", 0, 32, 0, 245, 255);
    expect("gradient middle red", 32, 32, 0, 120, 135);
    expect("gradient middle blue", 32, 32, 2, 120, 135);
    expect("gradient end", 63, 32, 2, 245, 255);

    /* A blurred shadow: the quad holds the blur's reach, so the box it blurs is inset by 1.5 times
     * the blur (14 px either side of centre here). Solid in the middle, half at the box's edge,
     * gone at the quad's edge. */
    clear();
    KuiQuad shadow = quad(3, 12, 12, 40, 40);
    shadow.softness = 4.0f;
    kui_raster_quads(&app, frame, W, H, &shadow, 1);
    expect("shadow centre", 32, 32, 0, 250, 255);
    expect("shadow at the box edge", 18, 32, 0, 90, 200);
    expect("shadow at the quad edge", 12, 32, 0, 0, 10);

    /* An image is sampled: a 2x1 image, red then green, fills the box half and half. */
    clear();
    unsigned char texels[8] = {255, 0, 0, 255, 0, 255, 0, 255};
    KuiSoftImage image = {2, 1, texels};
    KuiQuad picture = quad(5, 0, 0, 64, 64);
    picture.texture = (SDL_GPUTexture *)&image;
    kui_raster_quads(&app, frame, W, H, &picture, 1);
    expect("image left is red", 4, 32, 0, 250, 255);
    expect("image right is green", 60, 32, 1, 250, 255);

    /* The scissor clips: a full-frame box clipped to the left half leaves the right half black. */
    clear();
    KuiQuad clipped = quad(0, 0, 0, 64, 64);
    clipped.clip[2] = 32;
    kui_raster_quads(&app, frame, W, H, &clipped, 1);
    expect("inside the clip", 16, 16, 0, 255, 255);
    expect("outside the clip", 48, 16, 0, 0, 0);

    if (failures == 0) printf("raster_cpu: ok\n");
    return failures == 0 ? 0 : 1;
}
