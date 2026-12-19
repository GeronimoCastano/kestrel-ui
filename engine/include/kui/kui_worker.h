#ifndef KUI_WORKER_H
#define KUI_WORKER_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*KuiWorkerFn)(void *user);
typedef struct KuiWorkerRec *KuiWorker;

KuiWorker kui_worker_start(KuiWorkerFn fn, void *user);
bool kui_worker_running(KuiWorker worker);
void kui_worker_join(KuiWorker worker);

#ifdef __cplusplus
}
#endif

#endif
