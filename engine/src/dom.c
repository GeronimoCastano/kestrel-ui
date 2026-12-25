#include "kui/kui_dom.h"
#include <SDL3/SDL_stdinc.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KUI_DOM_MAX_NODES 4096
#define KUI_DOM_KEY_SLOTS (2 * KUI_DOM_MAX_NODES)
#define KUI_DOM_BLOCK_NODES 16
#define KUI_DOM_MAX_ATTRS 16
#define KUI_DOM_MAX_RULES 256
#define KUI_DOM_MAX_DECLS 8
#define KUI_DOM_NAME 64
#define KUI_DOM_VALUE 192

typedef struct KuiDomAttr {
    char name[KUI_DOM_NAME];
    char value[KUI_DOM_VALUE];
} KuiDomAttr;

typedef struct KuiDomDecl {
    char property[KUI_DOM_NAME];
    char value[KUI_DOM_VALUE];
} KuiDomDecl;

typedef struct KuiDomRule {
    char selector[KUI_DOM_NAME * 2];
    KuiDomDecl decls[KUI_DOM_MAX_DECLS];
    int decl_count;
    int specificity;
} KuiDomRule;

struct KuiDomNode {
    KuiDom *owner;
    int index;
    bool is_text;
    char tag[KUI_DOM_NAME];
    char *text; /* a text node's own, or NULL when empty */
    KuiDomAttr attrs[KUI_DOM_MAX_ATTRS];
    int attr_count;
    KuiDomDecl inline_decls[KUI_DOM_MAX_DECLS];
    int inline_count;
    bool hovered;
    bool focused;
    bool active;
    KuiDomNode *parent;
    KuiDomNode *first_child;
    KuiDomNode *last_child;
    KuiDomNode *next_sibling;
};

struct KuiDom {
    KuiDomNode *blocks[KUI_DOM_MAX_NODES / KUI_DOM_BLOCK_NODES];
    int node_count;
    uint16_t *key_slots;
    bool keys_dirty;
    KuiDomRule rules[KUI_DOM_MAX_RULES];
    int rule_count;
    unsigned long long version;
    char computed[KUI_DOM_VALUE];
    KuiDomMutationHook mutation_hook;
    void *mutation_opaque;
};

static bool matches_compound(KuiDomNode *node, const char *selector, int *score);
static KuiDomNode *previous_element(KuiDomNode *node);
static KuiDomNode *next_element(KuiDomNode *node);

static void touch(KuiDom *dom) {
    dom->version++;
}

static bool text_replace(KuiDomNode *node, const char *text) {
    char *kept = NULL;
    if (text != NULL && text[0] != '\0') {
        size_t size = strlen(text) + 1;
        kept = malloc(size);
        if (kept == NULL) return false;
        memcpy(kept, text, size);
    }
    free(node->text);
    node->text = kept;
    return true;
}

static KuiDomNode *alloc_node(KuiDom *dom) {
    if (dom == NULL || dom->node_count >= KUI_DOM_MAX_NODES) return NULL;
    int block = dom->node_count / KUI_DOM_BLOCK_NODES;
    int slot = dom->node_count % KUI_DOM_BLOCK_NODES;
    if (slot == 0) {
        dom->blocks[block] = calloc(KUI_DOM_BLOCK_NODES, sizeof(KuiDomNode));
        if (dom->blocks[block] == NULL) return NULL;
    }
    KuiDomNode *node = &dom->blocks[block][slot];
    node->owner = dom;
    node->index = dom->node_count++;
    return node;
}

KuiDom *kui_dom_create(void) {
    KuiDom *dom = calloc(1, sizeof(*dom));
    if (dom != NULL) dom->version = 1;
    return dom;
}

void kui_dom_destroy(KuiDom *dom) {
    if (dom == NULL) return;
    for (int i = 0; i < dom->node_count; i++) free(dom->blocks[i / KUI_DOM_BLOCK_NODES][i % KUI_DOM_BLOCK_NODES].text);
    for (int i = 0; i * KUI_DOM_BLOCK_NODES < dom->node_count; i++) free(dom->blocks[i]);
    free(dom->key_slots);
    free(dom);
}

KuiDomNode *kui_dom_root(KuiDom *dom) {
    return dom != NULL && dom->node_count > 0 ? dom->blocks[0] : NULL;
}

static KuiDomNode *next_in_document(KuiDomNode *node) {
    if (node->first_child != NULL) return node->first_child;
    while (node != NULL && node->index != 0 && node->next_sibling == NULL) node = node->parent;
    return node != NULL && node->index != 0 ? node->next_sibling : NULL;
}

