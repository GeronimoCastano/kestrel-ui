/* SVG filter graphs: parse the primitives an element's filter uses and keep them for the
 * renderer's GPU passes. The supported primitives cover blur, colour matrix, turbulence,
 * displacement, specular lighting, blend, arithmetic composite, and merge. */
#include "internal.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SVG_MAX_RESULTS KUI_SVG_FILTER_MAX_NODES

typedef struct Tag {
    const char *start;
    const char *name_start;
    size_t name_len;
    const char *end;
    const char *next;
    bool closing;
    bool self_closing;
} Tag;

static bool tag_name_char(int c) {
    return isalnum((unsigned char)c) || c == '-' || c == '_' || c == ':' || c == '.';
}

/* Reads the next element tag between p and limit, skipping comments and declarations. */
static bool next_tag(const char **cursor, const char *limit, Tag *tag) {
    const char *p = *cursor;
    while (p < limit) {
        const char *lt = memchr(p, '<', (size_t)(limit - p));
        if (lt == NULL) return false;
        if (lt + 4 <= limit && strncmp(lt, "<!--", 4) == 0) {
            const char *end = lt + 4;
            while (end + 3 <= limit && strncmp(end, "-->", 3) != 0) end++;
            p = end + 3 <= limit ? end + 3 : limit;
            continue;
        }
        const char *q = lt + 1;
        if (q >= limit) return false;
        bool closing = false;
        if (*q == '/') { closing = true; q++; }
        if (*q == '?' || *q == '!') {
            const char *gt = memchr(q, '>', (size_t)(limit - q));
            if (gt == NULL) return false;
            p = gt + 1;
            continue;
        }
        const char *name = q;
        while (q < limit && tag_name_char(*q)) q++;
        if (q == name) { p = lt + 1; continue; }
        const char *gt = memchr(q, '>', (size_t)(limit - q));
        if (gt == NULL) return false;
        tag->start = lt;
        tag->name_start = name;
        tag->name_len = (size_t)(q - name);
        tag->end = gt;
        tag->next = gt + 1;
        tag->closing = closing;
        tag->self_closing = gt > lt && gt[-1] == '/';
        *cursor = gt + 1;
        return true;
    }
    return false;
}

typedef struct SvgParse {
    KuiSvgFilter *filter;
    int count;
    char result[SVG_MAX_RESULTS][40];
    int result_node[SVG_MAX_RESULTS];
    int result_count;
} SvgParse;

static bool name_is(const Tag *tag, const char *name) {
    size_t length = strlen(name);
    return tag->name_len == length && SDL_strncasecmp(tag->name_start, name, length) == 0;
}

static bool attr_get(const Tag *tag, const char *name, char *out, size_t capacity) {
    const char *p = tag->name_start + tag->name_len;
    const char *end = tag->end;
    if (end > p && end[-1] == '/') end--;
    while (p < end) {
        while (p < end && isspace((unsigned char)*p)) p++;
        if (p >= end) break;
        const char *key = p;
        while (p < end && *p != '=' && !isspace((unsigned char)*p)) p++;
        size_t key_len = (size_t)(p - key);
        while (p < end && isspace((unsigned char)*p)) p++;
        if (p >= end || *p != '=') continue;
        p++;
        while (p < end && isspace((unsigned char)*p)) p++;
        char quote = 0;
        if (p < end && (*p == '"' || *p == '\'')) quote = *p++;
        const char *value = p;
        if (quote) {
            while (p < end && *p != quote) p++;
        } else {
            while (p < end && !isspace((unsigned char)*p) && *p != '/') p++;
        }
        size_t value_len = (size_t)(p - value);
        if (quote && p < end) p++;
        if (key_len == strlen(name) && SDL_strncasecmp(key, name, key_len) == 0) {
            if (capacity == 0) return true;
            size_t copy = value_len < capacity - 1 ? value_len : capacity - 1;
            memcpy(out, value, copy);
            out[copy] = '\0';
            return true;
        }
    }
    return false;
}

static double attr_double(const Tag *tag, const char *name, double fallback) {
    char text[96];
    if (!attr_get(tag, name, text, sizeof(text))) return fallback;
    char *tail = NULL;
    double value = strtod(text, &tail);
    return tail != text && isfinite(value) ? value : fallback;
}



