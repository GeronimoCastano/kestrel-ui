/* The pages of a phone, which slide. The app names its pages with kui_back_page. When a new one comes, the engine
 * keeps a picture of the page it covers, and the new one slides in over that. A swipe back moves it aside again.
 * Once it goes back, the page before is there again and drawn as ever, and a picture of the old one leaves. */
#include "../internal.h"

#include <math.h>
#include <string.h>

/* The spring that moves the pages of a UINavigationController, measured on iOS 27: it never swings past its end, and
 * closes 90% of the way in 180 ms. A finger that leaves hands its speed on to the same spring. */
#define KUI_SLIDE_RATE 0.0214
/* Nearer than this, in points, the page is there. */
#define KUI_SLIDE_NEAR 0.25
/* A new page takes time to build. Its first frame moves on by this much at most, and so skips nothing. */
#define KUI_SLIDE_FIRST_MS 17.0
/* The page below starts this part of the width to the side. */
#define KUI_SLIDE_BEHIND 0.25

static void end(KuiAppRec *app) {
    KuiSlide *slide = &app->slide;
    slide->phase = KUI_SLIDE_NONE;
    kui_picture_release(app, &slide->leaving);
    kui_gpu_release_picture(app, &slide->live);
}

static void drop_cover(KuiAppRec *app) {
    KuiSlide *slide = &app->slide;
    slide->depth--;
    kui_picture_release(app, &slide->below[slide->depth]);
}

/* Starts a page that nobody drags: a new one from the side, or the one that goes back to it. */
static void begin(KuiAppRec *app, int phase, double from) {
    KuiSlide *slide = &app->slide;
    slide->phase = phase;
    slide->answered = slide->pending = true;
    slide->way = slide->from = from;
    slide->speed = 0.0;
    slide->start = app->time_ms;
}

/* Follows the pages of the app: a name from before drops the pages above it, and a new one goes on top. */
void kui_back_page(KuiApp handle, const char *page, bool ready, double top, int level) {
    KuiAppRec *app = kui_internal_app(handle);
    if (app == NULL) return;
    KuiSlide *slide = &app->slide;
    app->back_ready = ready;
    /* Opening a sheet changes the level. The sheet moves by itself, and nothing else does. */
    bool still = level != slide->level || slide->phase == KUI_SLIDE_FOLLOWS || slide->phase == KUI_SLIDE_LEAVES;
    if (level != slide->level && slide->phase != KUI_SLIDE_NONE) end(app);
    slide->level = level;
    slide->top = fmax(top, 0.0);
    if (slide->width != app->width || slide->height != app->height) {
        /* A picture from before the phone turned fits no more. */
        kui_slide_forget(app);
        slide->width = app->width;
        slide->height = app->height;
    }
    uint64_t name = page == NULL || page[0] == '\0' ? 0 : kui_hash_bytes(1469598103934665603ULL, page, strlen(page));
    if (slide->phase == KUI_SLIDE_LEAVES && !slide->answered) {
        /* The app stays on the page, such as to ask about unsaved work. The page comes back in. */
        slide->answered = true;
        if (name != 0 && slide->depth > 0 && slide->names[slide->depth - 1] == name) {
            slide->phase = KUI_SLIDE_RETURNS;
            kui_picture_release(app, &slide->leaving);
        }
    }
    int at = name == 0 ? 0 : slide->depth;
    while (at > 0 && slide->names[at - 1] != name) at--;
    if (at == 0 && name != 0) {
        /* A page that was not there before. Without room the oldest picture goes. */
        at = slide->depth + 1;
        if (slide->depth == KUI_SLIDE_PAGES) {
            kui_picture_release(app, &slide->below[0]);
            memmove(slide->names, slide->names + 1, sizeof(slide->names) - sizeof(slide->names[0]));
            memmove(slide->below, slide->below + 1, sizeof(slide->below) - sizeof(slide->below[0]));
            slide->below[--slide->depth] = (KuiPicture){0};
            at--;
        }
        slide->names[slide->depth] = name;
        slide->below[slide->depth++] = app->finger_edge_back ? kui_picture_take(app) : (KuiPicture){0};
        if (!still && !app->reduced_motion && !kui_picture_empty(&slide->below[slide->depth - 1]))
            begin(app, KUI_SLIDE_RETURNS, app->width);
    } else if (at < slide->depth && !still && !app->reduced_motion && app->finger_edge_back) {
        kui_picture_release(app, &slide->leaving);
        slide->leaving = kui_picture_take(app);
        if (!kui_picture_empty(&slide->leaving)) begin(app, KUI_SLIDE_LEAVES, 0.0);
    }
    while (slide->depth > at) drop_cover(app);
    if (slide->phase == KUI_SLIDE_FOLLOWS && slide->depth == 0) end(app);
}