static uint32_t key_slot(const char *key) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char *p = (const unsigned char *)key; *p; p++)
        hash = (hash ^ *p) * UINT32_C(16777619);
    return hash & (KUI_DOM_KEY_SLOTS - 1);
}

static uint16_t *find_key_slot(KuiDom *dom, const char *key) {
    uint32_t slot = key_slot(key);
    while (dom->key_slots[slot] != 0) {
        int i = dom->key_slots[slot] - 1;
        KuiDomNode *node = &dom->blocks[i / KUI_DOM_BLOCK_NODES][i % KUI_DOM_BLOCK_NODES];
        if (strcmp(kui_dom_attribute(node, "data-kui-key"), key) == 0) break;
        slot = (slot + 1) & (KUI_DOM_KEY_SLOTS - 1);
    }
    return &dom->key_slots[slot];
}

KuiDomNode *kui_dom_find_key(KuiDom *dom, const char *key) {
    if (dom == NULL || key == NULL || key[0] == '\0') return NULL;
    if (dom->key_slots == NULL) {
        dom->key_slots = calloc(KUI_DOM_KEY_SLOTS, sizeof(*dom->key_slots));
        dom->keys_dirty = true;
    }
    if (dom->key_slots == NULL) {
        for (KuiDomNode *it = kui_dom_root(dom); it != NULL; it = next_in_document(it))
            if (strcmp(kui_dom_attribute(it, "data-kui-key"), key) == 0) return it;
        return NULL;
    }
    if (dom->keys_dirty) {
        memset(dom->key_slots, 0, KUI_DOM_KEY_SLOTS * sizeof(*dom->key_slots));
        for (KuiDomNode *it = kui_dom_root(dom); it != NULL; it = next_in_document(it)) {
            const char *own_key = kui_dom_attribute(it, "data-kui-key");
            if (own_key[0] == '\0') continue;
            uint16_t *slot = find_key_slot(dom, own_key);
            if (*slot == 0) *slot = (uint16_t)(it->index + 1);
        }
        dom->keys_dirty = false;
    }
    int i = *find_key_slot(dom, key) - 1;
    return i < 0 ? NULL : &dom->blocks[i / KUI_DOM_BLOCK_NODES][i % KUI_DOM_BLOCK_NODES];
}

int kui_dom_node_index(KuiDom *dom, KuiDomNode *node) {
    return node && node->owner == dom ? node->index : -1;
}

KuiDomNode *kui_dom_element(KuiDom *dom, const char *tag) {
    KuiDomNode *node = alloc_node(dom);
    if (node == NULL) return NULL;
    strncpy(node->tag, tag != NULL ? tag : "div", sizeof(node->tag) - 1);
    return node;
}

KuiDomNode *kui_dom_text(KuiDom *dom, const char *text) {
    KuiDomNode *node = alloc_node(dom);
    if (node == NULL) return NULL;
    node->is_text = true;
    return text_replace(node, text) ? node : NULL;
}

static void detach(KuiDomNode *child) {
    KuiDomNode *parent = child->parent;
    if (parent == NULL) return;
    KuiDomNode *previous = NULL;
    for (KuiDomNode *it = parent->first_child; it != NULL; it = it->next_sibling) {
        if (it == child) {
            if (previous != NULL) previous->next_sibling = it->next_sibling;
            else parent->first_child = it->next_sibling;
            if (parent->last_child == it) parent->last_child = previous;
            it->parent = NULL;
            it->next_sibling = NULL;
            return;
        }
        previous = it;
    }
}

void kui_dom_set_mutation_hook(KuiDom *dom, KuiDomMutationHook hook, void *opaque) {
    if (dom == NULL) return;
    dom->mutation_hook = hook;
    dom->mutation_opaque = opaque;
}

bool kui_dom_contains(KuiDomNode *root, KuiDomNode *node) {
    for (KuiDomNode *it = node; it != NULL; it = it->parent)
        if (it == root) return true;
    return false;
}

static void notify_mutation(KuiDom *dom, KuiDomNode *target, int kind,
                            const char *attribute, KuiDomNode *child, bool added) {
    if (dom != NULL && dom->mutation_hook != NULL && target != NULL)
        dom->mutation_hook(dom->mutation_opaque, dom, target, kind, attribute, child, added);
}

bool kui_dom_append(KuiDom *dom, KuiDomNode *parent, KuiDomNode *child) {
    return kui_dom_insert_before(dom, parent, child, NULL);
}

