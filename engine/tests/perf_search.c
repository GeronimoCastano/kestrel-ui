#include "kui/kui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(void) {
    static char tracks[10000][64];
    static char lower[10000][64];
    for (int i = 0; i < 10000; i++) {
        snprintf(tracks[i], sizeof(tracks[i]), "Night Drive %d by Artist %d", i, i % 40);
        for (int c = 0; tracks[i][c] != '\0'; c++) {
            lower[i][c] = (char)tolower((unsigned char)tracks[i][c]);
            lower[i][c + 1] = '\0';
        }
    }
    double samples[20];
    volatile int hits = 0;
    for (int query = 0; query < 20; query++) {
        struct timespec start;
        struct timespec end;
        clock_gettime(CLOCK_MONOTONIC, &start);
        int count = 0;
        for (int i = 0; i < 10000; i++) {
            if (strstr(lower[i], "night") != NULL) {
                count++;
            }
        }
        clock_gettime(CLOCK_MONOTONIC, &end);
        samples[query] = (double)(end.tv_sec - start.tv_sec) * 1000.0 +
                         (double)(end.tv_nsec - start.tv_nsec) / 1000000.0;
        hits = count;
    }
    qsort(samples, 20, sizeof(double), compare_double);
    printf("{\"tracks\": 10000, \"queries\": 20, \"hits\": %d, \"search_ms_p50\": %.4f, "
           "\"search_ms_p95\": %.4f}\n", hits, samples[10], samples[18]);
    return 0;
}
