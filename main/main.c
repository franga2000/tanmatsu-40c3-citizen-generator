// 40C3 Citizen Generator: app_main, input handling and the UI.
//   browse : LEFT/RIGHT select layer (last two: BG COLOR, NAME), ENTER edit, ESC hide UI
//   edit   : see edit.c; ENTER leaves edit mode
//   ESC    : hides the UI; ESC again asks "ENTER to edit / ESC to exit"; ESC once more exits
//   hidden : ENTER brings the UI back
//   exit   : the character is autosaved and restored on the next start
//   CTRL+S then F1-F6 (a symbol key on the WHY2025 badge) saves a slot; the key alone loads it
//
// On a square screen (WHY2025 badge, 720x720) the character fills the screen and the UI is a bar at the bottom, as in the BadgeVMS app. On a wide screen (Tanmatsu, 800x480) the canvas is as tall as the screen and a panel with the layer list takes the rest.
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "bsp/device.h"
#include "bsp/display.h"
#include "bsp/input.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "nvs_flash.h"
#include "pax_gfx.h"
#include "pax_text.h"
#include "sdkconfig.h"

static const char* TAG = "40c3-citizen-generator";

#define REPEAT_DELAY_US  400000  // held arrow keys repeat (the keyboard itself sends no repeats)
#define REPEAT_PERIOD_US 70000
#define TOAST_US         2000000
#define PANEL_BG         0xD814161E
#define HIGHLIGHT        0xFFFF3C6E  // the web app's pink glow

#ifdef CONFIG_BSP_TARGET_WHY2025
#define SLOT_KEYS "a symbol key"
#else
#define SLOT_KEYS "F1-F6"
#endif

static void toast(citizen_t* a, const char* fmt, int slot) {
    snprintf(a->status, sizeof a->status, fmt, slot + 1);
    a->status_until = esp_timer_get_time() + TOAST_US;
}

// ---------------------------------------------------------------- drawing

static bool caret_on(void) {
    return (esp_timer_get_time() / 500000) % 2 == 0;
}

static bool status_on(const citizen_t* a) {
    return esp_timer_get_time() < a->status_until;
}

// Key help for the current state.
static int help_lines(const citizen_t* a, const char* out[3]) {
    if (a->save_armed) {
        out[0] = "SAVE: press " SLOT_KEYS;
        out[1] = "(press it again later to load)";
        return 2;
    }
    if (!a->editing) {
        out[0] = "LEFT/RIGHT layer   ENTER edit";
        out[1] = "CTRL+S save   " SLOT_KEYS " load   ESC hide UI";
        return 2;
    }
    if (a->sel == NAME_LAYER) {
        out[0] = "type name   BACKSPACE delete";
        out[1] = "ARROWS move   ENTER done";
        return 2;
    }
    if (a->moving) {
        out[0] = "ARROWS move   +/- zoom";
        out[1] = "SPACE change mode   ENTER done";
        return 2;
    }
    if (a->sel == BG_LAYER) {
        out[0] = "LEFT/RIGHT color   UP/DOWN hue";
        out[1] = "ENTER done";
        return 2;
    }
    out[0] = "LEFT/RIGHT asset   UP/DOWN hue";
    out[1] = "SPACE move mode   ENTER done";
    return 2;
}

// One line about the selected layer: mode, value, variant number, hue / position.
static void summary_line(citizen_t* a, char* out, size_t n, bool with_value) {
    char tmp[48];
    if (a->sel == NAME_LAYER) {
        if (a->editing)
            snprintf(out, n, "NAME: %s%s", a->ch.name, caret_on() ? "_" : " ");
        else
            snprintf(out, n, "NAME  %s", a->ch.name[0] ? a->ch.name : "(empty)");
        return;
    }
    citizen_part_t* p   = layer_part(&a->ch, a->sel);
    const char*     lbl = layer_label(a->sel);
    const char*     val = with_value ? variant_label(a->sel, p->v, tmp, sizeof tmp) : "";
    int             hue = p->h > 180 ? p->h - 360 : p->h;
    if (a->editing && a->moving)
        snprintf(out, n, "%s [MOVE]  x%+d y%+d  zoom %d%%", lbl, p->x, p->y, p->s);
    else
        snprintf(out, n, "%s%s  %s  %d/%d  hue %+d", lbl, a->editing ? " [CHANGE]" : "", val, p->v + 1, num_variants(a->sel), hue);
}