/* The finger is `way` points from where it began, toward the inside. */
void kui_slide_follow(KuiAppRec *app, double way) {
    KuiSlide *slide = &app->slide;
    /* A page without a picture below it, such as one without a name, stays where it is. */
    if (slide->depth == 0 || kui_picture_empty(&slide->below[slide->depth - 1])) return;
    if (slide->phase != KUI_SLIDE_FOLLOWS) kui_picture_release(app, &slide->leaving);
    slide->phase = KUI_SLIDE_FOLLOWS;
    slide->way = fmin(fmax(way, 0.0), app->width);
}

/* The finger lets go at `speed` points a millisecond toward the inside, and the page leaves or comes back in. */
void kui_slide_release(KuiAppRec *app, bool goes, double speed) {
    KuiSlide *slide = &app->slide;
    if (slide->phase != KUI_SLIDE_FOLLOWS) return;
    slide->phase = goes ? KUI_SLIDE_LEAVES : KUI_SLIDE_RETURNS;
    slide->answered = false;
    slide->pending = true;
    slide->from = slide->way;
    slide->speed = speed;
    slide->start = app->time_ms;
    if (goes) slide->leaving = kui_picture_take(app);
    if (goes && kui_picture_empty(&slide->leaving)) end(app);
}

/* Moves the page for a frame drawn at the app's time. */
void kui_slide_step(KuiAppRec *app) {
    KuiSlide *slide = &app->slide;
    if (slide->phase != KUI_SLIDE_LEAVES && slide->phase != KUI_SLIDE_RETURNS) return;
    if (slide->pending) {
        slide->pending = false;
        slide->start = fmax(slide->start, app->time_ms - KUI_SLIDE_FIRST_MS);
    }
    double to = slide->phase == KUI_SLIDE_LEAVES ? app->width : 0.0, t = fmax(0.0, app->time_ms - slide->start);
    double away = slide->from - to, gone = exp(-KUI_SLIDE_RATE * t);
    double off = (away + (slide->speed + KUI_SLIDE_RATE * away) * t) * gone;
    /* A fast finger would carry the page past its end, where it stops. */
    bool there = app->reduced_motion || fabs(off) < KUI_SLIDE_NEAR || off * away <= 0.0;
    slide->way = there ? to : fmin(fmax(to + off, 0.0), app->width);
    if (there) end(app);
}

KuiSlidePlace kui_slide_place(const KuiAppRec *app) {
    double side = app->mirrored ? -1.0 : 1.0, left = app->width > 0 ? 1.0 - app->slide.way / app->width : 0.0;
    return (KuiSlidePlace){.upper = side * app->slide.way, .lower = -side * KUI_SLIDE_BEHIND * app->width * left,
                           .left = left, .leaves = app->slide.phase == KUI_SLIDE_LEAVES};
}

/* The last frame as a picture, or an empty one when there is none. */
KuiPicture kui_picture_take(KuiAppRec *app) {
    KuiPicture picture = {0};
    if (!app->software) {
        picture.gpu = kui_gpu_take_picture(app);
        return picture;
    }
    float width = 0.0f, height = 0.0f;
    if (app->renderer == NULL || app->soft_frame == NULL || app->soft_pixels == NULL ||
        !SDL_GetTextureSize(app->soft_frame, &width, &height)) return picture;
    if (app->soft_pixels_size != (size_t)width * (size_t)height * 4) return picture;
    picture.soft = SDL_CreateTexture(app->renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, (int)width, (int)height);
    if (picture.soft == NULL) return picture;
    SDL_SetTextureBlendMode(picture.soft, SDL_BLENDMODE_NONE);
    SDL_UpdateTexture(picture.soft, NULL, app->soft_pixels, (int)width * 4);
    return picture;
}

void kui_picture_release(KuiAppRec *app, KuiPicture *picture) {
    kui_gpu_release_picture(app, &picture->gpu);
    if (picture->soft != NULL && app->renderer != NULL) SDL_DestroyTexture(picture->soft);
    picture->soft = NULL;
}

/* Lets all pictures go, such as before the window closes. The names of the pages stay. */
void kui_slide_forget(KuiAppRec *app) {
    for (int i = 0; i < app->slide.depth; i++) kui_picture_release(app, &app->slide.below[i]);
    end(app);
}
