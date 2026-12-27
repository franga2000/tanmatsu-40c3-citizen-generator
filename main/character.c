// The Character model: defaults, palette, validation, and what each layer is called.
#include <stdio.h>
#include <string.h>
#include "app.h"

const citizen_color_t CITIZEN_PALETTE[NUM_PALETTE] = {
    {"Dark", 0x03, 0x12, 0x02},   {"Neutral", 0xDF, 0xEE, 0xD5},    {"Primary", 0x75, 0xB5, 0x4B},
    {"Teal", 0x13, 0xAE, 0xA3},   {"Periwinkle", 0x99, 0x9F, 0xCD}, {"Lilac", 0xB7, 0x8F, 0xBF},
    {"Pink", 0xEB, 0x5D, 0x9D},   {"Coral", 0xEB, 0x6F, 0x83},      {"Orange", 0xF2, 0x89, 0x31},
    {"Yellow", 0xFA, 0xB9, 0x3E}, {"Sage", 0x7E, 0xAE, 0x83},       {"Forest", 0x3B, 0x58, 0x31},
    {"Taupe", 0xB6, 0x9D, 0x93},  {"Brown", 0x58, 0x47, 0x44},
};

int clampi(int v, int lo, int hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

void character_reset(citizen_character_t* c) {
    memset(c, 0, sizeof *c);
    c->magic = SAVE_MAGIC;
    for (int i = 0; i < NUM_CATS; i++) c->parts[i] = (citizen_part_t){CATS[i].start, 0, 0, 100, 0};
    c->bg = (citizen_part_t){0, 0, 0, 100, 0};
}

static int wrap_hue(int h) {
    return ((h % 360) + 360) % 360;
}

// A saved file may come from another build or be damaged: keep every index in range.
void character_sanitize(citizen_character_t* c) {
    for (int i = 0; i < NUM_CATS; i++) {
        citizen_part_t* p = &c->parts[i];
        p->v              = clampi(p->v, min_variant(i), CATS[i].nfiles - 1);
        p->x              = clampi(p->x, -MOVE_LIM, MOVE_LIM);
        p->y              = clampi(p->y, -MOVE_LIM, MOVE_LIM);
        p->s              = clampi(p->s, SCALE_MIN, SCALE_MAX);
        p->h              = wrap_hue(p->h);
    }
    c->bg.v           = clampi(c->bg.v, 0, NUM_PALETTE - 1);
    c->bg.h           = wrap_hue(c->bg.h);
    c->name[NAME_LEN] = 0;
    c->name_x         = clampi(c->name_x, -NAME_MOVE_LIM, NAME_MOVE_LIM);
    c->name_y         = clampi(c->name_y, -NAME_MOVE_LIM, NAME_MOVE_LIM);
}

citizen_part_t* layer_part(citizen_character_t* c, int layer) {
    return layer == BG_LAYER ? &c->bg : layer < NUM_CATS ? &c->parts[layer] : NULL;
}

int min_variant(int layer) {
    return layer < NUM_CATS && CATS[layer].optional ? -1 : 0;
}

int num_variants(int layer) {
    return layer == BG_LAYER ? NUM_PALETTE : CATS[layer].nfiles;
}

const char* layer_label(int layer) {
    return layer == NAME_LAYER ? "NAME" : layer == BG_LAYER ? "BG COLOR" : CATS[layer].label;
}

// "Head_Knight.png" -> "Knight"; palette colours by name.
const char* variant_label(int layer, int v, char* buf, size_t n) {
    if (layer == BG_LAYER) return CITIZEN_PALETTE[v].name;
    if (v < 0) return "none";
    const char* f  = CATS[layer].files[v].file;
    const char* us = strchr(f, '_');
    snprintf(buf, n, "%s", us ? us + 1 : f);
    char* dot = strrchr(buf, '.');
    if (dot) *dot = 0;
    return buf;
}