bool kui_dom_insert_before(KuiDom *dom, KuiDomNode *parent, KuiDomNode *child,
                           KuiDomNode *reference) {
    if (!dom || !parent || !child || parent->owner != dom || child->owner != dom ||
        parent->is_text || (reference && reference->parent != parent)) return false;
    /* Validate before detaching, including for a detached subtree root. */
    for (KuiDomNode *it = parent; it; it = it->parent)
        if (it == child) return false;
    if (child->parent == parent && (child == reference || child->next_sibling == reference))
        return true;
    KuiDomNode *old_parent = child->parent;
    detach(child);
    if (reference) {
        KuiDomNode **link = &parent->first_child;
        while (*link != reference) link = &(*link)->next_sibling;
        *link = child;
    } else {
        if (parent->last_child) parent->last_child->next_sibling = child;
        else parent->first_child = child;
        parent->last_child = child;
    }
    child->next_sibling = reference;
    child->parent = parent;
    if (!child->is_text) dom->keys_dirty = true;
    touch(dom);
    if (old_parent != NULL) notify_mutation(dom, old_parent, 0, NULL, child, false);
    notify_mutation(dom, parent, 0, NULL, child, true);
    return true;
}

bool kui_dom_remove(KuiDom *dom, KuiDomNode *child) {
    if (dom == NULL || child == NULL || child->owner != dom || child->parent == NULL) return false;
    KuiDomNode *parent = child->parent;
    detach(child);
    if (!child->is_text) dom->keys_dirty = true;
    touch(dom);
    notify_mutation(dom, parent, 0, NULL, child, false);
    return true;
}

KuiDomNode *kui_dom_parent(KuiDomNode *node) { return node != NULL ? node->parent : NULL; }
KuiDomNode *kui_dom_first_child(KuiDomNode *node) { return node != NULL ? node->first_child : NULL; }
KuiDomNode *kui_dom_next_sibling(KuiDomNode *node) { return node != NULL ? node->next_sibling : NULL; }
const char *kui_dom_tag(KuiDomNode *node) { return node != NULL ? node->tag : ""; }
bool kui_dom_is_text(KuiDomNode *node) { return node != NULL && node->is_text; }
unsigned long long kui_dom_version(KuiDom *dom) { return dom != NULL ? dom->version : 0; }

static KuiDomAttr *find_attr(KuiDomNode *node, const char *name) {
    if (node == NULL || name == NULL) return NULL;
    for (int i = 0; i < node->attr_count; i++) {
        if (strcmp(node->attrs[i].name, name) == 0) return &node->attrs[i];
    }
    return NULL;
}

bool kui_dom_state(KuiDomNode *node, const char *state) {
    if (node == NULL || state == NULL) return false;
    if (strcmp(state, "hover") == 0) return node->hovered;
    if (strcmp(state, "focus") == 0) return node->focused;
    if (strcmp(state, "active") == 0) return node->active;
    return false;
}

static void clear_focus_walk(KuiDomNode *node, KuiDomNode *keep) {
    if (node == NULL) return;
    if (node->focused && node != keep) node->focused = false;
    for (KuiDomNode *child = kui_dom_first_child(node); child != NULL;
         child = kui_dom_next_sibling(child)) {
        clear_focus_walk(child, keep);
    }
}

void kui_dom_clear_focus(KuiDom *dom, KuiDomNode *keep) {
    clear_focus_walk(kui_dom_root(dom), keep);
    if (keep != NULL) keep->focused = true;
}

bool kui_dom_set_state(KuiDom *dom, KuiDomNode *node, const char *state, bool on) {
    if (dom == NULL || node == NULL || state == NULL) return false;
    if (strcmp(state, "hover") == 0) node->hovered = on;
    else if (strcmp(state, "focus") == 0) node->focused = on;
    else if (strcmp(state, "active") == 0) node->active = on;
    else return false;
    touch(dom);
    return true;
}

bool kui_dom_has_declaration(KuiDom *dom, KuiDomNode *node, const char *property) {
    if (dom == NULL || node == NULL || property == NULL) return false;
    for (int d = 0; d < node->inline_count; d++) {
        if (strcmp(node->inline_decls[d].property, property) == 0 && node->inline_decls[d].value[0] != '\0')
            return true;
    }
    for (int r = 0; r < dom->rule_count; r++) {
        KuiDomRule *rule = &dom->rules[r];
        int specificity = 0;
        if (!kui_dom_matches_selector(node, rule->selector, &specificity)) continue;
        for (int d = 0; d < rule->decl_count; d++)
            if (strcmp(rule->decls[d].property, property) == 0) return true;
    }
    return false;
}