// Text no wider than max_w: the font size shrinks to fit.
static float fit_size(const char* s, float size, float max_w) {
    float w = pax_text_size(FONT, size, s).x;
    return w > max_w ? size * max_w / w : size;
}

// Square screens: a bar across the bottom (the BadgeVMS app's layout).
static void draw_bar(citizen_t* a, float w, float h) {
    const float u = h / 720;  // sizes as on the 720 px badge
    const float bar_h = 92 * u, top = h - bar_h;
    pax_draw_rect(a->fb, PANEL_BG, 0, top, w, bar_h);

    char line[96];
    summary_line(a, line, sizeof line, true);
    pax_center_text(a->fb, 0xFFFFFFFF, FONT, fit_size(line, 30 * u, w - 20), w / 2, top + 10 * u, line);

    const char* help[3];
    int         n = help_lines(a, help);
    char        msg[128];
    if (status_on(a) && !a->save_armed) {
        snprintf(msg, sizeof msg, "%s", a->status);
    } else {
        snprintf(msg, sizeof msg, "%s   %s", help[0], n > 1 ? help[1] : "");
    }
    pax_center_text(a->fb, 0xFFBEC8D2, FONT, fit_size(msg, 22 * u, w - 20), w / 2, top + 52 * u, msg);
}

// Wide screens: a panel right of the canvas with the layer list.
static void draw_panel(citizen_t* a, float px, float pw, float h) {
    pax_buf_t*  fb  = a->fb;
    const float pad = 10, row = 24, size = 18, small = 16;
    char        line[96], tmp[48];

    pax_draw_rect(fb, 0xFF14161E, px, 0, pw, h);
    const char* title = "40C3 Citizen Generator";
    pax_draw_text(fb, 0xFFFFFFFF, FONT, fit_size(title, 22, pw - 2 * pad), px + pad, pad, title);

    float y = pad + 34;
    for (int l = 0; l < NUM_LAYERS; l++, y += row) {
        bool sel = l == a->sel;
        if (sel) pax_draw_rect(fb, a->editing ? HIGHLIGHT : 0xFF3A3D4A, px + 4, y - 2, pw - 8, row);
        const char* val;
        if (l == NAME_LAYER) {
            bool typing = sel && a->editing;
            snprintf(tmp, sizeof tmp, "%s%s", a->ch.name[0] || typing ? a->ch.name : "(empty)", typing && caret_on() ? "_" : "");
            val = tmp;
        } else {
            val = variant_label(l, layer_part(&a->ch, l)->v, tmp, sizeof tmp);
        }
        pax_draw_text(fb, 0xFFFFFFFF, FONT, size, px + pad, y, layer_label(l));
        pax_right_text(fb, sel ? 0xFFFFFFFF : 0xFFBEC8D2, FONT, size, px + pw - pad, y, val);
    }

    // details of the selected layer (the value is in the list already)
    if (a->sel != NAME_LAYER) {
        summary_line(a, line, sizeof line, false);
        pax_draw_text(fb, 0xFFFFFFFF, FONT, fit_size(line, size, pw - 2 * pad), px + pad, y + 8, line);
    }

    const char* help[3];
    int         n  = help_lines(a, help);
    float       lh = small * 1.25f;
    y              = h - pad - lh * (n + 1);
    if (status_on(a)) pax_draw_text(fb, 0xFFFFE08A, FONT, small, px + pad, y, a->status);
    for (int i = 0; i < n; i++)
        pax_draw_text(fb, 0xFFBEC8D2, FONT, fit_size(help[i], small, pw - 2 * pad), px + pad, y + lh * (i + 1), help[i]);
}

