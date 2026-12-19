/* Shared declarations for the generated ABI sources. Not part of the Kestrel ABI. */
#ifndef KESTREL_ABI_INTERNAL_H
#define KESTREL_ABI_INTERNAL_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kui/kui.h"
#include "kui/kui_dom.h"
#include "kui/kui_js.h"

enum { KKIMPL_FREE = 0, KKIMPL_DOM = 1, KKIMPL_DOM_NODE = 2, KKIMPL_JS = 3 };

double kkimpl_register(void *pointer, int kind, double owner);
void *kkimpl_lookup(double id, int kind);
void kkimpl_free(double id);
void kkimpl_release_owned(double owner);
void kkimpl_set_js_destroy(void (*destroy)(KuiJs *));
int64_t kkimpl_handle_in(double value);
double kkimpl_handle_out(int64_t value);
KuiNode kkimpl_node_in(double value);
double kkimpl_node_out(KuiNode node);
int kkimpl_int_in(double value);
uint32_t kkimpl_uint32_in(double value);

#endif /* KESTREL_ABI_INTERNAL_H */
