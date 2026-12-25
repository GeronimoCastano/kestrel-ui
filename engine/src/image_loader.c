/* Large pictures decode on a thread while the window goes on drawing: a photo of a phone takes 15 to
 * 100 ms, and a page of them would stand still for that long at each new row. Every frame asks again
 * for each picture that it shows, so a request that no frame repeats has scrolled away and is dropped. */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

#define KUI_LOADER_THREADS 2

typedef enum { JOB_WAITING, JOB_RUNNING, JOB_DONE } JobState;

typedef struct Job {
    struct Job *next;
    char *path, *asset;
    int target_width, target_height, side;
    JobState state;
    bool dropped; /* nobody wants the result of a running job any more */
    unsigned long long asked; /* the last frame that asked */
    unsigned char *pixels;
    int width, height;
} Job;

struct KuiImageLoader {
    KuiAppRec *app;
    SDL_Mutex *lock;
    SDL_Condition *work;
    SDL_Thread *threads[KUI_LOADER_THREADS];
    int thread_count;
    bool stopping;
    Job *jobs; /* in the order of the requests */
};

static void job_free(Job *job) {
    free(job->path);
    free(job->asset);
    free(job->pixels);
    free(job);
}

static void job_unlink(KuiImageLoader *loader, Job *job) {
    for (Job **link = &loader->jobs; *link != NULL; link = &(*link)->next) {
        if (*link != job) continue;
        *link = job->next;
        return;
    }
}

static int loader_main(void *data) {
    KuiImageLoader *loader = data;
    SDL_LockMutex(loader->lock);
    while (!loader->stopping) {
        Job *job = NULL;
        for (Job *each = loader->jobs; each != NULL; each = each->next) {
            if (each->state == JOB_WAITING && (job == NULL || each->asked > job->asked)) job = each;
        }
        if (job == NULL) {
            SDL_WaitCondition(loader->work, loader->lock);
            continue;
        }
        job->state = JOB_RUNNING;
        SDL_UnlockMutex(loader->lock);
        int width = 0, height = 0;
        unsigned char *pixels = kui_image_decode(job->asset, job->side, &width, &height);
        SDL_LockMutex(loader->lock);
        job->pixels = pixels;
        job->width = width;
        job->height = height;
        job->state = JOB_DONE;
        if (job->dropped) {
            job_unlink(loader, job);
            job_free(job);
        } else if (!loader->stopping) {
            kui_platform_wake(loader->app);
        }
    }
    SDL_UnlockMutex(loader->lock);
    return 0;
}

static KuiImageLoader *loader_start(KuiAppRec *app) {
    KuiImageLoader *loader = calloc(1, sizeof(*loader));
    if (loader == NULL) return NULL;
    loader->app = app;
    loader->lock = SDL_CreateMutex();
    loader->work = SDL_CreateCondition();
    while (loader->lock != NULL && loader->work != NULL && loader->thread_count < KUI_LOADER_THREADS) {
        SDL_Thread *thread = SDL_CreateThread(loader_main, "kui-pictures", loader);
        if (thread == NULL) break;
        loader->threads[loader->thread_count++] = thread;
    }
    app->image_loader = loader;
    if (loader->thread_count == 0) kui_image_loader_stop(app);
    return app->image_loader;
}

bool kui_image_loader_ask(KuiAppRec *app, const char *path, const char *asset, int target_width, int target_height,
                          int side, unsigned char **pixels, int *width, int *height) {
    *pixels = NULL;
    *width = *height = 0;
    KuiImageLoader *loader = app->image_loader != NULL ? app->image_loader : loader_start(app);
    if (loader == NULL) {
        *pixels = kui_image_decode(asset, side, width, height);
        return true;
    }
    bool ready = false;
    SDL_LockMutex(loader->lock);
    Job **link = &loader->jobs;
    while (*link != NULL && ((*link)->dropped || (*link)->target_width != target_width ||
                             (*link)->target_height != target_height || strcmp((*link)->path, path) != 0)) {
        link = &(*link)->next;
    }
    Job *job = *link;
    if (job == NULL) {
        job = calloc(1, sizeof(*job));
        if (job != NULL) {
            job->path = strdup(path);
            job->asset = strdup(asset);
            if (job->path == NULL || job->asset == NULL) {
                job_free(job);
                job = NULL;
            }
        }
        if (job != NULL) {
            job->target_width = target_width;
            job->target_height = target_height;
            job->side = side;
            job->asked = app->frame;
            *link = job;
            SDL_SignalCondition(loader->work);
        }
    } else if (job->state == JOB_DONE) {
        *pixels = job->pixels;
        *width = job->width;
        *height = job->height;
        job->pixels = NULL;
        *link = job->next;
        job_free(job);
        ready = true;
    } else {
        job->asked = app->frame;
    }
    SDL_UnlockMutex(loader->lock);
    return ready;
}

/* Drops the requests for `path`, or with NULL those that the last frames did not repeat. */
void kui_image_loader_drop(KuiAppRec *app, const char *path) {
    KuiImageLoader *loader = app->image_loader;
    if (loader == NULL) return;
    SDL_LockMutex(loader->lock);
    for (Job **link = &loader->jobs; *link != NULL; ) {
        Job *job = *link;
        bool unwanted = path != NULL ? strcmp(job->path, path) == 0 : job->asked + 2 < app->frame;
        if (unwanted && job->state != JOB_RUNNING) {
            *link = job->next;
            job_free(job);
            continue;
        }
        if (unwanted) job->dropped = true;
        link = &job->next;
    }
    SDL_UnlockMutex(loader->lock);
}

void kui_image_loader_stop(KuiAppRec *app) {
    KuiImageLoader *loader = app->image_loader;
    if (loader == NULL) return;
    app->image_loader = NULL;
    if (loader->lock != NULL) {
        SDL_LockMutex(loader->lock);
        loader->stopping = true;
        if (loader->work != NULL) SDL_BroadcastCondition(loader->work);
        SDL_UnlockMutex(loader->lock);
    }
    for (int i = 0; i < loader->thread_count; ++i) SDL_WaitThread(loader->threads[i], NULL);
    while (loader->jobs != NULL) {
        Job *job = loader->jobs;
        loader->jobs = job->next;
        job_free(job);
    }
    SDL_DestroyCondition(loader->work);
    SDL_DestroyMutex(loader->lock);
    free(loader);
}
