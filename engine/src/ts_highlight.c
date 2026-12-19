#include "kui/kui.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "tree_sitter/api.h"

const TSLanguage *tree_sitter_c(void);

typedef struct TsToken {
    int start;
    int length;
    int kind;
} TsToken;

static TSParser *g_ts_parser;
static TsToken g_ts_tokens[512];
static int g_ts_count;
static char g_ts_source[4096];

static int token_kind(const char *type, bool named, const char *text) {
    (void)named;
    if (strcmp(type, "comment") == 0) return 4;
    if (strcmp(type, "string_literal") == 0 || strcmp(type, "char_literal") == 0) return 2;
    if (strcmp(type, "number_literal") == 0) return 3;
    if (strcmp(type, "primitive_type") == 0 || strcmp(type, "type_identifier") == 0 ||
        strcmp(type, "sized_type_specifier") == 0) return 1;
    if (strcmp(type, "identifier") == 0) return 5;
    if (strcmp(type, "field_identifier") == 0 || strcmp(type, "statement_identifier") == 0) return 6;
    if (text != NULL) {
        static const char *keywords[] = {
            "int", "char", "void", "return", "if", "else", "for", "while", "do", "switch",
            "case", "break", "continue", "struct", "enum", "union", "typedef", "static",
            "const", "unsigned", "signed", "long", "short", "float", "double", "sizeof",
            "goto", "default", "extern", "inline", "volatile", "register"
        };
        for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++) {
            if (strcmp(text, keywords[i]) == 0) return 1;
        }
    }
    return 0;
}

static void add_token(int start, int length, int kind) {
    if (length <= 0 || start < 0 || start + length > (int)strlen(g_ts_source)) return;
    if (g_ts_count >= (int)(sizeof(g_ts_tokens) / sizeof(g_ts_tokens[0]))) return;
    g_ts_tokens[g_ts_count].start = start;
    g_ts_tokens[g_ts_count].length = length;
    g_ts_tokens[g_ts_count].kind = kind;
    g_ts_count++;
}

static void walk(TSNode node) {
    uint32_t children = ts_node_child_count(node);
    if (children == 0) {
        uint32_t start = ts_node_start_byte(node);
        uint32_t end = ts_node_end_byte(node);
        if (start >= end) return;
        char text[256];
        uint32_t length = end - start;
        if (length >= sizeof(text)) length = sizeof(text) - 1;
        memcpy(text, g_ts_source + start, length);
        text[length] = '\0';
        if (strlen(text) == 0) return;
        add_token((int)start, (int)(end - start), token_kind(ts_node_type(node), ts_node_is_named(node), text));
        return;
    }
    for (uint32_t i = 0; i < children; i++) walk(ts_node_child(node, i));
}

int kui_ts_highlight(const char *source) {
    g_ts_count = 0;
    if (source == NULL) return 0;
    size_t length = strlen(source);
    if (length >= sizeof(g_ts_source)) length = sizeof(g_ts_source) - 1;
    memcpy(g_ts_source, source, length);
    g_ts_source[length] = '\0';
    if (g_ts_parser == NULL) {
        g_ts_parser = ts_parser_new();
        if (g_ts_parser == NULL) return 0;
        ts_parser_set_language(g_ts_parser, tree_sitter_c());
    }
    TSTree *tree = ts_parser_parse_string(g_ts_parser, NULL, g_ts_source, (uint32_t)length);
    if (tree == NULL) return 0;
    TSNode root = ts_tree_root_node(tree);
    walk(root);
    ts_tree_delete(tree);
    TsToken spaced[512];
    int spaced_count = 0;
    int cursor = 0;
    for (int i = 0; i < g_ts_count && spaced_count < 511; i++) {
        if (g_ts_tokens[i].start > cursor) {
            spaced[spaced_count].start = cursor;
            spaced[spaced_count].length = g_ts_tokens[i].start - cursor;
            spaced[spaced_count].kind = 0;
            spaced_count++;
        }
        spaced[spaced_count++] = g_ts_tokens[i];
        cursor = g_ts_tokens[i].start + g_ts_tokens[i].length;
    }
    if (cursor < (int)length && spaced_count < 511) {
        spaced[spaced_count].start = cursor;
        spaced[spaced_count].length = (int)length - cursor;
        spaced[spaced_count].kind = 0;
        spaced_count++;
    }
    memcpy(g_ts_tokens, spaced, (size_t)spaced_count * sizeof(TsToken));
    g_ts_count = spaced_count;
    return g_ts_count;
}

int kui_ts_token_count(void) { return g_ts_count; }
static int ts_index(double value) {
    if (value < 0.0) return -1;
    return (int)value;
}
int kui_ts_token_start(double index) {
    int at = ts_index(index);
    return at >= 0 && at < g_ts_count ? g_ts_tokens[at].start : 0;
}
int kui_ts_token_length(double index) {
    int at = ts_index(index);
    return at >= 0 && at < g_ts_count ? g_ts_tokens[at].length : 0;
}
int kui_ts_token_kind(double index) {
    int at = ts_index(index);
    return at >= 0 && at < g_ts_count ? g_ts_tokens[at].kind : 0;
}
