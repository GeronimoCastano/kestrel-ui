#ifndef KUI_DOM_H
#define KUI_DOM_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A small retained document tree with mutation, selectors and a CSSOM
 * cascade. It is the foundation for the live web runtime; it is not an HTML
 * parser and does not execute JavaScript. */
typedef struct KuiDom KuiDom;
typedef struct KuiDomNode KuiDomNode;

KuiDom *kui_dom_create(void);
void kui_dom_destroy(KuiDom *dom);

KuiDomNode *kui_dom_root(KuiDom *dom);
KuiDomNode *kui_dom_find_key(KuiDom *dom, const char *key);
/* Stable for the document lifetime, including while detached. Foreign nodes return -1. */
int kui_dom_node_index(KuiDom *dom, KuiDomNode *node);
KuiDomNode *kui_dom_element(KuiDom *dom, const char *tag);
KuiDomNode *kui_dom_text(KuiDom *dom, const char *text);
bool kui_dom_append(KuiDom *dom, KuiDomNode *parent, KuiDomNode *child);
bool kui_dom_insert_before(KuiDom *dom, KuiDomNode *parent, KuiDomNode *child,
                           KuiDomNode *reference);
bool kui_dom_remove(KuiDom *dom, KuiDomNode *child);
KuiDomNode *kui_dom_parent(KuiDomNode *node);
KuiDomNode *kui_dom_first_child(KuiDomNode *node);
KuiDomNode *kui_dom_next_sibling(KuiDomNode *node);
const char *kui_dom_tag(KuiDomNode *node);
bool kui_dom_is_text(KuiDomNode *node);
unsigned long long kui_dom_version(KuiDom *dom);

bool kui_dom_set_attribute(KuiDom *dom, KuiDomNode *node, const char *name, const char *value);
bool kui_dom_remove_attribute(KuiDom *dom, KuiDomNode *node, const char *name);
bool kui_dom_has_attribute(KuiDomNode *node, const char *name);
const char *kui_dom_attribute(KuiDomNode *node, const char *name);
int kui_dom_attribute_count(KuiDomNode *node);
const char *kui_dom_attribute_name(KuiDomNode *node, int index);
const char *kui_dom_attribute_value(KuiDomNode *node, int index);
bool kui_dom_set_state(KuiDom *dom, KuiDomNode *node, const char *state, bool on);
bool kui_dom_state(KuiDomNode *node, const char *state);
typedef void (*KuiDomMutationHook)(void *opaque, KuiDom *dom, KuiDomNode *target,
                                   int kind, const char *attribute,
                                   KuiDomNode *child, bool added);
void kui_dom_set_mutation_hook(KuiDom *dom, KuiDomMutationHook hook, void *opaque);
bool kui_dom_contains(KuiDomNode *root, KuiDomNode *node);
void kui_dom_clear_focus(KuiDom *dom, KuiDomNode *keep);
bool kui_dom_has_declaration(KuiDom *dom, KuiDomNode *node, const char *property);
bool kui_dom_class_contains(KuiDomNode *node, const char *name);
bool kui_dom_class_add(KuiDom *dom, KuiDomNode *node, const char *name);
bool kui_dom_class_remove(KuiDom *dom, KuiDomNode *node, const char *name);
bool kui_dom_class_toggle(KuiDom *dom, KuiDomNode *node, const char *name);
bool kui_dom_set_text(KuiDom *dom, KuiDomNode *node, const char *text);
const char *kui_dom_text_value(KuiDomNode *node);
size_t kui_dom_copy_text(KuiDomNode *node, char *buffer, size_t capacity);
size_t kui_dom_text_length(KuiDomNode *node);
bool kui_dom_append_text(KuiDom *dom, KuiDomNode *node, const char *utf8);
bool kui_dom_backspace(KuiDom *dom, KuiDomNode *node);

/* Supported selector subset: tag, .class, #id and compound forms such as
 * "button.primary#save". Descendant combinators are intentionally absent. */
int kui_dom_matches_selector(KuiDomNode *node, const char *selector, int *specificity);
KuiDomNode *kui_dom_query(KuiDom *dom, KuiDomNode *root, const char *selector);

bool kui_dom_add_rule(KuiDom *dom, const char *selector, const char *property,
                      const char *value);
/* Inline declarations participate in the cascade with the highest priority. */
bool kui_dom_set_inline(KuiDom *dom, KuiDomNode *node, const char *property,
                        const char *value);
const char *kui_dom_computed(KuiDom *dom, KuiDomNode *node, const char *property);

#ifdef __cplusplus
}
#endif

#endif
