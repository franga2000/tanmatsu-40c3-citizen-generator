// Editing the selected layer (UI is visible and edit mode is on):
//   part / BG  change: LEFT/RIGHT variant, UP/DOWN hue, SPACE -> move   (BG has no move mode)
//   part       move:   ARROWS translate, +/- zoom, SPACE -> change
//   NAME:      typing, BACKSPACE, ARROWS move the caption (no zoom, so + and - can be typed)
#include <string.h>
#include "app.h"

static void name_key(citizen_t* a, const citizen_key_t* k) {
    size_t n = strlen(a->ch.name);
    if (k->ch == '\b') {
        if (n) a->ch.name[n - 1] = 0;
    } else if (!k->ctrl && n < NAME_LEN && k->ch >= 32 && k->ch < 127) {
        a->ch.name[n]     = k->ch;
        a->ch.name[n + 1] = 0;
    }
}

static void cycle_variant(citizen_t* a, citizen_part_t* p, int dir) {
    int lo = min_variant(a->sel), n = num_variants(a->sel) - lo;
    p->v = ((p->v - lo + dir + n) % n) + lo;
}

void edit_key(citizen_t* a, const citizen_key_t* k) {
    bool left = k->type == KEY_LEFT, right = k->type == KEY_RIGHT;
    bool up = k->type == KEY_UP, down = k->type == KEY_DOWN;

    if (a->sel == NAME_LAYER) {
        if (left || right || up || down) {
            a->ch.name_x = clampi(a->ch.name_x + (right - left) * MOVE_STEP, -NAME_MOVE_LIM, NAME_MOVE_LIM);
            a->ch.name_y = clampi(a->ch.name_y + (down - up) * MOVE_STEP, -NAME_MOVE_LIM, NAME_MOVE_LIM);
        } else if (k->type == KEY_CHAR) {
            name_key(a, k);
        }
        return;
    }

    citizen_part_t* p = layer_part(&a->ch, a->sel);
    if (k->type == KEY_CHAR && k->ch == ' ') {
        if (a->sel != BG_LAYER) a->moving = !a->moving;
        return;
    }
    if (!a->moving) {
        if (left || right) cycle_variant(a, p, right ? 1 : -1);
        if (up || down) p->h = (p->h + (up ? HUE_STEP : 360 - HUE_STEP)) % 360;
        return;
    }
    if (left) p->x = clampi(p->x - MOVE_STEP, -MOVE_LIM, MOVE_LIM);
    if (right) p->x = clampi(p->x + MOVE_STEP, -MOVE_LIM, MOVE_LIM);
    if (up) p->y = clampi(p->y - MOVE_STEP, -MOVE_LIM, MOVE_LIM);
    if (down) p->y = clampi(p->y + MOVE_STEP, -MOVE_LIM, MOVE_LIM);
    if (k->type == KEY_CHAR && (k->ch == '+' || k->ch == '=')) p->s = clampi(p->s + SCALE_STEP, SCALE_MIN, SCALE_MAX);
    if (k->type == KEY_CHAR && (k->ch == '-' || k->ch == '_')) p->s = clampi(p->s - SCALE_STEP, SCALE_MIN, SCALE_MAX);
}
