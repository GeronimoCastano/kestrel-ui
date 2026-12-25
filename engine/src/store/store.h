/* What store.c asks of the store of the system. Only an app that uses kui.store links any of this. */
#ifndef KUI_STORE_H
#define KUI_STORE_H
#include "../internal.h"

/* The state of the store as JSON, from any thread. It replaces the state before it. */
void kui_store_tell(const char *json);

/* `products` holds one product on a line: o for one that is bought once, c for one that is used up and s for a
 * subscription, then a space and its id. False where the system has no store. */
bool kui_store_system_open(const char *products);
void kui_store_system_buy(const char *product);
void kui_store_system_finish(const char *purchase);
void kui_store_system_restore(void);

#endif