static int read_doubles(const char *text, double *out, int max_count) {
    int count = 0;
    const char *p = text;
    while (*p && count < max_count) {
        while (*p && (isspace((unsigned char)*p) || *p == ',')) p++;
        if (!*p) break;
        char *tail = NULL;
        double value = strtod(p, &tail);
        if (tail == p) {
            p++;
            continue;
        }
        if (isfinite(value)) out[count++] = value;
        p = tail;
    }
    return count;
}

static int channel_index(char c) {
    switch (toupper((unsigned char)c)) {
    case 'R': return 0;
    case 'G': return 1;
    case 'B': return 2;
    case 'A': return 3;
    default: return 0;
    }
}

static int blend_mode_index(const char *mode) {
    if (strcmp(mode, "multiply") == 0) return 1;
    if (strcmp(mode, "screen") == 0) return 2;
    if (strcmp(mode, "overlay") == 0) return 3;
    if (strcmp(mode, "darken") == 0) return 4;
    if (strcmp(mode, "lighten") == 0) return 5;
    if (strcmp(mode, "color-dodge") == 0) return 6;
    if (strcmp(mode, "color-burn") == 0) return 7;
    if (strcmp(mode, "hard-light") == 0) return 8;
    if (strcmp(mode, "soft-light") == 0) return 9;
    if (strcmp(mode, "difference") == 0) return 10;
    if (strcmp(mode, "exclusion") == 0) return 11;
    if (strcmp(mode, "hue") == 0) return 12;
    if (strcmp(mode, "saturation") == 0) return 13;
    if (strcmp(mode, "color") == 0) return 14;
    if (strcmp(mode, "luminosity") == 0) return 15;
    return 0;
}

static void srgb_to_linear(double rgb[3]) {
    for (int i = 0; i < 3; i++) {
        double c = fmin(1.0, fmax(0.0, rgb[i]));
        rgb[i] = c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
    }
}

static bool parse_color(const char *text, double rgb[4]) {
    rgb[0] = rgb[1] = rgb[2] = 0.0;
    rgb[3] = 1.0;
    if (strcmp(text, "white") == 0) { rgb[0] = rgb[1] = rgb[2] = 1.0; return true; }
    if (strcmp(text, "black") == 0) return true;
    if (text[0] != '#') return false;
    size_t len = strlen(text + 1);
    unsigned int value = 0;
    for (const char *p = text + 1; *p; p++) {
        if (!isxdigit((unsigned char)*p)) return false;
        value = value * 16u + (unsigned int)(isdigit((unsigned char)*p) ? *p - '0' : tolower((unsigned char)*p) - 'a' + 10);
    }
    if (len == 3) {
        rgb[0] = ((value >> 8) & 15) * 17.0 / 255.0;
        rgb[1] = ((value >> 4) & 15) * 17.0 / 255.0;
        rgb[2] = (value & 15) * 17.0 / 255.0;
    } else if (len == 6) {
        rgb[0] = ((value >> 16) & 255) / 255.0;
        rgb[1] = ((value >> 8) & 255) / 255.0;
        rgb[2] = (value & 255) / 255.0;
    } else if (len == 8) {
        rgb[0] = ((value >> 24) & 255) / 255.0;
        rgb[1] = ((value >> 16) & 255) / 255.0;
        rgb[2] = ((value >> 8) & 255) / 255.0;
        rgb[3] = (value & 255) / 255.0;
    } else {
        return false;
    }
    return true;
}

static int resolve_input(SvgParse *parse, const char *name, int fallback) {
    if (name == NULL || name[0] == '\0') return fallback;
    if (strcmp(name, "SourceGraphic") == 0) return -1;
    if (strcmp(name, "SourceAlpha") == 0) return -2;
    for (int i = parse->result_count - 1; i >= 0; i--) {
        if (strcmp(parse->result[i], name) == 0) return parse->result_node[i];
    }
    return fallback;
}

static int read_input_attr(SvgParse *parse, const Tag *tag, const char *attribute, int fallback) {
    char text[96];
    if (!attr_get(tag, attribute, text, sizeof(text))) return fallback;
    return resolve_input(parse, text, fallback);
}