static void draw_exit_prompt(citizen_t* a, float w, float h) {
    const float u = (h < w ? h : w) / 720;
    pax_draw_rect(a->fb, PANEL_BG, 40 * u, h / 2 - 60 * u, w - 80 * u, 120 * u);
    pax_center_text(a->fb, 0xFFFFFFFF, FONT, 32 * u, w / 2, h / 2 - 44 * u, "Press ENTER to edit");
    pax_center_text(a->fb, 0xFFFFFFFF, FONT, 32 * u, w / 2, h / 2 + 4 * u, "or ESC again to exit");
}

static void draw_frame(citizen_t* a) {
    float w = pax_buf_get_width(a->fb), h = pax_buf_get_height(a->fb);
    // The canvas is square and as tall as the screen; on a wide screen with the UI shown it moves left to make room for the panel.
    float side = h < w ? h : w, x0 = (w - side) / 2;
    bool  panel = a->ui_visible && w - side >= 200;
    if (panel) x0 = 0;

    citizen_box_t box[NUM_CATS];
    bool          placed[NUM_CATS];
    render_scene(a, x0, side, box, placed);
    if (a->ui_visible) {
        if (a->sel < NUM_CATS && placed[a->sel]) {
            const float S = side / CANVAS_W;
            pax_outline_rect(a->fb, HIGHLIGHT, x0 + box[a->sel].x * S, box[a->sel].y * S, box[a->sel].w * S, box[a->sel].h * S);
        }
        if (panel)
            draw_panel(a, x0 + side, w - side, h);
        else
            draw_bar(a, w, h);
    } else if (a->exit_prompt) {
        draw_exit_prompt(a, w, h);
    }
    pax_join();
    bsp_display_blit(0, 0, w, h, pax_buf_get_pixels(a->fb));
}

// ---------------------------------------------------------------- input

static void slot_key(citizen_t* a, int slot) {
    if (!a->dir) {
        toast(a, "No storage: cannot use slot %d", slot);
    } else if (a->save_armed) {
        toast(a, slot_save(a, slot) ? "Saved to slot %d" : "Could not save slot %d", slot);
    } else if (slot_load(a, slot)) {
        a->editing = a->moving = false;
        toast(a, "Loaded slot %d", slot);
    } else {
        toast(a, "Slot %d is empty", slot);
    }
    a->save_armed = false;
}

// Returns true when the user asked to leave.
static bool on_key(citizen_t* a, const citizen_key_t* k) {
    if (k->type == KEY_SLOT) {
        slot_key(a, k->slot);
        return false;
    }
    if (a->save_armed) {  // any other key cancels
        a->save_armed = false;
        return false;
    }
    if (!a->ui_visible) {
        if (k->repeat) return false;
        if (k->type == KEY_ENTER) {
            a->ui_visible  = true;
            a->exit_prompt = false;
        } else if (k->type == KEY_ESC) {
            if (a->exit_prompt) return true;
            a->exit_prompt = true;
        } else {
            a->exit_prompt = false;  // any other key dismisses the prompt
        }
        return false;
    }
    if (k->type == KEY_CHAR && k->ctrl && (k->ch == 's' || k->ch == 'S' || k->ch == 0x13)) {
        a->save_armed = true;
        return false;
    }
    if (k->type == KEY_ESC) {
        a->ui_visible  = false;
        a->exit_prompt = false;
    } else if (k->type == KEY_ENTER) {
        a->editing = !a->editing;
        a->moving  = false;
    } else if (a->editing) {
        edit_key(a, k);
    } else if (k->type == KEY_LEFT || k->type == KEY_RIGHT) {
        a->sel = (a->sel + (k->type == KEY_RIGHT ? 1 : NUM_LAYERS - 1)) % NUM_LAYERS;
    }
    return false;
}