bool kui_dom_set_attribute(KuiDom *dom, KuiDomNode *node, const char *name, const char *value) {
    if (dom == NULL || node == NULL || node->owner != dom || name == NULL || node->is_text) return false;
    KuiDomAttr *attr = find_attr(node, name);
    if (attr == NULL) {
        if (node->attr_count >= KUI_DOM_MAX_ATTRS) return false;
        attr = &node->attrs[node->attr_count++];
        strncpy(attr->name, name, sizeof(attr->name) - 1);
    }
    strncpy(attr->value, value != NULL ? value : "", sizeof(attr->value) - 1);
    if (strcmp(name, "data-kui-key") == 0) dom->keys_dirty = true;
    touch(dom);
    notify_mutation(dom, node, 1, name, NULL, false);
    return true;
}

bool kui_dom_remove_attribute(KuiDom *dom, KuiDomNode *node, const char *name) {
    if (dom == NULL || node == NULL || node->owner != dom) return false;
    KuiDomAttr *attr = find_attr(node, name);
    if (attr == NULL) return false;
    int tail = --node->attr_count - (int)(attr - node->attrs);
    memmove(attr, attr + 1, (size_t)tail * sizeof(*attr));
    memset(&node->attrs[node->attr_count], 0, sizeof(*attr));
    if (strcmp(name, "data-kui-key") == 0) dom->keys_dirty = true;
    touch(dom);
    notify_mutation(dom, node, 1, name, NULL, false);
    return true;
}

bool kui_dom_has_attribute(KuiDomNode *node, const char *name) {
    return find_attr(node, name) != NULL;
}

const char *kui_dom_attribute(KuiDomNode *node, const char *name) {
    KuiDomAttr *attr = find_attr(node, name);
    return attr != NULL ? attr->value : "";
}

int kui_dom_attribute_count(KuiDomNode *node) {
    return node != NULL ? node->attr_count : 0;
}

const char *kui_dom_attribute_name(KuiDomNode *node, int index) {
    return node != NULL && index >= 0 && index < node->attr_count ? node->attrs[index].name : "";
}

const char *kui_dom_attribute_value(KuiDomNode *node, int index) {
    return node != NULL && index >= 0 && index < node->attr_count ? node->attrs[index].value : "";
}

static bool classes_has(const char *classes, const char *name) {
    if (classes == NULL || name == NULL || classes[0] == '\0') return false;
    size_t length = strlen(name);
    const char *cursor = classes;
    while (*cursor != '\0') {
        while (*cursor == ' ') cursor++;
        const char *end = cursor;
        while (*end != '\0' && *end != ' ') end++;
        if ((size_t)(end - cursor) == length && strncmp(cursor, name, length) == 0) return true;
        cursor = end;
    }
    return false;
}

bool kui_dom_class_contains(KuiDomNode *node, const char *name) {
    return classes_has(kui_dom_attribute(node, "class"), name);
}

static bool write_classes(KuiDom *dom, KuiDomNode *node, char *buffer, size_t cap) {
    (void)cap;
    KuiDomAttr *attr = find_attr(node, "class");
    if (attr == NULL) return kui_dom_set_attribute(dom, node, "class", buffer);
    strncpy(attr->value, buffer, sizeof(attr->value) - 1);
    touch(dom);
    return true;
}

bool kui_dom_class_add(KuiDom *dom, KuiDomNode *node, const char *name) {
    if (dom == NULL || node == NULL || name == NULL || name[0] == '\0' ||
        kui_dom_class_contains(node, name)) return false;
    char buffer[KUI_DOM_VALUE];
    const char *current = kui_dom_attribute(node, "class");
    if (current[0] != '\0') snprintf(buffer, sizeof(buffer), "%s %s", current, name);
    else snprintf(buffer, sizeof(buffer), "%s", name);
    return write_classes(dom, node, buffer, sizeof(buffer));
}

bool kui_dom_class_remove(KuiDom *dom, KuiDomNode *node, const char *name) {
    if (dom == NULL || node == NULL || name == NULL || !kui_dom_class_contains(node, name)) return false;
    char buffer[KUI_DOM_VALUE] = "";
    size_t used = 0;
    const char *cursor = kui_dom_attribute(node, "class");
    while (*cursor != '\0') {
        while (*cursor == ' ') cursor++;
        const char *end = cursor;
        while (*end != '\0' && *end != ' ') end++;
        size_t length = (size_t)(end - cursor);
        if (length != 0 && (length != strlen(name) || strncmp(cursor, name, length) != 0)) {
            if (used != 0) buffer[used++] = ' ';
            if (used + length >= sizeof(buffer)) break;
            memcpy(buffer + used, cursor, length);
            used += length;
        }
        cursor = end;
    }
    buffer[used] = '\0';
    return write_classes(dom, node, buffer, sizeof(buffer));
}

