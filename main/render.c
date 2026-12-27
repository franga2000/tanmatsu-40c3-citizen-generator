// Drawing the character: placement maths (port of layout() in the web app's app.js), PNG part images with hue shift, background colour and the name caption.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "esp_log.h"
#include "pax_codecs.h"
#include "pax_gfx.h"
#include "pax_text.h"

static const char* TAG = "40c3-citizen-generator";

// Hue rotation about the grey axis (the standard luminance-preserving matrix, same as CSS hue-rotate): greys and the artwork's lightness stay put, only the hue moves.
static void hue_matrix(int deg, float m[9]) {
    float rad = deg * (float)M_PI / 180.0f, c = cosf(rad), s = sinf(rad);
    m[0] = .213f + c * .787f - s * .213f;
    m[1] = .715f - c * .715f - s * .715f;
    m[2] = .072f - c * .072f + s * .928f;
    m[3] = .213f - c * .213f + s * .143f;
    m[4] = .715f + c * .285f + s * .140f;
    m[5] = .072f - c * .072f - s * .283f;
    m[6] = .213f - c * .213f - s * .787f;
    m[7] = .715f - c * .715f + s * .715f;
    m[8] = .072f + c * .928f + s * .072f;
}

static uint8_t hue_px(const float* m, int row, float r, float g, float b) {
    float v = m[row] * r + m[row + 1] * g + m[row + 2] * b;
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f);
}

// ARGB colour after the hue shift.
static pax_col_t hue_col(const float* m, uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    return ((pax_col_t)a << 24) | ((pax_col_t)hue_px(m, 0, r, g, b) << 16) | ((pax_col_t)hue_px(m, 3, r, g, b) << 8) |
           hue_px(m, 6, r, g, b);
}

void render_init(citizen_t* a) {
    // body & head first (everything else is placed relative to them), then the rest in list order
    int n = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < NUM_CATS; i++) {
            bool core = !strcmp(CATS[i].id, "body") || !strcmp(CATS[i].id, "head");
            if (core == (pass == 0)) a->eval_order[n++] = i;
        }
    for (int i = 0; i < NUM_CATS; i++) a->draw_order[i] = i;
    for (int i = 1; i < NUM_CATS; i++)  // insertion sort by z
        for (int j = i; j > 0 && CATS[a->draw_order[j]].z < CATS[a->draw_order[j - 1]].z; j--) {
            int t                = a->draw_order[j];
            a->draw_order[j]     = a->draw_order[j - 1];
            a->draw_order[j - 1] = t;
        }
    for (int i = 0; i < NUM_CATS; i++) a->img_v[i] = -2;  // -2: nothing loaded yet
}

static void drop_image(citizen_t* a, int ci) {
    if (a->img_ok[ci]) pax_buf_destroy(&a->img[ci]);
    a->img_ok[ci] = false;
}

void render_free(citizen_t* a) {
    for (int i = 0; i < NUM_CATS; i++) drop_image(a, i);
}

// Keep exactly one image per category: the one for the chosen variant and hue.
static void sync_image(citizen_t* a, int ci) {
    int v = a->ch.parts[ci].v, hue = a->ch.parts[ci].h;
    if (a->img_v[ci] == v && a->img_h[ci] == hue) return;
    drop_image(a, ci);
    a->img_v[ci] = v;
    a->img_h[ci] = hue;
    if (v < 0) return;

    const PartFile* pf = &CATS[ci].files[v];
    const char*     path = pf->file;
    memset(&a->img[ci], 0, sizeof a->img[ci]);
    a->img_ok[ci] = pax_decode_png_buf(&a->img[ci], pf->png, pf->png_end - pf->png, PAX_BUF_32_8888ARGB, 0);
    if (!a->img_ok[ci]) {
        ESP_LOGE(TAG, "cannot decode %s", path);
        return;
    }
    if (!hue) return;
    if (pax_buf_get_type(&a->img[ci]) != PAX_BUF_32_8888ARGB) {
        ESP_LOGW(TAG, "%s did not decode to ARGB, hue shift skipped", path);
        return;
    }
    float m[9];
    hue_matrix(hue, m);
    pax_col_t* px = pax_buf_get_pixels_rw(&a->img[ci]);
    size_t     n  = (size_t)pax_buf_get_width(&a->img[ci]) * pax_buf_get_height(&a->img[ci]);
    for (size_t i = 0; i < n; i++) {
        pax_col_t c = px[i];
        if (c >> 24) px[i] = hue_col(m, c >> 24, c >> 16, c >> 8, c);
    }
}