// BSP event -> key. Space and backspace come as both a navigation and a keyboard event: the keyboard one is used.
static citizen_key_t translate(const bsp_input_event_t* e) {
    citizen_key_t k = {0};
    if (e->type == INPUT_EVENT_TYPE_NAVIGATION && e->args_navigation.state) {
        k.ctrl = e->args_navigation.modifiers & BSP_INPUT_MODIFIER_CTRL;
        switch (e->args_navigation.key) {
            case BSP_INPUT_NAVIGATION_KEY_LEFT:
                k.type = KEY_LEFT;
                break;
            case BSP_INPUT_NAVIGATION_KEY_RIGHT:
                k.type = KEY_RIGHT;
                break;
            case BSP_INPUT_NAVIGATION_KEY_UP:
                k.type = KEY_UP;
                break;
            case BSP_INPUT_NAVIGATION_KEY_DOWN:
                k.type = KEY_DOWN;
                break;
            case BSP_INPUT_NAVIGATION_KEY_RETURN:
                k.type = KEY_ENTER;
                break;
            case BSP_INPUT_NAVIGATION_KEY_ESC:
                k.type = KEY_ESC;
                break;
            case BSP_INPUT_NAVIGATION_KEY_F1:
            case BSP_INPUT_NAVIGATION_KEY_F2:
            case BSP_INPUT_NAVIGATION_KEY_F3:
            case BSP_INPUT_NAVIGATION_KEY_F4:
            case BSP_INPUT_NAVIGATION_KEY_F5:
            case BSP_INPUT_NAVIGATION_KEY_F6:
                k.type = KEY_SLOT;
                k.slot = e->args_navigation.key - BSP_INPUT_NAVIGATION_KEY_F1;
                break;
            default:
                break;
        }
    } else if (e->type == INPUT_EVENT_TYPE_KEYBOARD) {
        char c = e->args_keyboard.ascii;
        bool ctrl = e->args_keyboard.modifiers & BSP_INPUT_MODIFIER_CTRL;
        if (c == '\b' || (c >= 32 && c < 127) || (ctrl && c == 0x13)) {
            k.type = KEY_CHAR;
            k.ch   = c;
            k.ctrl = ctrl;
        }
    }
    return k;
}

static bsp_input_navigation_key_t nav_of(citizen_key_type_t t) {
    switch (t) {
        case KEY_LEFT:
            return BSP_INPUT_NAVIGATION_KEY_LEFT;
        case KEY_RIGHT:
            return BSP_INPUT_NAVIGATION_KEY_RIGHT;
        case KEY_UP:
            return BSP_INPUT_NAVIGATION_KEY_UP;
        case KEY_DOWN:
            return BSP_INPUT_NAVIGATION_KEY_DOWN;
        default:
            return BSP_INPUT_NAVIGATION_KEY_NONE;
    }
}

// ---------------------------------------------------------------- display

static bool display_init(pax_buf_t* fb) {
    size_t                     w, h;
    bsp_display_color_format_t fmt;
    bsp_display_endianness_t   endian;
    if (bsp_display_get_parameters(&w, &h, &fmt, &endian) != ESP_OK) return false;
    pax_buf_type_t type;
    switch (fmt) {
        case BSP_DISPLAY_COLOR_FORMAT_16_565RGB:
            type = PAX_BUF_16_565RGB;
            break;
        case BSP_DISPLAY_COLOR_FORMAT_24_888RGB:
            type = PAX_BUF_24_888RGB;
            break;
        default:
            ESP_LOGE(TAG, "unsupported display format %d", (int)fmt);
            return false;
    }
    pax_buf_init(fb, NULL, w, h, type);
    if (!pax_buf_get_pixels(fb)) return false;
    pax_buf_reversed(fb, endian == BSP_DISPLAY_ENDIAN_BIG);
    switch (bsp_display_get_default_rotation()) {
        case BSP_DISPLAY_ROTATION_90:
            pax_buf_set_orientation(fb, PAX_O_ROT_CCW);
            break;
        case BSP_DISPLAY_ROTATION_180:
            pax_buf_set_orientation(fb, PAX_O_ROT_HALF);
            break;
        case BSP_DISPLAY_ROTATION_270:
            pax_buf_set_orientation(fb, PAX_O_ROT_CW);
            break;
        default:
            break;
    }
    return true;
}