bool kui_dom_class_toggle(KuiDom *dom, KuiDomNode *node, const char *name) {
    if (kui_dom_class_contains(node, name)) {
        kui_dom_class_remove(dom, node, name);
        return false;
    }
    kui_dom_class_add(dom, node, name);
    return true;
}

bool kui_dom_set_text(KuiDom *dom, KuiDomNode *node, const char *text) {
    if (dom == NULL || node == NULL || node->owner != dom) return false;
    if (node->is_text) {
        if (!text_replace(node, text)) return false;
        touch(dom);
        notify_mutation(dom, node, 2, NULL, NULL, false);
        return true;
    }
    KuiDomNode *replacement = NULL;
    if (text && *text) {
        replacement = kui_dom_text(dom, text);
        if (!replacement) return false;
        replacement->parent = node;
    }
    for (KuiDomNode *child = node->first_child; child;) {
        KuiDomNode *next = child->next_sibling;
        if (!child->is_text) dom->keys_dirty = true;
        child->parent = child->next_sibling = NULL;
        child = next;
    }
    node->first_child = node->last_child = replacement;
    touch(dom);
    notify_mutation(dom, node, 0, NULL, NULL, false);
    return true;
}

const char *kui_dom_text_value(KuiDomNode *node) {
    return node != NULL && node->text != NULL ? node->text : "";
}

size_t kui_dom_copy_text(KuiDomNode *node, char *buffer, size_t capacity) {
    if (buffer == NULL || capacity == 0) return 0;
    buffer[0] = '\0';
    if (node == NULL) return 0;
    size_t used = 0;
    if (node->is_text) {
        const char *text = kui_dom_text_value(node);
        size_t length = strlen(text);
        if (length >= capacity) {
            length = capacity - 1;
            while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) length--;
        }
        memcpy(buffer, text, length);
        buffer[length] = '\0';
        return length;
    }
    for (KuiDomNode *it = node; it != NULL && used + 1 < capacity; it = NULL) {
        for (KuiDomNode *child = it->first_child; child != NULL && used + 1 < capacity; child = child->next_sibling) {
            used += kui_dom_copy_text(child, buffer + used, capacity - used);
        }
    }
    return used;
}

static bool inheritable(const char *property) {
    static const char *const names[] = {
        "color", "font-size", "font-family", "font-weight", "font-style",
        "line-height", "letter-spacing", "text-align", "visibility", "cursor",
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strcmp(property, names[i]) == 0) return true;
    }
    return false;
}

static bool computed_into(KuiDom *dom, KuiDomNode *node, const char *property,
                          char *out, size_t capacity, int depth) {
    out[0] = '\0';
    if (dom == NULL || node == NULL || property == NULL || depth > 32) return false;
    int best = -1;
    for (int r = 0; r < dom->rule_count; r++) {
        KuiDomRule *rule = &dom->rules[r];
        int specificity = 0;
        if (!kui_dom_matches_selector(node, rule->selector, &specificity)) continue;
        for (int d = 0; d < rule->decl_count; d++) {
            if (strcmp(rule->decls[d].property, property) != 0) continue;
            int score = specificity * 1000 + r;
            if (score >= best) {
                best = score;
                strncpy(out, rule->decls[d].value, capacity - 1);
                out[capacity - 1] = '\0';
            }
        }
    }
    for (int d = 0; d < node->inline_count; d++) {
        if (strcmp(node->inline_decls[d].property, property) == 0) {
            strncpy(out, node->inline_decls[d].value, capacity - 1);
            out[capacity - 1] = '\0';
        }
    }
    if (out[0] == '\0' && inheritable(property)) {
        char parent_value[KUI_DOM_VALUE];
        KuiDomNode *parent = node->parent;
        if (parent != NULL && computed_into(dom, parent, property, parent_value,
                                            sizeof(parent_value), depth + 1)) {
            strncpy(out, parent_value, capacity - 1);
            out[capacity - 1] = '\0';
        }
    }
    return out[0] != '\0';
}

size_t kui_dom_text_length(KuiDomNode *node) {
    if (node == NULL) return 0;
    if (node->is_text) return strlen(kui_dom_text_value(node));
    size_t length = 0;
    for (KuiDomNode *child = node->first_child; child != NULL; child = child->next_sibling)
        length += kui_dom_text_length(child);
    return length;
}

