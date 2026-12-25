/* What push.c asks of the push service of the system. */
#ifndef KUI_PUSH_H
#define KUI_PUSH_H
#include "../internal.h"

/* The new state, from any thread. `service` and `token` count for KUI_PUSH_ON, `why` for KUI_PUSH_FAILED. */
void kui_push_tell(int state, const char *service, const char *token, const char *why);

/* Both answer through kui_push_tell. Without `ask` the person sees no question, and nothing happens when they have
 * not allowed notifications. False where the system has no such service. */
bool kui_push_system_open(bool ask);
void kui_push_system_close(void);

#endif