static void remember_result(SvgParse *parse, const Tag *tag, int node) {
    char text[40];
    if (!attr_get(tag, "result", text, sizeof(text)) || text[0] == '\0') return;
    if (parse->result_count >= SVG_MAX_RESULTS) return;
    int slot = parse->result_count++;
    snprintf(parse->result[slot], sizeof(parse->result[slot]), "%s", text);
    parse->result_node[slot] = node;
}

static int next_random(int *seed) {
    static const int amplitude = 16807;
    static const int q = 127773;
    static const int r = 2836;
    int result = amplitude * (*seed % q) - r * (*seed / q);
    if (result <= 0) result += INT_MAX;
    *seed = result;
    return result;
}

/* Builds Skia's 256-entry lattice gradient table. Rows 0..3 hold the two 16-bit gradients
 * for each noise channel (little endian RG, then BA); row 4 holds the permutation. */
static void build_noise_table(double seed_value, KuiSvgFilterNode *node) {
    uint8_t *table = calloc(256u * 5u * 4u, 1);
    if (table == NULL) return;
    int seed = (int)seed_value;
    if (seed <= 0) seed = -(seed % (INT_MAX - 1)) + 1;
    if (seed > INT_MAX - 1) seed = INT_MAX - 1;
    uint8_t selector[256];
    uint16_t noise[4][256][2];
    for (int channel = 0; channel < 4; channel++) {
        for (int i = 0; i < 256; i++) {
            selector[i] = (uint8_t)i;
            noise[channel][i][0] = (uint16_t)(next_random(&seed) % 512);
            noise[channel][i][1] = (uint16_t)(next_random(&seed) % 512);
        }
    }
    for (int i = 255; i > 0; i--) {
        int k = selector[i];
        int j = next_random(&seed) % 256;
        selector[i] = selector[j];
        selector[j] = (uint8_t)k;
    }
    uint16_t copied[4][256][2];
    memcpy(copied, noise, sizeof(copied));
    for (int i = 0; i < 256; i++) {
        for (int channel = 0; channel < 4; channel++) {
            for (int j = 0; j < 2; j++) noise[channel][i][j] = copied[channel][selector[i]][j];
        }
    }
    for (int channel = 0; channel < 4; channel++) {
        for (int i = 0; i < 256; i++) {
            float gx = ((float)noise[channel][i][0] - 256.0f) / 256.0f;
            float gy = ((float)noise[channel][i][1] - 256.0f) / 256.0f;
            float length = sqrtf(gx * gx + gy * gy);
            if (length > 0.0f) { gx /= length; gy /= length; }
            int ix = (int)lroundf((gx + 1.0f) * 32767.5f);
            int iy = (int)lroundf((gy + 1.0f) * 32767.5f);
            ix = ix < 0 ? 0 : ix > 65535 ? 65535 : ix;
            iy = iy < 0 ? 0 : iy > 65535 ? 65535 : iy;
            noise[channel][i][0] = (uint16_t)ix;
            noise[channel][i][1] = (uint16_t)iy;
        }
    }
    for (int channel = 0; channel < 4; channel++) {
        for (int i = 0; i < 256; i++) {
            uint8_t *px = table + ((size_t)(channel * 256 + i)) * 4u;
            px[0] = (uint8_t)(noise[channel][i][0] & 255u);
            px[1] = (uint8_t)(noise[channel][i][0] >> 8);
            px[2] = (uint8_t)(noise[channel][i][1] & 255u);
            px[3] = (uint8_t)(noise[channel][i][1] >> 8);
        }
    }
    for (int i = 0; i < 256; i++) {
        uint8_t *px = table + ((size_t)(4 * 256 + i)) * 4u;
        px[0] = px[1] = px[2] = selector[i];
        px[3] = 255;
    }
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < 256u * 5u * 4u; i++) {
        hash ^= table[i];
        hash *= 1099511628211ull;
    }
    node->noise = table;
    node->noise_hash = hash;
}

static void color_matrix_identity(double matrix[20]) {
    memset(matrix, 0, sizeof(double) * 20);
    matrix[0] = matrix[6] = matrix[12] = matrix[18] = 1.0;
}