static const char *text_after(KuiDomNode *node, const char *text) {
    if (node->is_text) {
        size_t length = strlen(kui_dom_text_value(node));
        return strncmp(kui_dom_text_value(node), text, length) == 0 ? text + length : NULL;
    }
    for (KuiDomNode *child = node->first_child; child != NULL && text != NULL; child = child->next_sibling)
        text = text_after(child, text);
    return text;
}

bool kui_dom_text_equals(KuiDomNode *node, const char *text) {
    const char *rest = node != NULL ? text_after(node, text) : text;
    return rest != NULL && rest[0] == '\0';
}

bool kui_dom_append_text(KuiDom *dom, KuiDomNode *node, const char *utf8) {
    if (dom == NULL || node == NULL || utf8 == NULL || node->is_text) return false;
    KuiDomNode *last = node->last_child;
    if (last == NULL || !last->is_text) {
        KuiDomNode *text = kui_dom_text(dom, "");
        if (text == NULL || !kui_dom_append(dom, node, text)) return false;
        last = text;
    }
    size_t used = strlen(kui_dom_text_value(last));
    size_t add = strlen(utf8);
    char *grown = realloc(last->text, used + add + 1);
    if (grown == NULL) return false;
    memcpy(grown + used, utf8, add + 1);
    last->text = grown;
    touch(dom);
    return add > 0;
}

bool kui_dom_backspace(KuiDom *dom, KuiDomNode *node) {
    if (dom == NULL || node == NULL || node->is_text) return false;
    KuiDomNode *last = node->last_child;
    if (last == NULL || !last->is_text || kui_dom_text_value(last)[0] == '\0') return false;
    size_t length = strlen(last->text);
    while (length > 0 && ((unsigned char)last->text[length - 1] & 0xC0) == 0x80) length--;
    if (length > 0) length--;
    last->text[length] = '\0';
    touch(dom);
    return true;
}

const char *kui_dom_computed(KuiDom *dom, KuiDomNode *node, const char *property) {
    if (dom == NULL || node == NULL || property == NULL) return "";
    computed_into(dom, node, property, dom->computed, sizeof(dom->computed), 0);
    return dom->computed;
}