// ---------------------------------------------------------------- main loop

static void run(citizen_t* a, QueueHandle_t queue) {
    citizen_key_type_t held        = KEY_NONE;  // arrow key being auto-repeated
    int64_t            next_repeat = 0;
    bool               dirty = true, status_shown = false, caret = false, quit = false;
    while (!quit) {
        if (dirty) {
            draw_frame(a);
            dirty = false;
        }
        bool typing = a->ui_visible && a->editing && a->sel == NAME_LAYER;
        bool timed  = held != KEY_NONE || typing || status_shown;

        bsp_input_event_t e;
        if (xQueueReceive(queue, &e, pdMS_TO_TICKS(timed ? 30 : 1000)) == pdTRUE) {
            if (e.type == INPUT_EVENT_TYPE_NAVIGATION && !e.args_navigation.state && e.args_navigation.key == nav_of(held))
                held = KEY_NONE;
            citizen_key_t k = translate(&e);
            if (k.type != KEY_NONE) {
                if (nav_of(k.type) != BSP_INPUT_NAVIGATION_KEY_NONE) {
                    held        = k.type;
                    next_repeat = esp_timer_get_time() + REPEAT_DELAY_US;
                }
                quit  = on_key(a, &k);
                dirty = true;
            }
        }

        int64_t now = esp_timer_get_time();
        if (held != KEY_NONE && now >= next_repeat) {
            bool down = false;  // double-check, in case the release event was lost
            if (bsp_input_read_navigation_key(nav_of(held), &down) == ESP_OK && !down) {
                held = KEY_NONE;
            } else {
                citizen_key_t k = {.type = held, .repeat = true};
                quit            = quit || on_key(a, &k);
                next_repeat     = now + REPEAT_PERIOD_US;
                dirty           = true;
            }
        }
        bool status_now = status_on(a);
        if (status_now != status_shown) {
            status_shown = status_now;
            dirty        = true;
        }
        if (typing && caret_on() != caret) {
            caret = caret_on();
            dirty = true;
        }
    }
}

void app_main(void) {
    // The launcher keeps its settings (and the BSP the volume) in NVS: never erase it here.
    esp_err_t res = nvs_flash_init();
    if (res != ESP_OK) ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(res));

    bsp_configuration_t cfg = {.display = {.requested_color_format = BSP_DISPLAY_COLOR_FORMAT_16_565RGB, .num_fbs = 1}};
    static citizen_t    app;  // ~1 KiB, kept off the stack
    citizen_t*          a = &app;
    static pax_buf_t    fb;
    QueueHandle_t       queue = NULL;
    if (bsp_device_initialize(&cfg) != ESP_OK || !display_init(&fb) || bsp_input_get_queue(&queue) != ESP_OK) {
        ESP_LOGE(TAG, "BSP / display init failed");
        bsp_device_restart_to_launcher();
        return;
    }
    bsp_display_set_backlight_brightness(100);

    a->fb  = &fb;
    a->dir = save_dir_init();
    render_init(a);
    character_reset(&a->ch);
    autosave_load(a);  // keeps the defaults when there is no (valid) autosave
    a->ui_visible = true;

    run(a, queue);

    autosave_save(a);
    render_free(a);
    bsp_device_restart_to_launcher();
}
