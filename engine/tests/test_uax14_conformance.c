#include "../src/internal.h"
#include <linebreak.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef KUI_SOURCE_DIR
#define KUI_SOURCE_DIR "."
#endif

static int append_utf8(char *out, unsigned int cp) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6)); out[1] = (char)(0x80 | (cp & 0x3F)); return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12)); out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F)); return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18)); out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[3] = (char)(0x80 | (cp & 0x3F)); return 4;
}

int main(void) {
    /* The fixture is Unicode 17's, which libunibreak follows from 8.0. An older system library
     * (Ubuntu 24.04 ships 5.1, Unicode 15) breaks some newer sequences differently: skip there. */
    if (unibreak_version < 0x0800) {
        printf("uax14 conformance: skipped, libunibreak %x.%x predates the Unicode 17 fixture\n",
               unibreak_version >> 8, unibreak_version & 0xFF);
        return 77;
    }
    char path[1024];
    snprintf(path, sizeof(path), "%s/tests/conformance/LineBreakTest.txt", KUI_SOURCE_DIR);
    FILE *file = fopen(path, "rb");
    if (file == NULL) { fprintf(stderr, "missing fixture\n"); return 1; }
    char line[4096];
    int cases = 0, failures = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        if (line[0] == '#' || line[0] == '\n') continue;
        unsigned int cps[256];
        int expected[256];
        int count = 0, marker = -1;
        char *p = line;
        while (*p && *p != '#') {
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '\0' || *p == '#') break;
            if ((unsigned char)p[0] == 0xC3 && (unsigned char)p[1] == 0x97) { marker = 0; p += 2; continue; }
            if ((unsigned char)p[0] == 0xC3 && (unsigned char)p[1] == 0xB7) { marker = 1; p += 2; continue; }
            char *end = NULL;
            unsigned long cp = strtoul(p, &end, 16);
            if (end == p || count >= 256) break;
            if (marker >= 0 && count > 0) expected[count - 1] = marker;
            cps[count++] = (unsigned int)cp;
            p = end;
        }
        if (count < 2) continue;
        char utf8[1024];
        int ends[256];
        int bytes = 0;
        for (int i = 0; i < count; i++) {
            bytes += append_utf8(utf8 + bytes, cps[i]);
            ends[i] = bytes;
        }
        char breaks[1024];
        kui_text_line_breaks(utf8, bytes, breaks);
        cases++;
        for (int i = 0; i < count - 1; i++) {
            int actual = breaks[ends[i] - 1] != LINEBREAK_NOBREAK;
            if (actual != expected[i]) { failures++; if (failures < 5) fprintf(stderr, "B %d e%d a%d p%04X n%04X\n", i, expected[i], actual, cps[i], cps[i+1]); break; }
        }
    }
    fclose(file);
    printf("uax14 conformance: %d cases, %d failures\n", cases, failures);
    return failures == 0 ? 0 : 1;
}