static bool matches_compound(KuiDomNode *node, const char *selector, int *score) {
    if (node == NULL || node->is_text || selector == NULL) return false;
    const char *cursor = selector;
    while (*cursor != '\0') {
        if (*cursor == '*') { cursor++; continue; }
        if (*cursor == '#') {
            const char *start = ++cursor;
            while (*cursor != '\0' && *cursor != '.' && *cursor != '#' && *cursor != ':') cursor++;
            size_t length = (size_t)(cursor - start);
            const char *id = kui_dom_attribute(node, "id");
            if (strlen(id) != length || strncmp(id, start, length) != 0) return false;
            *score += 100;
        } else if (*cursor == '.') {
            const char *start = ++cursor;
            while (*cursor != '\0' && *cursor != '.' && *cursor != '#' && *cursor != ':') cursor++;
            char name[KUI_DOM_NAME];
            size_t length = (size_t)(cursor - start);
            if (length >= sizeof(name)) return false;
            memcpy(name, start, length); name[length] = '\0';
            if (!kui_dom_class_contains(node, name)) return false;
            *score += 10;
        } else if (*cursor == ':') {
            if (cursor[1] == ':') return false;
            const char *start = ++cursor;
            while (isalpha((unsigned char)*cursor) || *cursor == '-') cursor++;
            size_t length = (size_t)(cursor - start);
            if (length == 5 && strncmp(start, "hover", 5) == 0) { if (!node->hovered) return false; }
            else if (length == 5 && strncmp(start, "focus", 5) == 0) { if (!node->focused) return false; }
            else if (length == 6 && strncmp(start, "active", 6) == 0) { if (!node->active) return false; }
            else if (length == 13 && strncmp(start, "focus-visible", 13) == 0) { if (!node->focused) return false; }
            else if (length == 11 && strncmp(start, "first-child", 11) == 0) { if (previous_element(node) != NULL) return false; }
            else if (length == 10 && strncmp(start, "last-child", 10) == 0) { if (next_element(node) != NULL) return false; }
            else if (length == 7 && strncmp(start, "checked", 7) == 0) {
                const char *checked = kui_dom_attribute(node, "checked");
                if (checked[0] == '\0') return false;
            } else if (length == 8 && strncmp(start, "disabled", 8) == 0) {
                if (kui_dom_attribute(node, "disabled")[0] == '\0') return false;
            } else if (length == 5 && strncmp(start, "empty", 5) == 0) {
                if (kui_dom_first_child(node) != NULL) return false;
            } else if (length == 11 && strncmp(start, "nth-of-type", 11) == 0 && *cursor == '(') {
                cursor++;
                int wanted = 0;
                while (*cursor >= '0' && *cursor <= '9') wanted = wanted * 10 + (*cursor++ - '0');
                while (*cursor != '\0' && *cursor != ')') cursor++;
                if (*cursor == ')') cursor++;
                int position = 1;
                for (KuiDomNode *it = previous_element(node); it != NULL; it = previous_element(it)) {
                    if (strcmp(it->tag, node->tag) == 0) position++;
                }
                if (wanted <= 0 || position != wanted) return false;
            } else if (length == 3 && strncmp(start, "not", 3) == 0 && *cursor == '(') {
                cursor++;
                const char *inner_start = cursor;
                while (*cursor != '\0' && *cursor != ')') cursor++;
                char inner[KUI_DOM_NAME];
                size_t inner_length = (size_t)(cursor - inner_start);
                if (inner_length == 0 || inner_length >= sizeof(inner)) return false;
                memcpy(inner, inner_start, inner_length); inner[inner_length] = '\0';
                if (*cursor == ')') cursor++;
                int ignored = 0;
                if (matches_compound(node, inner, &ignored)) return false;
            } else if (length == 9 && strncmp(start, "nth-child", 9) == 0 && *cursor == '(') {
                cursor++;
                int wanted = 0;
                while (*cursor >= '0' && *cursor <= '9') wanted = wanted * 10 + (*cursor++ - '0');
                while (*cursor != '\0' && *cursor != ')') cursor++;
                if (*cursor == ')') cursor++;
                int position = 1;
                for (KuiDomNode *it = previous_element(node); it != NULL; it = previous_element(it)) position++;
                if (wanted <= 0 || position != wanted) return false;
            } else return false;
            *score += 10;
        } else if (*cursor == '[') {
            const char *start = ++cursor;
            while (*cursor != '\0' && *cursor != ']' && *cursor != '=') cursor++;
            char name[KUI_DOM_NAME];
            size_t length = (size_t)(cursor - start);
            if (length >= sizeof(name)) return false;
            memcpy(name, start, length); name[length] = '\0';
            const char *actual = kui_dom_attribute(node, name);
            if (*cursor == '=') {
                cursor++;
                char quote = 0;
                if (*cursor == '"' || *cursor == '\'') quote = *cursor++;
                const char *value_start = cursor;
                while (*cursor != '\0' && *cursor != ']' && (quote == 0 || *cursor != quote)) cursor++;
                size_t value_length = (size_t)(cursor - value_start);
                if (strlen(actual) != value_length || strncmp(actual, value_start, value_length) != 0) return false;
                if (quote != 0 && *cursor == quote) cursor++;
                if (*cursor == ']') cursor++;
            } else {
                if (actual[0] == '\0') return false;
                if (*cursor == ']') cursor++;
            }
            *score += 10;
        } else {
            const char *start = cursor;
            while (*cursor != '\0' && *cursor != '.' && *cursor != '#' && *cursor != '[' && *cursor != ':') cursor++;
            size_t length = (size_t)(cursor - start);
            if (length != strlen(node->tag) || strncmp(node->tag, start, length) != 0) return false;
            *score += 1;
        }
    }
    return true;
}

static KuiDomNode *next_element(KuiDomNode *node) {
    for (KuiDomNode *sibling = kui_dom_next_sibling(node); sibling != NULL;
         sibling = kui_dom_next_sibling(sibling)) {
        if (!kui_dom_is_text(sibling)) return sibling;
    }
    return NULL;
}

static KuiDomNode *previous_element(KuiDomNode *node) {
    KuiDomNode *parent = kui_dom_parent(node);
    if (parent == NULL) return NULL;
    KuiDomNode *previous = NULL;
    for (KuiDomNode *child = kui_dom_first_child(parent); child != NULL;
         child = kui_dom_next_sibling(child)) {
        if (child == node) return previous;
        if (!kui_dom_is_text(child)) previous = child;
    }
    return NULL;
}

