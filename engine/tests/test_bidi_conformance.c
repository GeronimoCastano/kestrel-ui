#include <fribidi/fribidi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef KUI_SOURCE_DIR
#define KUI_SOURCE_DIR "."
#endif

static int parse_ints(char *text, int *out, int capacity) {
    int count = 0;
    char *save = NULL;
    for (char *token = strtok_r(text, " ", &save); token != NULL && count < capacity;
         token = strtok_r(NULL, " ", &save)) {
        out[count++] = token[0] == 'x' ? -1 : (int)strtol(token, NULL, 10);
    }
    return count;
}

int main(void) {
    char path[1024];
    snprintf(path, sizeof(path), "%s/tests/conformance/BidiCharacterTest.txt", KUI_SOURCE_DIR);
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        fprintf(stderr, "missing %s\n", path);
        return 1;
    }
    char line[32768];
    int cases = 0, failures = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (line[0] == '#' || line[0] == '\n') continue;
        char *save = NULL;
        char *code_points = strtok_r(line, ";", &save);
        char *direction = strtok_r(NULL, ";", &save);
        char *paragraph = strtok_r(NULL, ";", &save);
        char *levels_text = strtok_r(NULL, ";", &save);
        char *order_text = strtok_r(NULL, ";", &save);
        if (code_points == NULL || direction == NULL || paragraph == NULL ||
            levels_text == NULL || order_text == NULL) continue;
        char *newline = strchr(order_text, '\n');
        if (newline != NULL) *newline = '\0';
        FriBidiChar cps[512];
        int length = 0;
        char *point_save = NULL;
        for (char *token = strtok_r(code_points, " ", &point_save);
             token != NULL && length < 512;
             token = strtok_r(NULL, " ", &point_save)) {
            cps[length++] = (FriBidiChar)strtoul(token, NULL, 16);
        }
        int wanted_levels[512], wanted_order[512];
        int level_count = parse_ints(levels_text, wanted_levels, 512);
        int order_count = parse_ints(order_text, wanted_order, 512);
        if (length < 1 || level_count != length) continue;
        FriBidiCharType types[512];
        FriBidiBracketType brackets[512];
        FriBidiLevel levels[512];
        fribidi_get_bidi_types(cps, length, types);
        fribidi_get_bracket_types(cps, length, types, brackets);
        int dir = atoi(direction);
        FriBidiParType base = dir == 0 ? FRIBIDI_PAR_LTR :
                              dir == 1 ? FRIBIDI_PAR_RTL : FRIBIDI_PAR_ON;
        if (!fribidi_get_par_embedding_levels_ex(types, brackets, length, &base, levels)) {
            failures++;
            break;
        }
        int expected_paragraph = atoi(paragraph);
        if ((FRIBIDI_LEVEL_IS_RTL(base) ? 1 : 0) != expected_paragraph) {
            failures++;
            break;
        }
        int ok = 1;
        for (int i = 0; i < length; i++) {
            if (wanted_levels[i] >= 0 && levels[i] != wanted_levels[i]) {
                ok = 0;
                break;
            }
        }
        if (ok) {
            FriBidiChar visual[512];
            for (int i = 0; i < length; i++) visual[i] = (FriBidiChar)i;
            if (!fribidi_reorder_line(FRIBIDI_FLAG_SHAPE_MIRRORING | FRIBIDI_FLAG_REMOVE_SPECIALS,
                                      types, length, 0, base, levels, visual, NULL)) {
                ok = 0;
            } else {
                int visual_index = 0;
                for (int i = 0; i < length && ok; i++) {
                    int logical = (int)visual[i];
                    if (wanted_levels[logical] < 0) continue;
                    if (visual_index >= order_count || wanted_order[visual_index] != logical) ok = 0;
                    visual_index++;
                }
                if (visual_index != order_count) ok = 0;
            }
        }
        cases++;
        if (!ok) {
            failures++;
            break;
        }
    }
    fclose(file);
    printf("bidi conformance: %d cases, %d failures\n", cases, failures);
    return failures == 0 ? 0 : 1;
}