static void color_matrix_hue(double matrix[20], double degrees) {
    double angle = degrees * 3.14159265358979323846 / 180.0;
    double c = cos(angle), s = sin(angle);
    memset(matrix, 0, sizeof(double) * 20);
    matrix[0] = 0.213 + c * 0.787 - s * 0.213;
    matrix[1] = 0.715 - c * 0.715 - s * 0.715;
    matrix[2] = 0.072 - c * 0.072 + s * 0.928;
    matrix[5] = 0.213 - c * 0.213 + s * 0.143;
    matrix[6] = 0.715 + c * 0.285 + s * 0.140;
    matrix[7] = 0.072 - c * 0.072 - s * 0.283;
    matrix[10] = 0.213 - c * 0.213 - s * 0.787;
    matrix[11] = 0.715 - c * 0.715 + s * 0.715;
    matrix[12] = 0.072 + c * 0.928 + s * 0.072;
    matrix[18] = 1.0;
}

static void color_matrix_saturate(double matrix[20], double s) {
    memset(matrix, 0, sizeof(double) * 20);
    matrix[0] = 0.213 + 0.787 * s;
    matrix[1] = 0.715 - 0.715 * s;
    matrix[2] = 0.072 - 0.072 * s;
    matrix[5] = 0.213 - 0.213 * s;
    matrix[6] = 0.715 + 0.285 * s;
    matrix[7] = 0.072 - 0.072 * s;
    matrix[10] = 0.213 - 0.213 * s;
    matrix[11] = 0.715 - 0.715 * s;
    matrix[12] = 0.072 + 0.928 * s;
    matrix[18] = 1.0;
}

