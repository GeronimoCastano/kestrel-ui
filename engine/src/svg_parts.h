/* Included by image.c with NanoSVG's parser implementation. Resolve animation before
 * flattening groups so parent transforms also act on each referencing shape's clip. */
typedef struct SvgClip {
    char id[64];
    bool mask; /* a <mask>, which keeps its paint; a <clipPath> keeps only its outline */
    NSVGparser *parser;
    struct SvgClip *next;
} SvgClip;

/* A <text> is laid out when it ends, since its anchor needs the width of all its pieces. */
typedef struct SvgTextRun {
    NSVGattrib attr; /* the paint and font where this piece stands */
    char *text;
    float x, y, dx, dy;
    bool has_x, has_y;
} SvgTextRun;

typedef struct SvgText {
    int depth; /* open elements, <text> included */
    SvgTextRun *runs;
    int count, capacity;
    float length; /* textLength, or 0 */
    bool stretch; /* lengthAdjust="spacingAndGlyphs" */
    float x, y, dx, dy; /* a position read from an element and not yet taken by a piece */
    bool has_x, has_y;
} SvgText;

typedef struct {
    KuiAppRec *app;
    int first;
    NSVGparser *main, *current;
    SvgClip *clips;
    SvgText *text; /* the <text> being read */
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

static float svg_number(NSVGparser *p, const char *value, float origin, float length) {
    return nsvg__parseCoordinate(p, value, origin, length);
}

static void svg_text_position(NSVGparser *p, SvgText *text, const char **attr, bool outer) {
    float w = nsvg__actualWidth(p), h = nsvg__actualHeight(p);
    for (int i = 0; attr[i]; i += 2) {
        const char *v = attr[i+1];
        if (!strcmp(attr[i], "x")) { text->x = svg_number(p, v, nsvg__actualOrigX(p), w); text->has_x = true; }
        else if (!strcmp(attr[i], "y")) { text->y = svg_number(p, v, nsvg__actualOrigY(p), h); text->has_y = true; }
        else if (!strcmp(attr[i], "dx")) text->dx += svg_number(p, v, 0, w);
        else if (!strcmp(attr[i], "dy")) text->dy += svg_number(p, v, 0, h);
        else if (outer && !strcmp(attr[i], "textLength")) text->length = svg_number(p, v, 0, w);
        else if (outer && !strcmp(attr[i], "lengthAdjust")) text->stretch = !strcmp(v, "spacingAndGlyphs");
    }
}

/* An SVG collapses runs of white space to one space, across pieces too, and decodes its entities. */
static char *svg_text_clean(const char *s, bool after_space) {
    char *out = malloc(strlen(s) + 1);
    if (!out) return NULL;
    char *to = out;
    while (*s) {
        if (nsvg__isspace(*s)) {
            if (!after_space) *to++ = ' ';
            after_space = true;
            s++;
            continue;
        }
        after_space = false;
        const char *end = *s == '&' ? strchr(s, ';') : NULL;
        if (!end || end - s > 10) { *to++ = *s++; continue; }
        size_t n = (size_t)(end - s - 1);
        unsigned long code = 0;
        if (s[1] == '#') code = s[2] == 'x' ? strtoul(s+3, NULL, 16) : strtoul(s+2, NULL, 10);
        else if (n == 3 && !strncmp(s+1, "amp", n)) code = '&';
        else if (n == 2 && !strncmp(s+1, "lt", n)) code = '<';
        else if (n == 2 && !strncmp(s+1, "gt", n)) code = '>';
        else if (n == 4 && !strncmp(s+1, "quot", n)) code = '"';
        else if (n == 4 && !strncmp(s+1, "apos", n)) code = '\'';
        else if (n == 4 && !strncmp(s+1, "nbsp", n)) code = 0xA0;
        if (code == 0 || code > 0x10FFFF) { *to++ = *s++; continue; }
        /* The shortest entity for a character is longer than the character in UTF-8. */
        to = SDL_UCS4ToUTF8((Uint32)code, to);
        s = end + 1;
    }
    *to = '\0';
    return out;
}

static void svg_text_add(SvgParse *ctx, const char *content) {
    SvgText *text = ctx->text;
    if (text->count == text->capacity) {
        int capacity = text->capacity ? text->capacity * 2 : 4;
        SvgTextRun *grown = realloc(text->runs, (size_t)capacity * sizeof(*grown));
        if (!grown) return;
        text->runs = grown;
        text->capacity = capacity;
    }
    bool after_space = true;
    if (text->count > 0) {
        const char *before = text->runs[text->count-1].text;
        size_t n = strlen(before);
        after_space = n > 0 && before[n-1] == ' ';
    }
    char *clean = svg_text_clean(content, after_space);
    if (!clean || !*clean) { free(clean); return; }
    SvgTextRun *run = &text->runs[text->count++];
    *run = (SvgTextRun){*nsvg__getAttr(ctx->current), clean, text->x, text->y, text->dx, text->dy,
                        text->has_x, text->has_y};
    text->dx = text->dy = 0;
    text->has_x = text->has_y = false;
}

static float svg_font_size(const NSVGattrib *attr) { return attr->fontSize > 0 ? attr->fontSize : 16.0f; }

static KuiTextOutline svg_shape_run(KuiAppRec *app, const SvgTextRun *run) {
    const NSVGattrib *a = &run->attr;
    return kui_text_outline(app, run->text, svg_font_size(a), a->fontFamily, a->fontWeight ? a->fontWeight : 400,
                            a->fontItalic != 0, a->letterSpacing);
}

static void svg_text_glyphs(SvgParse *ctx, const SvgTextRun *run, const KuiTextOutline *outline, float x, float y,
                            float spread, float stretch, int *ordinal) {
    NSVGparser *p = ctx->current;
    nsvg__pushAttr(p);
    *nsvg__getAttr(p) = run->attr;
    const float *v = outline->points;
    bool open = false;
    int first = *ordinal;
    for (int i = 0; i < outline->count;) {
        int op = (int)v[i];
        float ox = x + (first + (int)v[i+1]) * spread;
        const float *c = v + i + 2;
        #define SVG_X(k) (ox + c[(k)*2] * stretch)
        #define SVG_Y(k) (y + c[(k)*2+1])
        if (op == KUI_OUTLINE_MOVE) {
            if (open) nsvg__addPath(p, 1);
            nsvg__resetPath(p);
            nsvg__moveTo(p, SVG_X(0), SVG_Y(0));
            open = true;
            i += 4;
        } else if (op == KUI_OUTLINE_LINE) {
            nsvg__lineTo(p, SVG_X(0), SVG_Y(0));
            i += 4;
        } else {
            nsvg__cubicBezTo(p, SVG_X(0), SVG_Y(0), SVG_X(1), SVG_Y(1), SVG_X(2), SVG_Y(2));
            i += 8;
        }
        #undef SVG_X
        #undef SVG_Y
    }
    if (open) nsvg__addPath(p, 1);
    nsvg__addShape(p);
    nsvg__popAttr(p);
    *ordinal += outline->letters;
}

static void svg_text_finish(SvgParse *ctx) {
    SvgText *text = ctx->text;
    ctx->text = NULL;
    if (text->count > 0) {
        char *last = text->runs[text->count-1].text;
        size_t n = strlen(last);
        if (n > 0 && last[n-1] == ' ') last[n-1] = '\0';
    }
    KuiTextOutline *outlines = calloc((size_t)(text->count > 0 ? text->count : 1), sizeof(*outlines));
    float x = 0, y = 0;
    for (int start = 0; outlines && start < text->count;) {
        /* A piece with its own x or y starts a new chunk, which the anchor aligns as a whole. */
        int end = start + 1;
        while (end < text->count && !text->runs[end].has_x && !text->runs[end].has_y) end++;
        float width = 0;
        int letters = 0;
        for (int i = start; i < end; i++) {
            outlines[i] = svg_shape_run(ctx->app, &text->runs[i]);
            width += outlines[i].width + text->runs[i].dx * (i > start);
            letters += outlines[i].letters;
        }
        const SvgTextRun *run = &text->runs[start];
        if (run->has_x) x = run->x;
        if (run->has_y) y = run->y;
        float spread = 0, stretch = 1;
        if (text->length > 0 && width > 0) {
            if (text->stretch) stretch = text->length / width;
            else if (letters > 1) spread = (text->length - width) / (letters - 1);
            if (text->stretch || letters > 1) width = text->length;
        }
        x -= run->attr.textAnchor == 1 ? width / 2 : run->attr.textAnchor == 2 ? width : 0;
        int ordinal = 0;
        for (int i = start; i < end; i++) {
            run = &text->runs[i];
            x += run->dx;
            y += run->dy;
            float rise = run->attr.textBaseline == 1 ? outlines[i].x_height / 2 :
                         run->attr.textBaseline == 2 ? (outlines[i].ascent - outlines[i].descent) / 2 :
                         run->attr.textBaseline == 3 ? outlines[i].ascent * 0.8f : 0;
            svg_text_glyphs(ctx, run, &outlines[i], x, y + rise, spread, stretch, &ordinal);
            x += outlines[i].width * stretch;
        }
        x += spread * (letters > 0 ? letters - 1 : 0);
        start = end;
    }
    for (int i = 0; i < text->count; i++) {
        free(text->runs[i].text);
        if (outlines) free(outlines[i].points);
    }
    free(outlines);
    free(text->runs);
    free(text);
}

static void svg_element(SvgParse *ctx, const char *el, const char **attr) {
    NSVGparser *p = ctx->current;
    bool outer = !strcmp(el, "text") && !ctx->text && !p->defsFlag;
    if (outer) ctx->text = calloc(1, sizeof(*ctx->text));
    if (!ctx->text) {
        nsvg__startElement(p, el, attr);
        return;
    }
    /* <a> and the like draw their text as a <tspan> does; <title> says something no one sees. */
    ctx->text->depth++;
    nsvg__pushAttr(p);
    nsvg__parseAttribs(p, attr);
    if (!strcmp(el, "title") || !strcmp(el, "desc")) nsvg__getAttr(p)->visible = 0;
    svg_text_position(p, ctx->text, attr, outer);
}

static void svg_start(void *data, const char *el, const char **attr) {
    SvgParse *ctx = data;
    if (!ctx->text && (!strcmp(el, "clipPath") || !strcmp(el, "mask"))) {
        SvgClip *clip = calloc(1, sizeof(*clip));
        ctx->current = NULL;
        if (!clip) return;
        clip->mask = el[0] == 'm';
        clip->next = ctx->clips;
        ctx->clips = clip;
        ctx->current = clip->parser = nsvg__createParser();
        if (!ctx->current) return;
        NSVGparser *own = ctx->current, *main = ctx->main;
        own->dpi = main->dpi;
        own->viewMinx = main->viewMinx;
        own->viewMiny = main->viewMiny;
        own->viewWidth = main->viewWidth;
        own->viewHeight = main->viewHeight;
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
        svg_element(ctx, el, args);
        return;
    }
    svg_element(ctx, el, attr);
}

static void svg_end(void *data, const char *el) {
    SvgParse *ctx = data;
    if (ctx->text) {
        nsvg__popAttr(ctx->current);
        if (--ctx->text->depth == 0) svg_text_finish(ctx);
    } else if (!strcmp(el, "clipPath") || !strcmp(el, "mask")) ctx->current = ctx->main;
    else if (ctx->current) nsvg__endElement(ctx->current, el);
}

static void svg_content(void *data, const char *text) {
    SvgParse *ctx = data;
    if (ctx->text) { if (nsvg__getAttr(ctx->current)->visible) svg_text_add(ctx, text); }
    else if (ctx->current) nsvg__content(ctx->current, text);
}

static SvgClip *svg_named(const SvgParse *ctx, const char *id, bool mask) {
    if (!id[0]) return NULL;
    for (SvgClip *clip = ctx->clips; clip; clip = clip->next)
        if (clip->parser && clip->mask == mask && !strcmp(id, clip->id)) return clip;
    return NULL;
}

static NSVGpath *svg_copy_paths(const NSVGpath *path, float *xform) {
    NSVGpath *first = NULL, **tail = &first;
    for (; path; path = path->next) {
        NSVGpath *copy = nsvgDuplicatePath((NSVGpath *)path);
        if (!copy) break;
        for (int i = 0; i < copy->npts; i++) {
            float *pt = copy->pts + 2*i;
            nsvg__xformPoint(pt, pt+1, pt[0], pt[1], xform);
        }
        *tail = copy;
        tail = &copy->next;
    }
    return first;
}

static void svg_copy_paint(NSVGpaint *paint, float *xform) {
    if (paint->type != NSVG_PAINT_LINEAR_GRADIENT && paint->type != NSVG_PAINT_RADIAL_GRADIENT) return;
    const NSVGgradient *from = paint->gradient;
    int more = from->nstops > 1 ? from->nstops - 1 : 0;
    size_t size = sizeof(*from) + sizeof(NSVGgradientStop) * (size_t)more;
    NSVGgradient *copy = malloc(size);
    if (!copy) { paint->type = NSVG_PAINT_NONE; return; }
    memcpy(copy, from, size);
    nsvg__xformMultiply(copy->xform, xform);
    paint->gradient = copy;
}

/* What a mask draws, moved into the coordinates of the element that names it. */
static NSVGshape *svg_copy_shapes(const NSVGshape *shape, float *xform) {
    NSVGshape *first = NULL, **tail = &first;
    float scale = nsvg__getAverageScale(xform);
    for (; shape; shape = shape->next) {
        NSVGshape *copy = malloc(sizeof(*copy));
        if (!copy) break;
        *copy = *shape;
        copy->next = NULL;
        copy->maskShapes = NULL;
        copy->paths = svg_copy_paths(shape->paths, xform);
        copy->clipPaths = svg_copy_paths(shape->clipPaths, xform);
        svg_copy_paint(&copy->fill, xform);
        svg_copy_paint(&copy->stroke, xform);
        copy->strokeWidth *= scale;
        copy->strokeDashOffset *= scale;
        for (int i = 0; i < copy->strokeDashCount; i++) copy->strokeDashArray[i] *= scale;
        *tail = copy;
        tail = &copy->next;
    }
    return first;
}

static void svg_resolve_clips(const SvgParse *ctx, NSVGshape *shape) {
    for (; shape; shape = shape->next) {
        SvgClip *clip = svg_named(ctx, shape->clipRef, false);
        if (!clip) continue;
        NSVGpath **tail = &shape->clipPaths;
        for (NSVGshape *m = clip->parser->image->shapes; m; m = m->next) {
            *tail = svg_copy_paths(m->paths, shape->clipXform);
            while (*tail) tail = &(*tail)->next;
        }
        if (!shape->clipPaths) shape->flags &= ~NSVG_FLAGS_VISIBLE;
    }
}

static NSVGimage *svg_parse_parts(KuiAppRec *app, int first, char *input) {
    NSVGparser *p = nsvg__createParser();
    if (!p) return NULL;
    p->dpi = 96;
    SvgParse ctx = {app, first, p, p, NULL, NULL};
    nsvg__parseXML(input, svg_start, svg_end, svg_content, &ctx);
    if (ctx.text) svg_text_finish(&ctx);
    svg_resolve_clips(&ctx, p->image->shapes);
    for (SvgClip *mask = ctx.clips; mask; mask = mask->next) {
        if (!mask->mask || !mask->parser) continue;
        svg_resolve_clips(&ctx, mask->parser->image->shapes);
        /* A mask may be painted with a gradient that the document defines outside it. */
        NSVGgradientData **tail = &mask->parser->gradients;
        while (*tail) tail = &(*tail)->next;
        *tail = p->gradients;
        nsvg__createGradients(mask->parser);
        *tail = NULL;
    }
    nsvg__createGradients(p);
    for (NSVGshape *s = p->image->shapes; s; s = s->next) {
        SvgClip *mask = svg_named(&ctx, s->maskRef, true);
        if (!mask) continue;
        s->maskShapes = svg_copy_shapes(mask->parser->image->shapes, s->maskXform);
        if (!s->maskShapes) s->flags &= ~NSVG_FLAGS_VISIBLE;
    }
    while (ctx.clips) {
        SvgClip *clip = ctx.clips;
        ctx.clips = clip->next;
        if (clip->parser) nsvg__deleteParser(clip->parser);
        free(clip);
    }
    nsvg__scaleToViewbox(p, "px");
    NSVGimage *image = p->image;
    p->image = NULL;
    nsvg__deleteParser(p);
    return image;
}

/* An SVG file goes through the same parser as inline markup, so clips, masks and text work there too. */
static NSVGimage *svg_parse_file(KuiAppRec *app, const char *path) {
    size_t length = 0;
    char *data = SDL_LoadFile(path, &length); /* ends with a zero byte */
    NSVGimage *image = data ? svg_parse_parts(app, -1, data) : NULL;
    SDL_free(data);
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
