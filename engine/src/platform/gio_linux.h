/* The parts of GIO that the engine uses for the session's message bus. It is opened at run time, so no app
 * gains a dependency. Its types stay opaque, and a boolean is an int. */
#ifndef KUI_GIO_LINUX_H
#define KUI_GIO_LINUX_H

#include <stdbool.h>

typedef struct GBus GBus;
typedef struct GVariant GVariant;
typedef void (*signal_fn)(GBus *, const char *, const char *, const char *, const char *, GVariant *, void *);

typedef struct {
    bool tried, ready;
    void *(*context_new)(void);
    void (*context_push)(void *);
    void (*context_pop)(void *);
    void (*context_unref)(void *);
    int (*context_iterate)(void *, int);
    void (*context_wakeup)(void *);
    GBus *(*bus)(int, void *, void *);
    GVariant *(*call)(GBus *, const char *, const char *, const char *, const char *, GVariant *, const void *, int, int,
                      void *, void *);
    unsigned (*subscribe)(GBus *, const char *, const char *, const char *, const char *, const char *, int, signal_fn,
                          void *, void (*)(void *));
    void (*unsubscribe)(GBus *, unsigned);
    GVariant *(*parsed)(const void *, const char *, const char *, const char **, void *);
    GVariant *(*make)(const char *, ...);
    void (*get)(GVariant *, const char *, ...);
    int (*lookup)(GVariant *, const char *, const char *, ...);
    void (*unref)(GVariant *);
    void (*object_unref)(void *);
    void *(*files)(const int *, int);
    GVariant *(*call_with_files)(GBus *, const char *, const char *, const char *, const char *, GVariant *, const void *,
                                 int, int, void *, void **, void *, void *);
} KuiGio;

extern KuiGio kui_gio;
/* False when this computer has no GIO. */
bool kui_gio_open(void);
#endif