static bool parse_primitive(SvgParse *parse, const Tag *tag, const char **cursor) {
    KuiSvgFilter *filter = parse->filter;
    if (filter->count >= KUI_SVG_FILTER_MAX_NODES) return false;
    int index = filter->count;
    int previous = index > 0 ? index - 1 : -1;
    KuiSvgFilterNode *node = &filter->nodes[index];
    memset(node, 0, sizeof(*node));
    node->in_a = read_input_attr(parse, tag, "in", previous);
    node->in_b = read_input_attr(parse, tag, "in2", previous);
    node->x_channel = 0;
    node->y_channel = 0;
    char text[512];
    if (name_is(tag, "feGaussianBlur")) {
        node->type = KUI_SVG_BLUR;
        double sigma[2] = {0.0, 0.0};
        int count = attr_get(tag, "stdDeviation", text, sizeof(text)) ? read_doubles(text, sigma, 2) : 0;
        node->sigma_x = count > 0 ? sigma[0] : 0.0;
        node->sigma_y = count > 1 ? sigma[1] : node->sigma_x;
    } else if (name_is(tag, "feColorMatrix")) {
        node->type = KUI_SVG_COLOR_MATRIX;
        char type[40] = "matrix", values[512] = "";
        attr_get(tag, "type", type, sizeof(type));
        if (strcmp(type, "matrix") == 0) attr_get(tag, "mode", type, sizeof(type));
        attr_get(tag, "values", values, sizeof(values));
        double raw[20] = {0};
        int count = read_doubles(values, raw, 20);
        if (strcmp(type, "hueRotate") == 0) {
            color_matrix_hue(node->matrix, count > 0 ? raw[0] : 0.0);
        } else if (strcmp(type, "saturate") == 0) {
            color_matrix_saturate(node->matrix, count > 0 ? raw[0] : 1.0);
        } else if (strcmp(type, "luminanceToAlpha") == 0) {
            color_matrix_identity(node->matrix);
            memset(node->matrix, 0, sizeof(double) * 20);
            node->matrix[15] = 0.2126;
            node->matrix[16] = 0.7152;
            node->matrix[17] = 0.0722;
        } else {
            color_matrix_identity(node->matrix);
            for (int i = 0; i < count && i < 20; i++) node->matrix[i] = raw[i];
        }
    } else if (name_is(tag, "feTurbulence")) {
        node->type = KUI_SVG_TURBULENCE;
        char type[32] = "turbulence";
        attr_get(tag, "type", type, sizeof(type));
        node->noise_type = strcmp(type, "fractalNoise") == 0 ? 0 : 1;
        double frequency[2] = {0.0, 0.0};
        int count = attr_get(tag, "baseFrequency", text, sizeof(text)) ? read_doubles(text, frequency, 2) : 0;
        node->frequency_x = count > 0 ? frequency[0] : 0.0;
        node->frequency_y = count > 1 ? frequency[1] : node->frequency_x;
        node->octaves = attr_double(tag, "numOctaves", 1.0);
        node->seed = attr_double(tag, "seed", 0.0);
        build_noise_table(node->seed, node);
    } else if (name_is(tag, "feDisplacementMap")) {
        node->type = KUI_SVG_DISPLACEMENT;
        double scale[2] = {0.0, 0.0};
        int scale_count = attr_get(tag, "scale", text, sizeof(text)) ? read_doubles(text, scale, 2) : 0;
        node->scale_x = scale_count > 0 ? scale[0] : 0.0;
        node->scale_y = scale_count > 1 ? scale[1] : node->scale_x;
        char channel[8] = "A";
        attr_get(tag, "xChannelSelector", channel, sizeof(channel));
        node->x_channel = channel_index(channel[0]);
        strcpy(channel, "A");
        attr_get(tag, "yChannelSelector", channel, sizeof(channel));
        node->y_channel = channel_index(channel[0]);
    } else if (name_is(tag, "feSpecularLighting")) {
        node->type = KUI_SVG_SPECULAR;
        node->surface_scale = attr_double(tag, "surfaceScale", 1.0);
        node->specular_constant = attr_double(tag, "specularConstant", 1.0);
        node->specular_exponent = attr_double(tag, "specularExponent", 1.0);
        double light[4] = {1.0, 1.0, 1.0, 1.0};
        if (attr_get(tag, "lighting-color", text, sizeof(text))) parse_color(text, light);
        for (int c = 0; c < 3; c++) node->light[c] = light[c];
        srgb_to_linear(node->light);
        /* The light source is the child element; outer scanning resumes after its close. */
        const char *inner = *cursor;
        bool saw_distant = false;
        const char *close = inner;
        Tag child;
        while (next_tag(&inner, inner + strlen(inner), &child)) {
            if (child.closing && name_is(&child, "feSpecularLighting")) { close = child.next; break; }
            if (!child.closing && name_is(&child, "feDistantLight")) {
                node->azimuth = attr_double(&child, "azimuth", 0.0);
                node->elevation = attr_double(&child, "elevation", 0.0);
                saw_distant = true;
            }
        }
        (void)saw_distant;
        *cursor = close;
    } else if (name_is(tag, "feBlend")) {
        node->type = KUI_SVG_BLEND;
        char mode[40] = "normal";
        attr_get(tag, "mode", mode, sizeof(mode));
        node->blend_mode = blend_mode_index(mode);
    } else if (name_is(tag, "feComposite")) {
        node->type = KUI_SVG_COMPOSITE;
        char op[32] = "over";
        attr_get(tag, "operator", op, sizeof(op));
        if (strcmp(op, "arithmetic") != 0) return false;
        node->k[0] = attr_double(tag, "k1", 0.0);
        node->k[1] = attr_double(tag, "k2", 0.0);
        node->k[2] = attr_double(tag, "k3", 0.0);
        node->k[3] = attr_double(tag, "k4", 0.0);
    } else if (name_is(tag, "feMerge")) {
        node->type = KUI_SVG_MERGE;
        const char *inner = *cursor;
        const char *close = inner;
        Tag child;
        while (next_tag(&inner, inner + strlen(inner), &child)) {
            if (child.closing && name_is(&child, "feMerge")) { close = child.next; break; }
            if (!child.closing && name_is(&child, "feMergeNode")) {
                if (node->merge_count < KUI_SVG_MERGE_MAX)
                    node->merge_in[node->merge_count++] = read_input_attr(parse, &child, "in", -1);
            }
        }
        *cursor = close;
        if (node->merge_count == 0) return false;
    } else {
        return false;
    }
    parse->count = ++filter->count;
    remember_result(parse, tag, index);
    return true;
}