int kui_dom_matches_selector(KuiDomNode *node, const char *selector, int *specificity) {
    if (node == NULL || node->is_text || selector == NULL) return 0;
    char buffer[KUI_DOM_NAME * 4];
    snprintf(buffer, sizeof(buffer), "%s", selector);
    char *tokens[16];
    int count = 0;
    char *save = NULL;
    for (char *token = SDL_strtok_r(buffer, " \t", &save); token != NULL && count < 16;
         token = SDL_strtok_r(NULL, " \t", &save)) {
        tokens[count++] = token;
    }
    if (count == 0) return 0;
    int score = 0;
    KuiDomNode *current = node;
    for (int i = count - 1; i >= 0; i--) {
        if (strcmp(tokens[i], ">") == 0) {
            i--;
            if (i < 0 || current == NULL) return 0;
            current = kui_dom_parent(current);
            if (current == NULL || !matches_compound(current, tokens[i], &score)) return 0;
            continue;
        }
        if (strcmp(tokens[i], "+") == 0) {
            i--;
            if (i < 0 || current == NULL) return 0;
            current = previous_element(current);
            if (current == NULL || !matches_compound(current, tokens[i], &score)) return 0;
            continue;
        }
        if (strcmp(tokens[i], "~") == 0) {
            i--;
            if (i < 0 || current == NULL) return 0;
            KuiDomNode *sibling = previous_element(current);
            while (sibling != NULL && !matches_compound(sibling, tokens[i], &score))
                sibling = previous_element(sibling);
            if (sibling == NULL) return 0;
            current = sibling;
            continue;
        }
        if (i == count - 1) {
            if (!matches_compound(current, tokens[i], &score)) return 0;
            continue;
        }
        KuiDomNode *ancestor = kui_dom_parent(current);
        while (ancestor != NULL && !matches_compound(ancestor, tokens[i], &score)) {
            ancestor = kui_dom_parent(ancestor);
        }
        if (ancestor == NULL) return 0;
        current = ancestor;
    }
    if (specificity != NULL) *specificity = score;
    return 1;
}

bool kui_dom_add_rule(KuiDom *dom, const char *selector, const char *property, const char *value) {
    if (dom == NULL || selector == NULL || property == NULL) return false;
    KuiDomRule *rule = NULL;
    for (int i = 0; i < dom->rule_count; i++) {
        if (strcmp(dom->rules[i].selector, selector) == 0) rule = &dom->rules[i];
    }
    if (rule == NULL) {
        if (dom->rule_count >= KUI_DOM_MAX_RULES) return false;
        rule = &dom->rules[dom->rule_count++];
        memset(rule, 0, sizeof(*rule));
        strncpy(rule->selector, selector, sizeof(rule->selector) - 1);
    }
    for (int d = 0; d < rule->decl_count; d++) {
        if (strcmp(rule->decls[d].property, property) == 0) {
            strncpy(rule->decls[d].value, value != NULL ? value : "", sizeof(rule->decls[d].value) - 1);
            touch(dom);
            return true;
        }
    }
    if (rule->decl_count >= KUI_DOM_MAX_DECLS) return false;
    KuiDomDecl *decl = &rule->decls[rule->decl_count++];
    strncpy(decl->property, property, sizeof(decl->property) - 1);
    strncpy(decl->value, value != NULL ? value : "", sizeof(decl->value) - 1);
    touch(dom);
    return true;
}

bool kui_dom_set_inline(KuiDom *dom, KuiDomNode *node, const char *property, const char *value) {
    if (dom == NULL || node == NULL || property == NULL) return false;
    for (int d = 0; d < node->inline_count; d++) {
        if (strcmp(node->inline_decls[d].property, property) == 0) {
            strncpy(node->inline_decls[d].value, value != NULL ? value : "",
                    sizeof(node->inline_decls[d].value) - 1);
            touch(dom);
            return true;
        }
    }
    if (node->inline_count >= KUI_DOM_MAX_DECLS) return false;
    KuiDomDecl *decl = &node->inline_decls[node->inline_count++];
    strncpy(decl->property, property, sizeof(decl->property) - 1);
    strncpy(decl->value, value != NULL ? value : "", sizeof(decl->value) - 1);
    touch(dom);
    return true;
}

static KuiDomNode *query_recursive(KuiDomNode *node, const char *selector) {
    for (KuiDomNode *child = node; child != NULL; child = child->next_sibling) {
        int specificity = 0;
        if (!child->is_text && kui_dom_matches_selector(child, selector, &specificity)) return child;
        KuiDomNode *found = query_recursive(child->first_child, selector);
        if (found != NULL) return found;
    }
    return NULL;
}

KuiDomNode *kui_dom_query(KuiDom *dom, KuiDomNode *root, const char *selector) {
    (void)dom;
    if (root == NULL || selector == NULL) return NULL;
    int specificity = 0;
    if (!root->is_text && kui_dom_matches_selector(root, selector, &specificity)) return root;
    return query_recursive(root->first_child, selector);
}
