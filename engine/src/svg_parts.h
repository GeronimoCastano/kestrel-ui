/* Included by image.c with NanoSVG's parser implementation. Resolve animation before
 * flattening groups so parent transforms also act on each referencing shape's clip. */
typedef struct SvgClip {
    char id[64];
    NSVGparser *parser;
    struct SvgClip *next;
} SvgClip;

typedef struct {
    KuiAppRec *app;
    int first;
    NSVGparser *main, *current;
    SvgClip *clips;
} SvgParse;

static bool svg_matches(const char *key, const char **attr) {
    if (*key != '#' && *key != '.') return false;
    for (int i = 0; attr[i]; i += 2) {
        const char *v = attr[i+1];
        if (*key == '#' && !strcmp(attr[i], "id")) return !strcmp(v, key+1);
        if (*key != '.' || strcmp(attr[i], "class")) continue;
        while (*v) {
            v += strspn(v, " \t\r\n");
            size_t n = strcspn(v, " \t\r\n");
            if (n && strlen(key+1) == n && !strncmp(v, key+1, n)) return true;
            v += n;
        }
    }
    return false;
}

static void svg_start(void *data, const char *el, const char **attr) {
    SvgParse *ctx = data;
    if (!strcmp(el, "clipPath")) {
        SvgClip *clip = calloc(1, sizeof(*clip));
        ctx->current = NULL;
        if (!clip) return;
        clip->next = ctx->clips;
        ctx->clips = clip;
        ctx->current = clip->parser = nsvg__createParser();
        if (!ctx->current) return;
        ctx->current->dpi = ctx->main->dpi;
        for (int i = 0; attr[i]; i += 2)
            if (!strcmp(attr[i], "id")) SDL_strlcpy(clip->id, attr[i+1], sizeof(clip->id));
        el = "g";
    }
    if (!ctx->current) return;
    for (int c = ctx->first; c >= 0; c = ctx->app->nodes[c].next_sibling) {
        KuiNodeRec *part = &ctx->app->nodes[c];
        if (!svg_matches(part->key, attr)) continue;
        const KuiStyle *s = &part->style;
        const char *args[NSVG_XML_MAX_ATTRIBS + 10];
        char transform[256], stroke[16], alpha[32], dash[32];
        int n = 0;
        /* A CSS transform takes the place of the element's transform attribute. */
        for (int i = 0; attr[i]; i += 2) {
            if (s->svg_css_transform && !strcmp(attr[i], "transform")) continue;
            args[n++] = attr[i];
            args[n++] = attr[i+1];
        }
        double x = isnan(s->transform_origin_x_px) ? 0 : s->transform_origin_x_px;
        double y = isnan(s->transform_origin_y_px) ? 0 : s->transform_origin_y_px;
        SDL_snprintf(transform, sizeof(transform),
                     "translate(%.9g %.9g) rotate(%.9g) skewX(%.9g) scale(%.9g %.9g) translate(%.9g %.9g)",
                     x+s->translate_x, y+s->translate_y, s->rotate*57.29577951308232, s->skew_x*57.29577951308232,
                     s->scale_x*s->visual_scale, s->scale_y*s->visual_scale, -x, -y);
        args[n++] = "transform"; args[n++] = transform;
        if (s->svg_stroke_set) {
            SDL_snprintf(stroke, sizeof(stroke), "#%06x", s->border_color >> 8);
            SDL_snprintf(alpha, sizeof(alpha), "%.7f", (s->border_color & 255)/255.0);
            args[n++] = "stroke"; args[n++] = stroke;
            args[n++] = "stroke-opacity"; args[n++] = alpha;
        }
        if (s->svg_offset_set) {
            SDL_snprintf(dash, sizeof(dash), "%.9g", s->svg_dash[4]);
            args[n++] = "stroke-dashoffset"; args[n++] = dash;
        }
        args[n] = NULL;
        nsvg__startElement(ctx->current, el, args);
        return;
    }
    nsvg__startElement(ctx->current, el, attr);
}

static void svg_end(void *data, const char *el) {
    SvgParse *ctx = data;
    if (!strcmp(el, "clipPath")) ctx->current = ctx->main;
    else if (ctx->current) nsvg__endElement(ctx->current, el);
}

static void svg_content(void *data, const char *text) {
    SvgParse *ctx = data;
    if (ctx->current) nsvg__content(ctx->current, text);
}

static NSVGimage *svg_parse_parts(KuiAppRec *app, int first, char *input) {
    NSVGparser *p = nsvg__createParser();
    if (!p) return NULL;
    p->dpi = 96;
    SvgParse ctx = {app, first, p, p, NULL};
    nsvg__parseXML(input, svg_start, svg_end, svg_content, &ctx);
    for (NSVGshape *s = p->image->shapes; s; s = s->next) {
        if (!s->clipRef[0]) continue;
        for (SvgClip *clip = ctx.clips; clip; clip = clip->next) {
            if (!clip->parser || strcmp(s->clipRef, clip->id)) continue;
            for (NSVGshape *m = clip->parser->image->shapes; m; m = m->next) {
                for (NSVGpath *path = m->paths; path; path = path->next) {
                    NSVGpath *copy = nsvgDuplicatePath(path);
                    if (!copy) continue;
                    for (int i = 0; i < copy->npts; i++) {
                        float *pt = copy->pts + 2*i;
                        nsvg__xformPoint(pt, pt+1, pt[0], pt[1], s->xform);
                    }
                    copy->next = s->clipPaths;
                    s->clipPaths = copy;
                }
            }
            if (!s->clipPaths) s->flags &= ~NSVG_FLAGS_VISIBLE;
            break;
        }
    }
    while (ctx.clips) {
        SvgClip *clip = ctx.clips;
        ctx.clips = clip->next;
        if (clip->parser) nsvg__deleteParser(clip->parser);
        free(clip);
    }
    nsvg__createGradients(p);
    nsvg__scaleToViewbox(p, "px");
    NSVGimage *image = p->image;
    p->image = NULL;
    nsvg__deleteParser(p);
    return image;
}

static uint64_t svg_part_hash(KuiAppRec *app, int first) {
    uint64_t hash = 14695981039346656037ull;
    for (int c = first; c >= 0; c = app->nodes[c].next_sibling) {
        const KuiNodeRec *part = &app->nodes[c];
        const KuiStyle *s = &part->style;
        const double state[] = {s->translate_x, s->translate_y, s->rotate, s->scale_x, s->scale_y,
            s->visual_scale, s->transform_origin_x_px, s->transform_origin_y_px,
            s->svg_offset_set, s->svg_dash[4], s->svg_stroke_set, s->border_color, s->skew_x,
            s->svg_css_transform};
        for (const char *k = part->key; *k; k++) hash = (hash ^ (unsigned char)*k)*1099511628211ull;
        for (size_t i = 0; i < sizeof(state); i++)
            hash = (hash ^ ((const unsigned char *)state)[i])*1099511628211ull;
    }
    return hash;
}