static bool parse_filter_element(const Tag *open, const Tag *close, const char *content, size_t length,
                                 KuiSvgFilter *filter) {
    SvgParse parse;
    memset(&parse, 0, sizeof(parse));
    parse.filter = filter;
    char text[64];
    filter->region[0] = -0.10;
    filter->region[1] = -0.10;
    filter->region[2] = 1.20;
    filter->region[3] = 1.20;
    /* Object-bounding-box units: percentages divide by 100, bare numbers are already
     * fractions. A zero x or y is common; an omitted value keeps the -10% default. */
    const char *names[4] = {"x", "y", "width", "height"};
    for (int a = 0; a < 4; a++) {
        if (!attr_get(open, names[a], text, sizeof(text))) continue;
        if (strchr(text, '%')) filter->region[a] = atof(text) / 100.0;
        else {
            char *tail = NULL;
            double value = strtod(text, &tail);
            if (tail != text && isfinite(value)) filter->region[a] = value;
        }
    }
    (void)close;
    const char *cursor = content;
    const char *limit = content + length;
    Tag tag;
    while (next_tag(&cursor, limit, &tag)) {
        if (tag.closing) {
            if (name_is(&tag, "filter")) break;
            continue;
        }
        if (tag.self_closing) {
            if (!parse_primitive(&parse, &tag, &cursor)) return false;
            continue;
        }
        if (tag.end > tag.start && tag.end[-1] == '/') continue;
        if (!parse_primitive(&parse, &tag, &cursor)) return false;
    }
    return filter->count > 0;
}

static KuiSvgFilter *find_filter(const KuiAppRec *app, uint64_t hash) {
    if (app == NULL || hash == 0) return NULL;
    for (int i = 0; i < app->svg_filter_count; i++)
        if (app->svg_filters[i].hash == hash) return &app->svg_filters[i];
    return NULL;
}

int kui_svg_filter_register(KuiAppRec *app, uint64_t hash, const char *markup) {
    if (app == NULL || markup == NULL || hash == 0) return 0;
    KuiSvgFilter *existing = find_filter(app, hash);
    if (existing != NULL) return (int)(existing - app->svg_filters) + 1;
    if (app->svg_filter_count == app->svg_filter_capacity) {
        int capacity = app->svg_filter_capacity > 0 ? app->svg_filter_capacity * 2 : 8;
        KuiSvgFilter *grown = realloc(app->svg_filters, (size_t)capacity * sizeof(KuiSvgFilter));
        if (grown == NULL) return 0;
        app->svg_filters = grown;
        app->svg_filter_capacity = capacity;
    }
    KuiSvgFilter parsed;
    memset(&parsed, 0, sizeof(parsed));
    parsed.hash = hash;
    const char *cursor = markup;
    const char *limit = markup + strlen(markup);
    Tag tag, open, close;
    bool have_open = false;
    bool ok = false;
    while (next_tag(&cursor, limit, &tag)) {
        if (!tag.closing && name_is(&tag, "filter")) {
            open = tag;
            have_open = true;
            const char *content = tag.next;
            const char *close_cursor = content;
            while (next_tag(&close_cursor, limit, &close)) {
                if (close.closing && name_is(&close, "filter")) {
                    ok = parse_filter_element(&open, &close, content, (size_t)(close.start - content), &parsed);
                    break;
                }
            }
            break;
        }
    }
    if (!have_open || !ok || parsed.count <= 0) {
        for (int i = 0; i < parsed.count; i++) free(parsed.nodes[i].noise);
        return 0;
    }
    parsed.output_node = parsed.count - 1;
    parsed.markup = strdup(markup);
    if (parsed.markup == NULL) {
        for (int i = 0; i < parsed.count; i++) free(parsed.nodes[i].noise);
        return 0;
    }
    KuiSvgFilter *filter = &app->svg_filters[app->svg_filter_count++];
    *filter = parsed;
    return app->svg_filter_count;
}

KuiSvgFilter *kui_svg_filter_get(KuiAppRec *app, int id) {
    if (app == NULL || id <= 0 || id > app->svg_filter_count) return NULL;
    return &app->svg_filters[id - 1];
}

void kui_svg_filter_shutdown(KuiAppRec *app) {
    if (app == NULL) return;
    for (int i = 0; i < app->svg_filter_count; i++) {
        for (int n = 0; n < app->svg_filters[i].count; n++) free(app->svg_filters[i].nodes[n].noise);
        free(app->svg_filters[i].markup);
    }
    free(app->svg_filters);
    app->svg_filters = NULL;
    app->svg_filter_count = app->svg_filter_capacity = 0;
}