// Boxes in canvas units; placed[i] is false for "none".
static void layout(const citizen_t* a, citizen_box_t out[NUM_CATS], bool placed[NUM_CATS]) {
    citizen_box_t canvas = {0, 0, CANVAS_W, CANVAS_H};
    for (int i = 0; i < NUM_CATS; i++) placed[i] = false;
    for (int n = 0; n < NUM_CATS; n++) {
        int                   ci = a->eval_order[n];
        const Category*       c  = &CATS[ci];
        const citizen_part_t* p  = &a->ch.parts[ci];
        if (p->v < 0) continue;
        const PartFile* pf  = &c->files[p->v];
        int             ref = c->ref;
        float           at[2] = {c->at[0], c->at[1]}, pin[2] = {c->pin[0], c->pin[1]};
        for (int k = 0; k < c->nfits; k++) {
            const Fit* f = &c->fits[k];
            if (f->file != p->v) continue;
            if (f->has_ref) ref = f->ref;
            if (f->has_at) {
                at[0] = f->at[0];
                at[1] = f->at[1];
            }
            if (f->has_pin) {
                pin[0] = f->pin[0];
                pin[1] = f->pin[1];
            }
        }
        citizen_box_t r  = (ref >= 0 && placed[ref]) ? out[ref] : canvas;
        float         k  = p->s / 100.0f;
        float         bx = r.x + at[0] * r.w - pin[0] * pf->w;
        float         by = r.y + at[1] * r.h - pin[1] * pf->h;
        out[ci]          = (citizen_box_t){bx + pf->w / 2 - pf->w * k / 2 + p->x * CANVAS_UNIT, by + pf->h / 2 - pf->h * k / 2 + p->y * CANVAS_UNIT, pf->w * k, pf->h * k};
        placed[ci]       = true;
    }
}

// Text with a dark outline so it reads on top of the artwork. Centred on x, top at y.
static void draw_text_outlined(pax_buf_t* fb, const pax_font_t* font, float size, float x, float y, const char* s) {
    for (int dy = -2; dy <= 2; dy += 2)
        for (int dx = -2; dx <= 2; dx += 2)
            if (dx || dy) pax_center_text(fb, 0xFF1E1E28, font, size, x + dx, y + dy, s);
    pax_center_text(fb, 0xFFFFFFFF, font, size, x, y, s);
}

void render_scene(citizen_t* a, float x0, float side, citizen_box_t box[NUM_CATS], bool placed[NUM_CATS]) {
    const float S = side / CANVAS_W;

    float m[9];
    hue_matrix(a->ch.bg.h, m);
    const citizen_color_t* bg = &CITIZEN_PALETTE[a->ch.bg.v];
    pax_background(a->fb, hue_col(m, 0xFF, bg->r, bg->g, bg->b));

    layout(a, box, placed);
    for (int n = 0; n < NUM_CATS; n++) {
        int ci = a->draw_order[n];
        if (!placed[ci]) continue;
        sync_image(a, ci);
        if (!a->img_ok[ci]) continue;
        float x = x0 + box[ci].x * S, y = box[ci].y * S, w = box[ci].w * S, h = box[ci].h * S;
        // The PNGs are rasterised for a CANVAS_PX canvas: where that is the screen size and the zoom 100%, draw 1:1 on whole pixels (pax's fast path).
        if (fabsf(w - pax_buf_get_width(&a->img[ci])) < 1 && fabsf(h - pax_buf_get_height(&a->img[ci])) < 1)
            pax_draw_image(a->fb, &a->img[ci], roundf(x), roundf(y));
        else
            pax_draw_image_sized(a->fb, &a->img[ci], x, y, w, h);
    }

    if (a->ch.name[0]) {
        // A 72px caption with its baseline at 590/720 of the canvas, as in the BadgeVMS app.
        const pax_font_t* font = FONT;
        float             size = side * 72 / 720, w = pax_text_size(font, size, a->ch.name).x;
        if (w > side - 40) size *= (side - 40) / w;
        const float unit = S * CANVAS_UNIT;  // px per move step, like the parts
        draw_text_outlined(a->fb, font, size, x0 + side / 2 + a->ch.name_x * unit, side * 590 / 720 - size * 0.8f + a->ch.name_y * unit, a->ch.name);
    }
}
