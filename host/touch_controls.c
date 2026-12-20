/*
 * host/touch_controls.c -- Native Android OpenGL ES 3.0 on-screen virtual DS
 * controller for Galaxy Z Fold and Android phones.
 *
 * Maps virtual presses to the default SDL scancodes read by engine/platform
 * (k_default_keymap in engine/platform/platform.c), while leaving non-control
 * touches free to act as the Nintendo DS bottom-screen stylus.
 */

#if defined(__ANDROID__)

#include "touch_controls.h"
#include "imgui_overlay.h"
#include "pokebw_settings.h"

#include <GLES3/gl3.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum {
    VPAD_UP     = 1u << 0,
    VPAD_DOWN   = 1u << 1,
    VPAD_LEFT   = 1u << 2,
    VPAD_RIGHT  = 1u << 3,
    VPAD_A      = 1u << 4,
    VPAD_B      = 1u << 5,
    VPAD_X      = 1u << 6,
    VPAD_Y      = 1u << 7,
    VPAD_L      = 1u << 8,
    VPAD_R      = 1u << 9,
    VPAD_START  = 1u << 10,
    VPAD_SELECT = 1u << 11,
};

enum {
    FINGER_ROLE_STYLUS  = 0,
    FINGER_ROLE_VPAD    = 1,
    FINGER_ROLE_TOGGLE  = 2,
    FINGER_ROLE_MENU    = 3,
    FINGER_ROLE_FF      = 4,
    FINGER_ROLE_PIP     = 5,
    FINGER_ROLE_PIP_BTN = 6,
};

typedef struct {
    SDL_FingerID id;
    int active;
    int role;
    float nx;
    float ny;
} TouchFinger;

typedef struct {
    float cx, cy, r;
} CircleGeom;

typedef struct {
    float cx, cy, hw, hh;
} RectGeom;

typedef struct {
    float ww, wh;
    CircleGeom dpad;
    CircleGeom face[4]; /* 0:A, 1:B, 2:X, 3:Y */
    RectGeom l_btn;
    RectGeom r_btn;
    RectGeom select_btn;
    RectGeom start_btn;
    RectGeom rail_bg;
    RectGeom toggle_btn;
    RectGeom pip_btn;
    RectGeom ff_btn;
    RectGeom menu_btn;
} TouchLayout;

typedef struct {
    float x, y;
    float r, g, b, a;
} TouchVertex;

#define MAX_FINGERS 10
#define MAX_VERTS   24576

static TouchFinger g_fingers[MAX_FINGERS];
static unsigned g_pad_mask = 0;
static int g_last_down_claimed = 0;
static int g_last_up_claimed = 0;
static int g_hw_mouse_active = 0;
static int g_stylus_release_frames = 0;
static float g_stylus_last_nx = -1.0f;
static float g_stylus_last_ny = -1.0f;
static int g_in_battle = 0;
static int g_battle_touch_visible = 0;

static float g_win_w = 1080.0f;
static float g_win_h = 1920.0f;
static float g_pix_w = 1080.0f;
static float g_pix_h = 1920.0f;
static SDL_Rect g_safe = { 0, 0, 1080, 1920 };

/* GLES3 rendering state */
static GLuint g_prog = 0;
static GLuint g_vao = 0;
static GLuint g_vbo = 0;
static int g_gl_failed = 0;
static TouchVertex g_verts[MAX_VERTS];
static int g_vert_count = 0;

static void update_window_metrics(SDL_Window *win)
{
    int ww = 0, wh = 0, pw = 0, ph = 0;
    SDL_Rect safe;

    if (win == NULL) {
        return;
    }
    if (SDL_GetWindowSize(win, &ww, &wh) && ww > 0 && wh > 0) {
        g_win_w = (float)ww;
        g_win_h = (float)wh;
        if (SDL_GetWindowSizeInPixels(win, &pw, &ph) && pw > 0 && ph > 0) {
            g_pix_w = (float)pw;
            g_pix_h = (float)ph;
        } else {
            g_pix_w = g_win_w;
            g_pix_h = g_win_h;
        }
        if (SDL_GetWindowSafeArea(win, &safe) && safe.w > 0 && safe.h > 0) {
            int x0 = safe.x < 0 ? 0 : safe.x;
            int y0 = safe.y < 0 ? 0 : safe.y;
            int x1 = safe.x + safe.w;
            int y1 = safe.y + safe.h;
            if (x1 > ww) x1 = ww;
            if (y1 > wh) y1 = wh;
            if (x1 > x0 && y1 > y0) {
                g_safe.x = x0;
                g_safe.y = y0;
                g_safe.w = x1 - x0;
                g_safe.h = y1 - y0;
            } else {
                g_safe.x = 0;
                g_safe.y = 0;
                g_safe.w = ww;
                g_safe.h = wh;
            }
        } else {
            g_safe.x = 0;
            g_safe.y = 0;
            g_safe.w = ww;
            g_safe.h = wh;
        }
    }
}

static void compute_layout(TouchLayout *L)
{
    const PokebwSettings *cfg = host_settings_get();
    float sx = (float)g_safe.x;
    float sy = (float)g_safe.y;
    float sw = (float)g_safe.w;
    float sh = (float)g_safe.h;
    float u = sw < sh ? sw : sh;
    float sc = (float)cfg->touch_scale / 100.0f;
    float margin = u * 0.032f;
    float dpad_r;
    float btn_r;
    float face_step;
    float face_cx, face_cy;
    float row_hh;
    float row_cy;
    float dpad_right;
    float face_left;
    float span_x0;
    float span_x1;
    float span_w;
    float gap;
    float pill_w;
    float pill_hw;
    float row_w;
    float start_x;
    float step;

    if (sc < 0.70f) sc = 0.70f;
    if (sc > 1.40f) sc = 1.40f;

    dpad_r = u * 0.155f * sc;
    btn_r = u * 0.066f * sc;
    face_step = btn_r * 1.96f;
    row_hh = u * 0.032f * sc;
    if (row_hh < u * 0.024f) row_hh = u * 0.024f;
    if (row_hh > u * 0.042f) row_hh = u * 0.042f;
    row_cy = sy + sh - margin - row_hh;

    L->ww = g_win_w;
    L->wh = g_win_h;

    dpad_right = sx + margin + 2.0f * dpad_r;
    face_left = sx + sw - margin - 2.0f * (face_step + btn_r);
    span_x0 = dpad_right + u * 0.016f;
    span_x1 = face_left - u * 0.016f;
    span_w = span_x1 - span_x0;

    if (span_w >= u * 0.30f) {
        /* Standard / Landscape / Fold Unfolded: 4 pills centered between D-Pad and A/B/X/Y */
        L->dpad.cx = sx + margin + dpad_r;
        L->dpad.cy = sy + sh - margin - dpad_r;
        L->dpad.r = dpad_r;

        face_cx = sx + sw - margin - face_step - btn_r;
        face_cy = sy + sh - margin - face_step - btn_r;

        gap = fmaxf(5.0f, fminf(span_w * 0.024f, u * 0.016f));
        pill_w = fminf((span_w - 3.0f * gap) / 4.0f, u * 0.120f * sc);
        pill_hw = pill_w * 0.5f;
        row_w = 4.0f * pill_w + 3.0f * gap;
        start_x = (span_x0 + span_x1) * 0.5f - row_w * 0.5f;
    } else {
        /* Narrow Portrait Fallback: full-width bottom 4-pill row with D-Pad & A/B/X/Y lifted above */
        float full_w = fmaxf(64.0f, sw - 2.0f * margin);
        float pad_base_y = row_cy - row_hh - u * 0.024f;

        gap = fmaxf(4.0f, full_w * 0.016f);
        pill_w = fminf((full_w - 3.0f * gap) / 4.0f, u * 0.14f * sc);
        pill_hw = pill_w * 0.5f;
        row_w = 4.0f * pill_w + 3.0f * gap;
        start_x = sx + sw * 0.5f - row_w * 0.5f;

        L->dpad.cx = sx + margin + dpad_r;
        L->dpad.cy = pad_base_y - dpad_r;
        L->dpad.r = dpad_r;

        face_cx = sx + sw - margin - face_step - btn_r;
        face_cy = pad_base_y - face_step - btn_r;
    }

    /* A/B/X/Y diamond (Nintendo DS layout) */
    L->face[0] = (CircleGeom){ face_cx + face_step, face_cy, btn_r }; /* A (right)  */
    L->face[1] = (CircleGeom){ face_cx, face_cy + face_step, btn_r }; /* B (bottom) */
    L->face[2] = (CircleGeom){ face_cx, face_cy - face_step, btn_r }; /* X (top)    */
    L->face[3] = (CircleGeom){ face_cx - face_step, face_cy, btn_r }; /* Y (left)   */

    /* Bottom row: L, SEL, STA, R */
    step = pill_w + gap;
    L->l_btn      = (RectGeom){ start_x + 0.0f * step + pill_hw, row_cy, pill_hw, row_hh };
    L->select_btn = (RectGeom){ start_x + 1.0f * step + pill_hw, row_cy, pill_hw, row_hh };
    L->start_btn  = (RectGeom){ start_x + 2.0f * step + pill_hw, row_cy, pill_hw, row_hh };
    L->r_btn      = (RectGeom){ start_x + 3.0f * step + pill_hw, row_cy, pill_hw, row_hh };

    /* Right-side vertical utility column cleanly between top badge/HUD and A/B/X/Y */
    {
        float top_guard = sy + margin + u * 0.085f;
        float bot_guard = face_cy - face_step - btn_r - u * 0.022f;
        float avail_h = bot_guard - top_guard;
        float rail_hw = fmaxf(22.0f, fminf(u * 0.029f * sc, 54.0f));
        float slot_hh;
        float slot_hw;
        float slot_gap;
        float rail_step;
        float rail_hh;
        float rail_cx;
        float rail_cy;

        if (avail_h > 48.0f && rail_hw * 8.60f > avail_h) {
            rail_hw = fmaxf(16.0f, avail_h / 8.60f);
        }
        slot_hh = rail_hw * 0.90f;
        slot_hw = rail_hw * 0.88f;
        slot_gap = slot_hh * 0.26f;
        rail_step = 2.0f * slot_hh + slot_gap;
        rail_hh = 1.5f * rail_step + slot_hh + rail_hw * 0.34f;
        rail_cx = sx + sw - margin * 0.45f - rail_hw;
        rail_cy = (top_guard + bot_guard) * 0.5f;
        if (rail_cy < top_guard + rail_hh) {
            rail_cy = top_guard + rail_hh;
        }

        L->rail_bg    = (RectGeom){ rail_cx, rail_cy, rail_hw, rail_hh };
        L->menu_btn   = (RectGeom){ rail_cx, rail_cy - 1.5f * rail_step, slot_hw, slot_hh };
        L->ff_btn     = (RectGeom){ rail_cx, rail_cy - 0.5f * rail_step, slot_hw, slot_hh };
        L->pip_btn    = (RectGeom){ rail_cx, rail_cy + 0.5f * rail_step, slot_hw, slot_hh };
        L->toggle_btn = (RectGeom){ rail_cx, rail_cy + 1.5f * rail_step, slot_hw, slot_hh };
    }
}

static int hit_rect(const RectGeom *r, float x, float y, float pad)
{
    return x >= r->cx - r->hw - pad && x <= r->cx + r->hw + pad &&
           y >= r->cy - r->hh - pad && y <= r->cy + r->hh + pad;
}

static int hit_rail_slot(const TouchLayout *L, float x, float y)
{
    float pad_x = 12.0f;
    float pad_y = 8.0f;
    float centers[4];
    int best = 0;
    float best_d;
    int i;

    if (x < L->rail_bg.cx - L->rail_bg.hw - pad_x ||
        x > L->rail_bg.cx + L->rail_bg.hw + pad_x ||
        y < L->rail_bg.cy - L->rail_bg.hh - pad_y ||
        y > L->rail_bg.cy + L->rail_bg.hh + pad_y) {
        return -1;
    }

    centers[0] = L->menu_btn.cy;
    centers[1] = L->ff_btn.cy;
    centers[2] = L->pip_btn.cy;
    centers[3] = L->toggle_btn.cy;
    best_d = fabsf(y - centers[0]);
    for (i = 1; i < 4; i++) {
        float d = fabsf(y - centers[i]);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

static int hit_circle(const CircleGeom *c, float x, float y, float scale)
{
    float dx = x - c->cx;
    float dy = y - c->cy;
    float rr = c->r * scale;
    return dx * dx + dy * dy <= rr * rr;
}

static unsigned eval_dpad_dir(const CircleGeom *dpad, float x, float y)
{
    float dx = x - dpad->cx;
    float dy = y - dpad->cy;
    float dist = sqrtf(dx * dx + dy * dy);
    unsigned mask = 0;

    if (dist < dpad->r * 0.20f) {
        return 0;
    }
    /* Allow clean 8-way diagonals with slight deadzone bias */
    if (dy < -dist * 0.36f) mask |= VPAD_UP;
    if (dy >  dist * 0.36f) mask |= VPAD_DOWN;
    if (dx < -dist * 0.36f) mask |= VPAD_LEFT;
    if (dx >  dist * 0.36f) mask |= VPAD_RIGHT;
    return mask;
}

static int point_hits_vpad(const TouchLayout *L, float x, float y)
{
    int i;

    if (hit_circle(&L->dpad, x, y, 1.25f)) {
        return 1;
    }
    for (i = 0; i < 4; i++) {
        if (hit_circle(&L->face[i], x, y, 1.20f)) {
            return 1;
        }
    }
    if (hit_rect(&L->l_btn, x, y, 10.0f) || hit_rect(&L->r_btn, x, y, 10.0f) ||
        hit_rect(&L->select_btn, x, y, 10.0f) || hit_rect(&L->start_btn, x, y, 10.0f)) {
        return 1;
    }
    return 0;
}

static int effective_touch_visible(void)
{
    if (g_in_battle) {
        return g_battle_touch_visible != 0;
    }
    return host_settings_get()->touch_visible != 0;
}

static void recompute_pad_mask(void)
{
    TouchLayout L;
    unsigned mask = 0;
    int i;

    if (!effective_touch_visible() || host_imgui_is_open()) {
        g_pad_mask = 0;
        return;
    }
    compute_layout(&L);

    for (i = 0; i < MAX_FINGERS; i++) {
        float x, y;
        int j;
        static const unsigned face_bits[4] = { VPAD_A, VPAD_B, VPAD_X, VPAD_Y };

        if (!g_fingers[i].active || g_fingers[i].role != FINGER_ROLE_VPAD) {
            continue;
        }
        x = g_fingers[i].nx * L.ww;
        y = g_fingers[i].ny * L.wh;

        if (hit_circle(&L.dpad, x, y, 1.35f)) {
            mask |= eval_dpad_dir(&L.dpad, x, y);
        }
        for (j = 0; j < 4; j++) {
            if (hit_circle(&L.face[j], x, y, 1.25f)) {
                mask |= face_bits[j];
            }
        }
        if (hit_rect(&L.l_btn, x, y, 12.0f))      mask |= VPAD_L;
        if (hit_rect(&L.r_btn, x, y, 12.0f))      mask |= VPAD_R;
        if (hit_rect(&L.select_btn, x, y, 12.0f)) mask |= VPAD_SELECT;
        if (hit_rect(&L.start_btn, x, y, 12.0f))  mask |= VPAD_START;
    }
    g_pad_mask = mask;
}

static int stylus_finger_index(void)
{
    int i;
    for (i = 0; i < MAX_FINGERS; i++) {
        if (g_fingers[i].active && g_fingers[i].role == FINGER_ROLE_STYLUS) {
            return i;
        }
    }
    return -1;
}

void host_touch_on_event(const SDL_Event *ev)
{
    TouchLayout L;
    int i, slot = -1;
    float x, y;

    if (ev == NULL) {
        return;
    }
    switch (ev->type) {
    case SDL_EVENT_MOUSE_MOTION:
        if (ev->motion.which != SDL_TOUCH_MOUSEID) {
            g_hw_mouse_active = 1;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (ev->button.which != SDL_TOUCH_MOUSEID) {
            g_hw_mouse_active = 1;
        }
        break;
    case SDL_EVENT_FINGER_DOWN: {
        SDL_Window *w = SDL_GetWindowFromID(ev->tfinger.windowID);
        g_hw_mouse_active = 0;
        if (w != NULL) {
            update_window_metrics(w);
        }
        compute_layout(&L);
        x = ev->tfinger.x * L.ww;
        y = ev->tfinger.y * L.wh;

        for (i = 0; i < MAX_FINGERS; i++) {
            if (g_fingers[i].active && g_fingers[i].id == ev->tfinger.fingerID) {
                slot = i;
                break;
            }
            if (!g_fingers[i].active && slot < 0) {
                slot = i;
            }
        }
        if (slot < 0) {
            return;
        }
        g_fingers[slot].id = ev->tfinger.fingerID;
        g_fingers[slot].active = 1;
        g_fingers[slot].nx = ev->tfinger.x;
        g_fingers[slot].ny = ev->tfinger.y;

        if (host_imgui_is_open()) {
            g_fingers[slot].role = FINGER_ROLE_STYLUS;
            g_last_down_claimed = 0;
        } else if (host_imgui_point_in_pip(x, y)) {
            g_fingers[slot].role = FINGER_ROLE_PIP;
            g_last_down_claimed = 1;
        } else {
            int rail_slot = hit_rail_slot(&L, x, y);
            if (rail_slot == 0) {
                g_fingers[slot].role = FINGER_ROLE_MENU;
                host_imgui_toggle();
                g_last_down_claimed = 1;
            } else if (rail_slot == 1) {
                PokebwSettings *cfg = host_settings_get();
                g_fingers[slot].role = FINGER_ROLE_FF;
                cfg->fast_forward = !cfg->fast_forward;
                g_last_down_claimed = 1;
            } else if (rail_slot == 2) {
                PokebwSettings *cfg = host_settings_get();
                g_fingers[slot].role = FINGER_ROLE_PIP_BTN;
                if (cfg->pip_enabled == 0 || cfg->pip_collapsed != 0) {
                    cfg->pip_enabled = 1;
                    cfg->pip_collapsed = 0;
                } else {
                    cfg->pip_collapsed = 1;
                }
                host_settings_save();
                g_last_down_claimed = 1;
            } else if (rail_slot == 3) {
                g_fingers[slot].role = FINGER_ROLE_TOGGLE;
                if (g_in_battle) {
                    g_battle_touch_visible = !g_battle_touch_visible;
                } else {
                    PokebwSettings *cfg = host_settings_get();
                    cfg->touch_visible = !cfg->touch_visible;
                    host_settings_save();
                }
                g_last_down_claimed = 1;
            } else if (effective_touch_visible() && point_hits_vpad(&L, x, y)) {
                g_fingers[slot].role = FINGER_ROLE_VPAD;
                g_last_down_claimed = 1;
            } else {
                g_fingers[slot].role = FINGER_ROLE_STYLUS;
                g_last_down_claimed = 0;
                g_stylus_last_nx = ev->tfinger.x;
                g_stylus_last_ny = ev->tfinger.y;
                g_stylus_release_frames = 0;
            }
        }
        recompute_pad_mask();
        break;
    }
    case SDL_EVENT_FINGER_MOTION:
        g_hw_mouse_active = 0;
        for (i = 0; i < MAX_FINGERS; i++) {
            if (g_fingers[i].active && g_fingers[i].id == ev->tfinger.fingerID) {
                g_fingers[i].nx = ev->tfinger.x;
                g_fingers[i].ny = ev->tfinger.y;
                if (g_fingers[i].role == FINGER_ROLE_VPAD) {
                    recompute_pad_mask();
                } else if (g_fingers[i].role == FINGER_ROLE_STYLUS) {
                    g_stylus_last_nx = ev->tfinger.x;
                    g_stylus_last_ny = ev->tfinger.y;
                }
                break;
            }
        }
        break;
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        g_hw_mouse_active = 0;
        for (i = 0; i < MAX_FINGERS; i++) {
            if (g_fingers[i].active && g_fingers[i].id == ev->tfinger.fingerID) {
                g_last_up_claimed = (g_fingers[i].role != FINGER_ROLE_STYLUS);
                if (g_fingers[i].role == FINGER_ROLE_STYLUS && ev->type == SDL_EVENT_FINGER_UP) {
                    g_stylus_last_nx = ev->tfinger.x;
                    g_stylus_last_ny = ev->tfinger.y;
                    g_stylus_release_frames = 3;
                }
                g_fingers[i].active = 0;
                recompute_pad_mask();
                break;
            }
        }
        break;
    default:
        break;
    }
}

int host_touch_should_swallow_event(const SDL_Event *ev)
{
    TouchLayout L;

    if (ev == NULL) {
        return 0;
    }
    if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN && ev->button.which == SDL_TOUCH_MOUSEID) {
        if (host_imgui_is_open()) {
            g_last_down_claimed = 0;
            return 0;
        }
        if (g_last_down_claimed) {
            g_last_down_claimed = 0;
            return 1;
        }
        compute_layout(&L);
        if (host_imgui_point_in_pip(ev->button.x, ev->button.y) ||
            hit_rail_slot(&L, ev->button.x, ev->button.y) >= 0 ||
            (effective_touch_visible() && point_hits_vpad(&L, ev->button.x, ev->button.y))) {
            return 1;
        }
    } else if (ev->type == SDL_EVENT_MOUSE_BUTTON_UP && ev->button.which == SDL_TOUCH_MOUSEID) {
        if (g_last_up_claimed && stylus_finger_index() < 0) {
            g_last_up_claimed = 0;
            return 1;
        }
    } else if (ev->type == SDL_EVENT_MOUSE_MOTION && ev->motion.which == SDL_TOUCH_MOUSEID) {
        if (stylus_finger_index() < 0) {
            return 1;
        }
    }
    return 0;
}

int host_touch_override_mouse_state(Uint32 *buttons, float *x, float *y)
{
    int stylus;

    if (host_imgui_is_open()) {
        if (buttons != NULL) *buttons = 0;
        if (x != NULL) *x = -1.0f;
        if (y != NULL) *y = -1.0f;
        return 1;
    }
    if (g_hw_mouse_active) {
        return 0;
    }
    stylus = stylus_finger_index();
    if (stylus >= 0) {
        g_stylus_release_frames = 0;
        if (buttons != NULL) {
            *buttons = SDL_BUTTON_LMASK;
        }
        if (x != NULL) {
            *x = g_fingers[stylus].nx * g_win_w;
        }
        if (y != NULL) {
            *y = g_fingers[stylus].ny * g_win_h;
        }
        return 1;
    }
    if (g_stylus_release_frames > 0 && g_stylus_last_nx >= 0.0f && g_stylus_last_ny >= 0.0f) {
        g_stylus_release_frames--;
        if (buttons != NULL) {
            *buttons = 0;
        }
        if (x != NULL) {
            *x = g_stylus_last_nx * g_win_w;
        }
        if (y != NULL) {
            *y = g_stylus_last_ny * g_win_h;
        }
        return 1;
    }
    if (buttons != NULL) {
        *buttons = 0;
    }
    if (x != NULL) {
        *x = -1.0f;
    }
    if (y != NULL) {
        *y = -1.0f;
    }
    return 1;
}

void host_touch_get_insets(int out5[5])
{
    TouchLayout L;
    float sx_pix, sy_pix;
    float left_x1, right_x0, rail_left, row_top, bot_y0;

    if (out5 == NULL) {
        return;
    }
    out5[0] = out5[1] = out5[2] = out5[3] = out5[4] = 0;
    if (host_imgui_is_open() || g_win_w <= 0.0f || g_win_h <= 0.0f) {
        return;
    }
    compute_layout(&L);
    sx_pix = g_pix_w / g_win_w;
    sy_pix = g_pix_h / g_win_h;
    rail_left = L.rail_bg.cx - L.rail_bg.hw - 4.0f;

    if (!effective_touch_visible()) {
        /* Utility rail remains on the right side even when controller is hidden */
        if (L.ww - rail_left > 0.0f) {
            out5[1] = (int)ceilf((L.ww - rail_left) * sx_pix);
        }
        return;
    }

    /* Bottom-center 4-pill bar (L, SEL, STA, R) */
    row_top = L.l_btn.cy - L.l_btn.hh - 4.0f;
    if (L.wh - row_top > 0.0f) {
        out5[4] = (int)ceilf((L.wh - row_top) * sy_pix);
    }

    left_x1 = L.dpad.cx + L.dpad.r + 6.0f;
    right_x0 = fminf(L.face[3].cx - L.face[3].r - 6.0f, rail_left);
    bot_y0 = fminf(L.dpad.cy - L.dpad.r, L.face[2].cy - L.face[2].r) - 6.0f;
    if (row_top < bot_y0) {
        bot_y0 = row_top;
    }

    if (left_x1 > 0.0f) {
        out5[0] = (int)ceilf(left_x1 * sx_pix);
    }
    if (L.ww - right_x0 > 0.0f) {
        out5[1] = (int)ceilf((L.ww - right_x0) * sx_pix);
    }
    if (L.wh - bot_y0 > 0.0f) {
        out5[3] = (int)ceilf((L.wh - bot_y0) * sy_pix);
    }
}

void host_touch_set_battle(int in_battle)
{
    int next = in_battle ? 1 : 0;
    int i;

    if (next == g_in_battle) {
        return;
    }
    g_in_battle = next;
    if (g_in_battle) {
        g_battle_touch_visible = 0;
    }
    /* Release any held virtual-pad fingers cleanly so no button sticks across
     * battle entry/exit and lifting them still swallows the finger-up event. */
    for (i = 0; i < MAX_FINGERS; i++) {
        if (g_fingers[i].active && g_fingers[i].role == FINGER_ROLE_VPAD) {
            g_fingers[i].role = FINGER_ROLE_TOGGLE;
        }
    }
    recompute_pad_mask();
}

void host_touch_sync_visible(int visible)
{
    if (g_in_battle) {
        g_battle_touch_visible = visible ? 1 : 0;
        recompute_pad_mask();
    }
}

void host_touch_apply_keys(bool *keys, int numkeys)
{
    unsigned m = g_pad_mask;

    if (keys == NULL || m == 0 || host_imgui_is_open() || !effective_touch_visible()) {
        return;
    }
    if ((m & VPAD_UP)     && SDL_SCANCODE_UP        < numkeys) keys[SDL_SCANCODE_UP] = true;
    if ((m & VPAD_DOWN)   && SDL_SCANCODE_DOWN      < numkeys) keys[SDL_SCANCODE_DOWN] = true;
    if ((m & VPAD_LEFT)   && SDL_SCANCODE_LEFT      < numkeys) keys[SDL_SCANCODE_LEFT] = true;
    if ((m & VPAD_RIGHT)  && SDL_SCANCODE_RIGHT     < numkeys) keys[SDL_SCANCODE_RIGHT] = true;
    if ((m & VPAD_A)      && SDL_SCANCODE_X         < numkeys) keys[SDL_SCANCODE_X] = true;
    if ((m & VPAD_B)      && SDL_SCANCODE_Z         < numkeys) keys[SDL_SCANCODE_Z] = true;
    if ((m & VPAD_X)      && SDL_SCANCODE_S         < numkeys) keys[SDL_SCANCODE_S] = true;
    if ((m & VPAD_Y)      && SDL_SCANCODE_A         < numkeys) keys[SDL_SCANCODE_A] = true;
    if ((m & VPAD_L)      && SDL_SCANCODE_Q         < numkeys) keys[SDL_SCANCODE_Q] = true;
    if ((m & VPAD_R)      && SDL_SCANCODE_E         < numkeys) keys[SDL_SCANCODE_E] = true;
    if ((m & VPAD_START)  && SDL_SCANCODE_RETURN    < numkeys) keys[SDL_SCANCODE_RETURN] = true;
    if ((m & VPAD_SELECT) && SDL_SCANCODE_BACKSPACE < numkeys) keys[SDL_SCANCODE_BACKSPACE] = true;
}

/* ------------------------------------------------------------------ */
/* OpenGL ES 3.0 2D geometry batching                                  */
/* ------------------------------------------------------------------ */

static GLuint compile_shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    GLint ok = 0;

    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "eidos: touch shader compile error: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static int ensure_gl(void)
{
    static const char *vs_src =
        "#version 300 es\n"
        "layout(location = 0) in vec2 aPos;\n"
        "layout(location = 1) in vec4 aColor;\n"
        "out vec4 vColor;\n"
        "void main() {\n"
        "    vColor = aColor;\n"
        "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
        "}\n";
    static const char *fs_src =
        "#version 300 es\n"
        "precision mediump float;\n"
        "in vec4 vColor;\n"
        "out vec4 fragColor;\n"
        "void main() {\n"
        "    fragColor = vColor;\n"
        "}\n";
    GLuint vs, fs;
    GLint ok = 0;

    if (g_gl_failed) {
        return 0;
    }
    if (g_prog != 0) {
        return 1;
    }
    vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (vs == 0 || fs == 0) {
        if (vs != 0) glDeleteShader(vs);
        if (fs != 0) glDeleteShader(fs);
        g_gl_failed = 1;
        return 0;
    }
    g_prog = glCreateProgram();
    glAttachShader(g_prog, vs);
    glAttachShader(g_prog, fs);
    glLinkProgram(g_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glGetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(g_prog);
        g_prog = 0;
        g_gl_failed = 1;
        return 0;
    }
    glGenVertexArrays(1, &g_vao);
    glGenBuffers(1, &g_vbo);
    glBindVertexArray(g_vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(TouchVertex),
                          (const void *)offsetof(TouchVertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(TouchVertex),
                          (const void *)offsetof(TouchVertex, r));
    fprintf(stderr, "eidos: touch_controls GLES3 ready (prog=%u vao=%u vbo=%u)\n",
            (unsigned)g_prog, (unsigned)g_vao, (unsigned)g_vbo);
    return 1;
}

void host_touch_gl_reset(void)
{
    if (g_vbo != 0) { glDeleteBuffers(1, &g_vbo); g_vbo = 0; }
    if (g_vao != 0) { glDeleteVertexArrays(1, &g_vao); g_vao = 0; }
    if (g_prog != 0) { glDeleteProgram(g_prog); g_prog = 0; }
    g_gl_failed = 0;
}

static void push_tri(float x0, float y0, float x1, float y1, float x2, float y2,
                     float r, float g, float b, float a)
{
    if (g_vert_count + 3 > MAX_VERTS) {
        return;
    }
    g_verts[g_vert_count++] = (TouchVertex){ (x0 / g_win_w) * 2.0f - 1.0f, 1.0f - (y0 / g_win_h) * 2.0f, r, g, b, a };
    g_verts[g_vert_count++] = (TouchVertex){ (x1 / g_win_w) * 2.0f - 1.0f, 1.0f - (y1 / g_win_h) * 2.0f, r, g, b, a };
    g_verts[g_vert_count++] = (TouchVertex){ (x2 / g_win_w) * 2.0f - 1.0f, 1.0f - (y2 / g_win_h) * 2.0f, r, g, b, a };
}

static void push_quad(float x0, float y0, float x1, float y1,
                      float x2, float y2, float x3, float y3,
                      float r, float g, float b, float a)
{
    push_tri(x0, y0, x1, y1, x2, y2, r, g, b, a);
    push_tri(x0, y0, x2, y2, x3, y3, r, g, b, a);
}

static void push_line(float x0, float y0, float x1, float y1, float thick,
                      float r, float g, float b, float a)
{
    float dx = x1 - x0;
    float dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    float nx, ny;

    if (len < 0.001f) {
        return;
    }
    nx = (-dy / len) * (thick * 0.5f);
    ny = ( dx / len) * (thick * 0.5f);
    push_quad(x0 + nx, y0 + ny, x1 + nx, y1 + ny,
              x1 - nx, y1 - ny, x0 - nx, y0 - ny, r, g, b, a);
}

static void push_circle(float cx, float cy, float rad,
                        float r, float g, float b, float a)
{
    enum { SEGS = 24 };
    int i;

    for (i = 0; i < SEGS; i++) {
        float a0 = (float)i * (6.2831853f / SEGS);
        float a1 = (float)(i + 1) * (6.2831853f / SEGS);
        push_tri(cx, cy,
                 cx + cosf(a0) * rad, cy + sinf(a0) * rad,
                 cx + cosf(a1) * rad, cy + sinf(a1) * rad,
                 r, g, b, a);
    }
}

static void push_half_circle(float cx, float cy, float rad, int top_half,
                             float r, float g, float b, float a)
{
    enum { SEGS = 16 };
    float start_a = top_half ? 3.14159265f : 0.0f;
    float step_a = 3.14159265f / SEGS;
    int i;

    for (i = 0; i < SEGS; i++) {
        float a0 = start_a + (float)i * step_a;
        float a1 = start_a + (float)(i + 1) * step_a;
        push_tri(cx, cy,
                 cx + cosf(a0) * rad, cy + sinf(a0) * rad,
                 cx + cosf(a1) * rad, cy + sinf(a1) * rad,
                 r, g, b, a);
    }
}

static void push_pokedex_lens(float cx, float cy, float rad, float a)
{
    push_circle(cx, cy, rad * 1.15f, 0.12f, 0.02f, 0.04f, a * 0.90f);
    push_circle(cx, cy, rad,         0.90f, 0.93f, 0.95f, a);
    push_circle(cx, cy, rad * 0.78f, 0.06f, 0.42f, 0.72f, a);
    push_circle(cx - rad * 0.08f, cy - rad * 0.08f, rad * 0.56f, 0.18f, 0.78f, 0.96f, a);
    push_circle(cx - rad * 0.24f, cy - rad * 0.24f, rad * 0.22f, 0.85f, 0.97f, 1.00f, a * 0.95f);
}

static void push_status_led(float cx, float cy, float rad,
                            float r, float g, float b, float a)
{
    push_circle(cx, cy, rad * 1.25f, 0.12f, 0.03f, 0.04f, a * 0.85f);
    push_circle(cx, cy, rad, r, g, b, a);
    push_circle(cx - rad * 0.25f, cy - rad * 0.25f, rad * 0.30f, 0.96f, 0.98f, 1.0f, a * 0.85f);
}

static void push_ring(float cx, float cy, float rad, float thick,
                      float r, float g, float b, float a)
{
    enum { SEGS = 28 };
    float r_in = rad - thick * 0.5f;
    float r_out = rad + thick * 0.5f;
    int i;

    for (i = 0; i < SEGS; i++) {
        float a0 = (float)i * (6.2831853f / SEGS);
        float a1 = (float)(i + 1) * (6.2831853f / SEGS);
        float c0 = cosf(a0), s0 = sinf(a0);
        float c1 = cosf(a1), s1 = sinf(a1);
        push_quad(cx + c0 * r_in,  cy + s0 * r_in,
                  cx + c0 * r_out, cy + s0 * r_out,
                  cx + c1 * r_out, cy + s1 * r_out,
                  cx + c1 * r_in,  cy + s1 * r_in,
                  r, g, b, a);
    }
}

static void push_pill(const RectGeom *rc, float cr, float thick,
                      float fr, float fg, float fb, float fa,
                      float br, float bg, float bb, float ba)
{
    enum { ARC_SEGS = 6, PERIM_PTS = 4 * (ARC_SEGS + 1) };
    static const float k_pi_2 = 1.5707963268f;
    float x0, y0, x1, y1, rad, bt, r_in;
    float ox[PERIM_PTS], oy[PERIM_PTS], ix[PERIM_PTS], iy[PERIM_PTS];
    float ocx[4], ocy[4], icx[4], icy[4];
    int c, j, k;

    if (rc == NULL || rc->hw <= 0.0f || rc->hh <= 0.0f) {
        return;
    }
    x0 = rc->cx - rc->hw;
    y0 = rc->cy - rc->hh;
    x1 = rc->cx + rc->hw;
    y1 = rc->cy + rc->hh;

    rad = fminf(cr, fminf(rc->hw, rc->hh));
    if (rad < 0.0f) {
        rad = 0.0f;
    }
    bt = (thick > 0.0f && ba > 0.0f) ? thick : 0.0f;
    if (bt > fminf(rc->hw * 0.8f, rc->hh * 0.8f)) {
        bt = fminf(rc->hw * 0.8f, rc->hh * 0.8f);
    }
    r_in = fmaxf(0.0f, rad - bt);

    ocx[0] = x1 - rad;        ocy[0] = y0 + rad;        /* TR */
    ocx[1] = x1 - rad;        ocy[1] = y1 - rad;        /* BR */
    ocx[2] = x0 + rad;        ocy[2] = y1 - rad;        /* BL */
    ocx[3] = x0 + rad;        ocy[3] = y0 + rad;        /* TL */

    icx[0] = x1 - bt - r_in;  icy[0] = y0 + bt + r_in;  /* TR */
    icx[1] = x1 - bt - r_in;  icy[1] = y1 - bt - r_in;  /* BR */
    icx[2] = x0 + bt + r_in;  icy[2] = y1 - bt - r_in;  /* BL */
    icx[3] = x0 + bt + r_in;  icy[3] = y0 + bt + r_in;  /* TL */

    k = 0;
    for (c = 0; c < 4; c++) {
        float a_start = ((float)c - 1.0f) * k_pi_2;
        for (j = 0; j <= ARC_SEGS; j++) {
            float a = a_start + ((float)j / (float)ARC_SEGS) * k_pi_2;
            float nx = cosf(a);
            float ny = sinf(a);
            ox[k] = ocx[c] + nx * rad;
            oy[k] = ocy[c] + ny * rad;
            ix[k] = icx[c] + nx * r_in;
            iy[k] = icy[c] + ny * r_in;
            k++;
        }
    }

    if (fa > 0.0f) {
        for (k = 0; k < PERIM_PTS; k++) {
            int kn = (k + 1) % PERIM_PTS;
            push_tri(rc->cx, rc->cy, ix[k], iy[k], ix[kn], iy[kn], fr, fg, fb, fa);
        }
    }
    if (bt > 0.0f) {
        for (k = 0; k < PERIM_PTS; k++) {
            int kn = (k + 1) % PERIM_PTS;
            push_quad(ix[k], iy[k], ox[k], oy[k], ox[kn], oy[kn], ix[kn], iy[kn],
                      br, bg, bb, ba);
        }
    }
}

static void push_dpad_arm(float cx, float cy, float ux, float uy,
                          float arm_w, float arm_len, float tip_rad, float thick,
                          float fr, float fg, float fb, float fa,
                          float br, float bg, float bb, float ba)
{
    enum { ARC_SEGS = 6, ARM_PTS = 1 + (ARC_SEGS + 1) + (ARC_SEGS + 1) + 1 };
    static const float k_pi_2 = 1.5707963268f;
    float vx = -uy;
    float vy = ux;
    float bt = (thick > 0.0f && ba > 0.0f) ? thick : 0.0f;
    float max_tip = fminf(arm_w, fmaxf(0.0f, (arm_len - arm_w) - bt));
    float rad = fminf(tip_rad, max_tip);
    float mid_u = (arm_w + arm_len) * 0.5f;
    float mid_x = cx + mid_u * ux;
    float mid_y = cy + mid_u * uy;
    float iu[ARM_PTS], iv[ARM_PTS], ou[ARM_PTS], ov[ARM_PTS];
    float acx_l, acy_l, acx_r, acy_r;
    int j, k = 0;

    if (rad < 0.0f) {
        rad = 0.0f;
    }
    acx_l = arm_len - rad;
    acy_l = -arm_w + rad;
    acx_r = arm_len - rad;
    acy_r = arm_w - rad;

    /* Hub miter start corner (45-degree seam shared with adjacent CCW arm) */
    iu[k] = arm_w;       iv[k] = -arm_w;
    ou[k] = arm_w + bt;  ov[k] = -arm_w - bt;
    k++;

    /* Far-left rounded tip arc (-PI/2 .. 0) */
    for (j = 0; j <= ARC_SEGS; j++) {
        float a = -k_pi_2 + ((float)j / (float)ARC_SEGS) * k_pi_2;
        float ca = cosf(a), sa = sinf(a);
        iu[k] = acx_l + ca * rad;
        iv[k] = acy_l + sa * rad;
        ou[k] = acx_l + ca * (rad + bt);
        ov[k] = acy_l + sa * (rad + bt);
        k++;
    }

    /* Far-right rounded tip arc (0 .. +PI/2) */
    for (j = 0; j <= ARC_SEGS; j++) {
        float a = ((float)j / (float)ARC_SEGS) * k_pi_2;
        float ca = cosf(a), sa = sinf(a);
        iu[k] = acx_r + ca * rad;
        iv[k] = acy_r + sa * rad;
        ou[k] = acx_r + ca * (rad + bt);
        ov[k] = acy_r + sa * (rad + bt);
        k++;
    }

    /* Hub miter end corner (45-degree seam shared with adjacent CW arm) */
    iu[k] = arm_w;       iv[k] = arm_w;
    ou[k] = arm_w + bt;  ov[k] = arm_w + bt;

    if (fa > 0.0f) {
        for (k = 0; k < ARM_PTS; k++) {
            int kn = (k + 1) % ARM_PTS;
            push_tri(mid_x, mid_y,
                     cx + iu[k] * ux + iv[k] * vx,   cy + iu[k] * uy + iv[k] * vy,
                     cx + iu[kn] * ux + iv[kn] * vx, cy + iu[kn] * uy + iv[kn] * vy,
                     fr, fg, fb, fa);
        }
    }
    if (bt > 0.0f) {
        for (k = 0; k < ARM_PTS - 1; k++) {
            int kn = k + 1;
            push_quad(cx + iu[k] * ux + iv[k] * vx,   cy + iu[k] * uy + iv[k] * vy,
                      cx + ou[k] * ux + ov[k] * vx,   cy + ou[k] * uy + ov[k] * vy,
                      cx + ou[kn] * ux + ov[kn] * vx, cy + ou[kn] * uy + ov[kn] * vy,
                      cx + iu[kn] * ux + iv[kn] * vx, cy + iu[kn] * uy + iv[kn] * vy,
                      br, bg, bb, ba);
        }
    }
}

static void draw_glyph(char ch, float cx, float cy, float h, float t,
                       float r, float g, float b, float a)
{
    float w = h * 0.62f;
    float l = cx - w * 0.5f, ri = cx + w * 0.5f;
    float tp = cy - h * 0.5f, bt = cy + h * 0.5f;

    switch (ch) {
    case 'A':
        push_line(l, bt, cx, tp, t, r, g, b, a);
        push_line(cx, tp, ri, bt, t, r, g, b, a);
        push_line(l + w * 0.20f, cy + h * 0.12f, ri - w * 0.20f, cy + h * 0.12f, t, r, g, b, a);
        break;
    case 'B':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, tp, cx + w * 0.15f, tp, t, r, g, b, a);
        push_line(cx + w * 0.15f, tp, ri, tp + h * 0.22f, t, r, g, b, a);
        push_line(ri, tp + h * 0.22f, cx + w * 0.10f, cy, t, r, g, b, a);
        push_line(l, cy, cx + w * 0.15f, cy, t, r, g, b, a);
        push_line(cx + w * 0.15f, cy, ri, cy + h * 0.25f, t, r, g, b, a);
        push_line(ri, cy + h * 0.25f, cx + w * 0.15f, bt, t, r, g, b, a);
        push_line(l, bt, cx + w * 0.15f, bt, t, r, g, b, a);
        break;
    case 'X':
        push_line(l, tp, ri, bt, t, r, g, b, a);
        push_line(ri, tp, l, bt, t, r, g, b, a);
        break;
    case 'Y':
        push_line(l, tp, cx, cy, t, r, g, b, a);
        push_line(ri, tp, cx, cy, t, r, g, b, a);
        push_line(cx, cy, cx, bt, t, r, g, b, a);
        break;
    case 'L':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, bt, ri, bt, t, r, g, b, a);
        break;
    case 'R':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, tp, ri - w * 0.1f, tp, t, r, g, b, a);
        push_line(ri - w * 0.1f, tp, ri, tp + h * 0.22f, t, r, g, b, a);
        push_line(ri, tp + h * 0.22f, l, cy, t, r, g, b, a);
        push_line(cx, cy, ri, bt, t, r, g, b, a);
        break;
    case 'S':
        push_line(ri, tp, l, tp, t, r, g, b, a);
        push_line(l, tp, l, cy, t, r, g, b, a);
        push_line(l, cy, ri, cy, t, r, g, b, a);
        push_line(ri, cy, ri, bt, t, r, g, b, a);
        push_line(ri, bt, l, bt, t, r, g, b, a);
        break;
    case 'T':
        push_line(l, tp, ri, tp, t, r, g, b, a);
        push_line(cx, tp, cx, bt, t, r, g, b, a);
        break;
    case 'E':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, tp, ri, tp, t, r, g, b, a);
        push_line(l, cy, ri - w * 0.15f, cy, t, r, g, b, a);
        push_line(l, bt, ri, bt, t, r, g, b, a);
        break;
    case 'P':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, tp, ri, tp, t, r, g, b, a);
        push_line(ri, tp, ri, cy, t, r, g, b, a);
        push_line(ri, cy, l, cy, t, r, g, b, a);
        break;
    case 'D':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, tp, cx + w * 0.15f, tp, t, r, g, b, a);
        push_line(cx + w * 0.15f, tp, ri, cy, t, r, g, b, a);
        push_line(ri, cy, cx + w * 0.15f, bt, t, r, g, b, a);
        push_line(cx + w * 0.15f, bt, l, bt, t, r, g, b, a);
        break;
    case 'M':
        push_line(l, bt, l, tp, t, r, g, b, a);
        push_line(l, tp, cx, cy, t, r, g, b, a);
        push_line(cx, cy, ri, tp, t, r, g, b, a);
        push_line(ri, tp, ri, bt, t, r, g, b, a);
        break;
    case 'N':
        push_line(l, bt, l, tp, t, r, g, b, a);
        push_line(l, tp, ri, bt, t, r, g, b, a);
        push_line(ri, bt, ri, tp, t, r, g, b, a);
        break;
    case 'U':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, bt, ri, bt, t, r, g, b, a);
        push_line(ri, bt, ri, tp, t, r, g, b, a);
        break;
    case 'F':
        push_line(l, tp, l, bt, t, r, g, b, a);
        push_line(l, tp, ri, tp, t, r, g, b, a);
        push_line(l, cy, ri - w * 0.15f, cy, t, r, g, b, a);
        break;
    case '2':
        push_line(l, tp, ri, tp, t, r, g, b, a);
        push_line(ri, tp, ri, cy, t, r, g, b, a);
        push_line(ri, cy, l, cy, t, r, g, b, a);
        push_line(l, cy, l, bt, t, r, g, b, a);
        push_line(l, bt, ri, bt, t, r, g, b, a);
        break;
    case '3':
        push_line(l, tp, ri, tp, t, r, g, b, a);
        push_line(ri, tp, ri, bt, t, r, g, b, a);
        push_line(l + w * 0.15f, cy, ri, cy, t, r, g, b, a);
        push_line(l, bt, ri, bt, t, r, g, b, a);
        break;
    case '4':
        push_line(l, tp, l, cy, t, r, g, b, a);
        push_line(l, cy, ri, cy, t, r, g, b, a);
        push_line(ri, tp, ri, bt, t, r, g, b, a);
        break;
    case '^':
        push_line(l, cy + h * 0.2f, cx, tp + h * 0.1f, t, r, g, b, a);
        push_line(cx, tp + h * 0.1f, ri, cy + h * 0.2f, t, r, g, b, a);
        break;
    case 'v':
        push_line(l, cy - h * 0.2f, cx, bt - h * 0.1f, t, r, g, b, a);
        push_line(cx, bt - h * 0.1f, ri, cy - h * 0.2f, t, r, g, b, a);
        break;
    case '<':
        push_line(ri - w * 0.1f, tp, l + w * 0.1f, cy, t, r, g, b, a);
        push_line(l + w * 0.1f, cy, ri - w * 0.1f, bt, t, r, g, b, a);
        break;
    case '>':
        push_line(l + w * 0.1f, tp, ri - w * 0.1f, cy, t, r, g, b, a);
        push_line(ri - w * 0.1f, cy, l + w * 0.1f, bt, t, r, g, b, a);
        break;
    default:
        break;
    }
}

static void draw_glyph_shadowed(char c, float cx, float cy, float h, float t,
                                float r, float g, float b, float a)
{
    draw_glyph(c, cx + t * 0.35f, cy + t * 0.35f, h, t * 1.45f, 0.06f, 0.07f, 0.09f, a * 0.88f);
    draw_glyph(c, cx, cy, h, t, r, g, b, a);
}

static void push_rect_outline(float cx, float cy, float hw, float hh, float t,
                              float r, float g, float b, float a)
{
    float x0 = cx - hw, x1 = cx + hw;
    float y0 = cy - hh, y1 = cy + hh;
    push_line(x0, y0, x1, y0, t, r, g, b, a);
    push_line(x1, y0, x1, y1, t, r, g, b, a);
    push_line(x1, y1, x0, y1, t, r, g, b, a);
    push_line(x0, y1, x0, y0, t, r, g, b, a);
}

static float pill_icon_size(const RectGeom *rc)
{
    float s = rc->hh * 0.92f;
    if (s > rc->hw * 0.78f) {
        s = rc->hw * 0.78f;
    }
    return s;
}

static void draw_icon_bumper_base(int is_right, float cx, float cy, float h, float t,
                                  float r, float g, float b, float a)
{
    float hw = h * 0.78f;
    float hh = h * 0.48f;
    float sgn = is_right ? 1.0f : -1.0f;
    float tip_x = cx + sgn * hw * 0.42f;
    float back_x = cx - sgn * hw * 0.28f;
    float ch = hh * 0.56f;

    /* Outer shoulder silhouette: angled bumper corner + bracket */
    push_line(cx - hw, cy - hh * 0.25f, cx - hw * 0.48f, cy - hh, t, r, g, b, a);
    push_line(cx - hw * 0.48f, cy - hh, cx + hw * 0.48f, cy - hh, t, r, g, b, a);
    push_line(cx + hw * 0.48f, cy - hh, cx + hw, cy - hh * 0.25f, t, r, g, b, a);
    push_line(cx - hw, cy + hh, cx + hw, cy + hh, t, r, g, b, a);
    push_line(cx - hw, cy - hh * 0.25f, cx - hw, cy + hh, t, r, g, b, a);
    push_line(cx + hw, cy - hh * 0.25f, cx + hw, cy + hh, t, r, g, b, a);

    /* Directional chevron (< for L, > for R) inside bumper */
    push_line(back_x, cy - ch, tip_x, cy + hh * 0.08f, t, r, g, b, a);
    push_line(tip_x, cy + hh * 0.08f, back_x, cy + ch + hh * 0.16f, t, r, g, b, a);
}

static void draw_icon_bumper(int is_right, float cx, float cy, float h, float t,
                             float r, float g, float b, float a)
{
    draw_icon_bumper_base(is_right, cx + t * 0.35f, cy + t * 0.35f, h, t * 1.40f,
                          0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_bumper_base(is_right, cx, cy, h, t, r, g, b, a);
}

static void draw_icon_select_base(float cx, float cy, float h, float t,
                                  float r, float g, float b, float a)
{
    float cw = h * 0.46f;
    float ch = h * 0.34f;
    float off_x = h * 0.22f;
    float off_y = h * 0.17f;

    /* Back window */
    push_rect_outline(cx + off_x, cy - off_y, cw, ch, t, r, g, b, a * 0.82f);
    /* Front overlapping window */
    push_rect_outline(cx - off_x, cy + off_y, cw, ch, t, r, g, b, a);
}

static void draw_icon_select(float cx, float cy, float h, float t,
                             float r, float g, float b, float a)
{
    draw_icon_select_base(cx + t * 0.35f, cy + t * 0.35f, h, t * 1.40f,
                          0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_select_base(cx, cy, h, t, r, g, b, a);
}

static void draw_icon_start_base(float cx, float cy, float h, float t,
                                 float r, float g, float b, float a)
{
    float tw = h * 0.48f;
    float th = h * 0.52f;
    (void)t;
    push_tri(cx - tw * 0.65f, cy - th,
             cx + tw * 0.95f, cy,
             cx - tw * 0.65f, cy + th,
             r, g, b, a);
}

static void draw_icon_start(float cx, float cy, float h, float t,
                            float r, float g, float b, float a)
{
    draw_icon_start_base(cx + t * 0.42f, cy + t * 0.42f, h, t,
                         0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_start_base(cx, cy, h, t, r, g, b, a);
}

static void draw_icon_gamepad_base(int hidden, float cx, float cy, float h, float t,
                                   float r, float g, float b, float a)
{
    float hw = h * 0.78f;
    float hh = h * 0.48f;
    float dx = cx - hw * 0.42f;
    float dsz = hh * 0.42f;
    float dot_r = t * 0.72f;

    push_rect_outline(cx, cy, hw, hh, t, r, g, b, a);
    /* Mini D-pad cross on left */
    push_line(dx - dsz, cy, dx + dsz, cy, t * 0.9f, r, g, b, a);
    push_line(dx, cy - dsz, dx, cy + dsz, t * 0.9f, r, g, b, a);
    /* Two mini face buttons on right */
    push_circle(cx + hw * 0.30f, cy + hh * 0.22f, dot_r, r, g, b, a);
    push_circle(cx + hw * 0.56f, cy - hh * 0.22f, dot_r, r, g, b, a);

    if (hidden) {
        push_line(cx - hw * 0.88f, cy + hh * 1.10f,
                  cx + hw * 0.88f, cy - hh * 1.10f,
                  t * 1.05f, 0.96f, 0.34f, 0.36f, a);
    }
}

static void draw_icon_gamepad(int hidden, float cx, float cy, float h, float t,
                              float r, float g, float b, float a)
{
    draw_icon_gamepad_base(0, cx + t * 0.35f, cy + t * 0.35f, h, t * 1.40f,
                           0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_gamepad_base(hidden, cx, cy, h, t, r, g, b, a);
}

static void draw_icon_pip_base(int pip_open, int egg_alert, float cx, float cy, float h, float t,
                               float r, float g, float b, float a)
{
    float hw = h * 0.76f;
    float hh = h * 0.50f;
    float inset_w = hw * 0.40f;
    float inset_h = hh * 0.42f;
    float ix = cx - hw + inset_w + t * 1.35f;
    float iy = cy - hh + inset_h + t * 1.35f;

    push_rect_outline(cx, cy, hw, hh, t, r, g, b, a);
    if (egg_alert) {
        push_quad(ix - inset_w, iy - inset_h, ix + inset_w, iy - inset_h,
                  ix + inset_w, iy + inset_h, ix - inset_w, iy + inset_h,
                  0.98f, 0.82f, 0.26f, a);
    } else if (pip_open) {
        push_quad(ix - inset_w, iy - inset_h, ix + inset_w, iy - inset_h,
                  ix + inset_w, iy + inset_h, ix - inset_w, iy + inset_h,
                  0.32f, 0.88f, 0.98f, a);
    } else {
        push_rect_outline(ix, iy, inset_w, inset_h, t * 0.85f, r, g, b, a);
    }
}

static void draw_icon_pip(int pip_open, int egg_alert, float cx, float cy, float h, float t,
                          float r, float g, float b, float a)
{
    draw_icon_pip_base(0, 0, cx + t * 0.35f, cy + t * 0.35f, h, t * 1.40f,
                       0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_pip_base(pip_open, egg_alert, cx, cy, h, t, r, g, b, a);
}

static void draw_icon_ff_base(int ff_on, int speed_idx, float cx, float cy, float h, float t,
                              float r, float g, float b, float a)
{
    int count = (ff_on && speed_idx >= 3) ? 3 : 2;
    float th = h * 0.42f;
    float tw = h * 0.38f;
    float step = tw * 1.15f;
    float y_off = ff_on ? -h * 0.08f : 0.0f;
    float start_x = cx - (float)(count - 1) * step * 0.5f;
    int i;

    for (i = 0; i < count; i++) {
        float tx = start_x + (float)i * step;
        push_tri(tx - tw * 0.55f, cy + y_off - th,
                 tx + tw * 0.72f, cy + y_off,
                 tx - tw * 0.55f, cy + y_off + th,
                 r, g, b, a);
    }

    if (ff_on) {
        /* 1..4 speed pips along the bottom of the FF glyph */
        int pips = speed_idx + 1;
        float pip_r = t * 0.62f;
        float pstep = pip_r * 3.1f;
        float px0 = cx - (float)(pips - 1) * pstep * 0.5f;
        float py = cy + h * 0.48f;
        if (pips < 1) pips = 1;
        if (pips > 4) pips = 4;
        for (i = 0; i < pips; i++) {
            push_circle(px0 + (float)i * pstep, py, pip_r, r, g, b, a);
        }
    }
}

static void draw_icon_ff(int ff_on, int speed_idx, float cx, float cy, float h, float t,
                         float r, float g, float b, float a)
{
    draw_icon_ff_base(ff_on, speed_idx, cx + t * 0.40f, cy + t * 0.40f, h, t,
                      0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_ff_base(ff_on, speed_idx, cx, cy, h, t, r, g, b, a);
}

static void draw_icon_menu_bars_base(float cx, float cy, float h, float t,
                                     float r, float g, float b, float a)
{
    float hw = h * 0.56f;
    float dy = h * 0.32f;
    push_line(cx - hw, cy - dy, cx + hw, cy - dy, t, r, g, b, a);
    push_line(cx - hw, cy,      cx + hw, cy,      t, r, g, b, a);
    push_line(cx - hw, cy + dy, cx + hw, cy + dy, t, r, g, b, a);
}

static void draw_icon_menu_bars(float cx, float cy, float h, float t,
                                float r, float g, float b, float a)
{
    draw_icon_menu_bars_base(cx + t * 0.35f, cy + t * 0.35f, h, t * 1.40f,
                             0.06f, 0.07f, 0.09f, a * 0.85f);
    draw_icon_menu_bars_base(cx, cy, h, t, r, g, b, a);
}

static void build_geometry(const TouchLayout *L)
{
    const PokebwSettings *cfg = host_settings_get();
    int touch_vis = effective_touch_visible();
    float thick = fmaxf(2.0f, L->ww < L->wh ? L->ww * 0.0028f : L->wh * 0.0028f);
    unsigned m = g_pad_mask;
    float op = (float)cfg->touch_opacity / 100.0f;
    int menu_open = host_imgui_is_open();
    int pokedex = (cfg->ui_theme == 0);

    if (op < 0.15f) op = 0.15f;
    if (op > 1.00f) op = 1.00f;

    g_vert_count = 0;

    if (menu_open) {
        return;
    }

    /* Right-side vertical utility column: Companion/Settings (MENU), FF, PiP HUD, Touch Toggle */
    {
        const PokebwGearSnapshot *gear = host_gear_get();
        int pip_open = (cfg->pip_enabled != 0 && cfg->pip_collapsed == 0);
        int egg_alert = (gear != NULL && gear->valid != 0u && gear->daycare.egg_ready != 0u);
        int ff_on = cfg->fast_forward != 0;
        const RectGeom *slots[4] = { &L->menu_btn, &L->ff_btn, &L->pip_btn, &L->toggle_btn };
        int i;

        if (pokedex) {
            float div_hw = L->rail_bg.hw * 0.62f;

            push_pill(&L->rail_bg, L->rail_bg.hw * 0.72f, thick * 0.90f,
                      0.09f, 0.12f, 0.15f, 0.84f,
                      0.84f, 0.14f, 0.18f, 0.86f);
            for (i = 1; i < 4; i++) {
                float div_y = (slots[i - 1]->cy + slots[i]->cy) * 0.5f;
                push_line(L->rail_bg.cx - div_hw, div_y, L->rail_bg.cx + div_hw, div_y,
                          thick * 0.45f, 0.76f, 0.24f, 0.28f, 0.34f);
            }

            /* Slot 0: Companion / Settings (crimson Kanto capsule + miniature lens + menu bars) */
            push_pill(&L->menu_btn, L->menu_btn.hh * 0.45f, thick * 0.85f,
                      0.66f, 0.10f, 0.14f, 0.88f,
                      0.90f, 0.86f, 0.88f, 0.86f);
            push_pokedex_lens(L->menu_btn.cx + L->menu_btn.hw * 0.54f,
                              L->menu_btn.cy - L->menu_btn.hh * 0.54f,
                              L->menu_btn.hh * 0.21f, 0.92f);
            draw_icon_menu_bars(L->menu_btn.cx, L->menu_btn.cy + L->menu_btn.hh * 0.06f,
                                pill_icon_size(&L->menu_btn) * 0.88f, thick * 0.92f,
                                0.96f, 0.98f, 1.0f, 0.95f);

            /* Slot 1: Fast-Forward */
            if (ff_on) {
                push_pill(&L->ff_btn, L->ff_btn.hh * 0.45f, thick * 0.80f,
                          0.86f * 0.34f, 0.52f * 0.34f, 0.08f * 0.34f, 0.82f,
                          1.0f, 0.78f, 0.24f, 0.94f);
            }
            draw_icon_ff(ff_on, cfg->fast_forward_speed, L->ff_btn.cx, L->ff_btn.cy,
                         pill_icon_size(&L->ff_btn), thick * 0.85f,
                         0.96f, 0.98f, 1.0f, ff_on ? 0.99f : 0.92f);

            /* Slot 2: PiP HUD toggle */
            if (pip_open || egg_alert) {
                push_pill(&L->pip_btn, L->pip_btn.hh * 0.45f, thick * 0.80f,
                          egg_alert ? 0.28f : 0.10f,
                          egg_alert ? 0.22f : 0.26f,
                          egg_alert ? 0.06f : 0.34f,
                          0.80f,
                          egg_alert ? 0.96f : 0.24f,
                          egg_alert ? 0.80f : 0.84f,
                          egg_alert ? 0.22f : 0.98f,
                          0.94f);
            }
            push_status_led(L->pip_btn.cx + L->pip_btn.hw * 0.54f,
                            L->pip_btn.cy - L->pip_btn.hh * 0.54f,
                            L->pip_btn.hh * 0.16f,
                            egg_alert ? 0.98f : (pip_open ? 0.22f : 0.42f),
                            egg_alert ? 0.84f : (pip_open ? 0.88f : 0.46f),
                            egg_alert ? 0.24f : (pip_open ? 0.96f : 0.52f),
                            (pip_open || egg_alert) ? 0.96f : 0.70f);
            draw_icon_pip(pip_open, egg_alert, L->pip_btn.cx, L->pip_btn.cy + L->pip_btn.hh * 0.05f,
                          pill_icon_size(&L->pip_btn) * 0.90f, thick * 0.88f,
                          0.94f, 0.96f, 0.98f, (pip_open || egg_alert) ? 0.98f : 0.82f);

            /* Slot 3: Touch Controller visibility toggle */
            if (touch_vis) {
                push_pill(&L->toggle_btn, L->toggle_btn.hh * 0.45f, thick * 0.80f,
                          0.12f, 0.22f, 0.18f, 0.68f,
                          0.28f, 0.84f, 0.52f, 0.82f);
            }
            push_status_led(L->toggle_btn.cx + L->toggle_btn.hw * 0.54f,
                            L->toggle_btn.cy - L->toggle_btn.hh * 0.54f,
                            L->toggle_btn.hh * 0.16f,
                            touch_vis ? 0.24f : 0.82f,
                            touch_vis ? 0.90f : 0.18f,
                            touch_vis ? 0.44f : 0.22f,
                            touch_vis ? 0.96f : 0.78f);
            draw_icon_gamepad(touch_vis == 0, L->toggle_btn.cx, L->toggle_btn.cy + L->toggle_btn.hh * 0.05f,
                              pill_icon_size(&L->toggle_btn) * 0.90f, thick * 0.88f,
                              0.94f, 0.96f, 0.98f, touch_vis ? 0.96f : 0.76f);
        } else {
            float div_hw = L->rail_bg.hw * 0.62f;

            push_pill(&L->rail_bg, L->rail_bg.hw * 0.72f, thick * 0.90f,
                      0.07f, 0.13f, 0.23f, 0.84f,
                      0.38f, 0.56f, 0.80f, 0.80f);
            for (i = 1; i < 4; i++) {
                float div_y = (slots[i - 1]->cy + slots[i]->cy) * 0.5f;
                push_line(L->rail_bg.cx - div_hw, div_y, L->rail_bg.cx + div_hw, div_y,
                          thick * 0.45f, 0.45f, 0.62f, 0.86f, 0.34f);
            }

            /* Slot 0: Companion / Settings */
            draw_icon_menu_bars(L->menu_btn.cx, L->menu_btn.cy, pill_icon_size(&L->menu_btn), thick * 0.92f,
                                0.94f, 0.96f, 1.0f, 0.92f);

            /* Slot 1: Fast-Forward */
            if (ff_on) {
                push_pill(&L->ff_btn, L->ff_btn.hh * 0.45f, thick * 0.80f,
                          0.28f, 0.22f, 0.08f, 0.78f,
                          1.00f, 0.78f, 0.24f, 0.92f);
            }
            draw_icon_ff(ff_on, cfg->fast_forward_speed, L->ff_btn.cx, L->ff_btn.cy,
                         pill_icon_size(&L->ff_btn), thick * 0.85f,
                         0.96f, 0.98f, 1.0f, ff_on ? 0.99f : 0.92f);

            /* Slot 2: PiP HUD toggle */
            if (pip_open || egg_alert) {
                push_pill(&L->pip_btn, L->pip_btn.hh * 0.45f, thick * 0.80f,
                          egg_alert ? 0.30f : 0.12f,
                          egg_alert ? 0.24f : 0.28f,
                          egg_alert ? 0.08f : 0.42f,
                          0.78f,
                          egg_alert ? 0.98f : 0.24f,
                          egg_alert ? 0.82f : 0.86f,
                          egg_alert ? 0.28f : 0.98f,
                          0.92f);
            }
            draw_icon_pip(pip_open, egg_alert, L->pip_btn.cx, L->pip_btn.cy,
                          pill_icon_size(&L->pip_btn), thick * 0.88f,
                          0.94f, 0.96f, 1.0f, (pip_open || egg_alert) ? 0.98f : 0.86f);

            /* Slot 3: Touch Controller visibility toggle */
            if (touch_vis) {
                push_pill(&L->toggle_btn, L->toggle_btn.hh * 0.45f, thick * 0.80f,
                          0.12f, 0.28f, 0.22f, 0.70f,
                          0.24f, 0.92f, 0.58f, 0.88f);
            }
            draw_icon_gamepad(touch_vis == 0, L->toggle_btn.cx, L->toggle_btn.cy,
                              pill_icon_size(&L->toggle_btn), thick * 0.88f,
                              0.94f, 0.96f, 1.0f, touch_vis ? 0.96f : 0.76f);
        }
    }

    if (!touch_vis) {
        return;
    }

    /* D-Pad base + unified mitered cross (hub + 4 arms) */
    {
        float cx = L->dpad.cx;
        float cy = L->dpad.cy;
        float r = L->dpad.r;
        float arm_w = r * 0.35f;
        float arm_len = r * 0.92f;
        float arm_mid = (arm_w + arm_len) * 0.5f;
        float ch_sz = r * 0.22f;

        if (pokedex) {
            /* Crimson Pokedex recessed dish + silver inner rim + charcoal hardware cross */
            push_circle(cx, cy, r * 1.06f, 0.58f, 0.07f, 0.10f, 0.34f * op);
            push_ring(cx, cy, r * 1.06f, thick * 1.1f, 0.88f, 0.24f, 0.28f, 0.58f * op);
            push_ring(cx, cy, r * 0.99f, thick * 0.65f, 0.78f, 0.84f, 0.88f, 0.30f * op);

            push_quad(cx - arm_w, cy - arm_w, cx + arm_w, cy - arm_w,
                      cx + arm_w, cy + arm_w, cx - arm_w, cy + arm_w,
                      0.12f, 0.15f, 0.18f, 0.56f * op);

            push_dpad_arm(cx, cy, 0.0f, -1.0f, arm_w, arm_len, arm_w * 0.30f, thick,
                          (m & VPAD_UP) ? 0.18f : 0.12f, (m & VPAD_UP) ? 0.76f : 0.15f, (m & VPAD_UP) ? 0.96f : 0.18f,
                          ((m & VPAD_UP) ? 0.80f : 0.56f) * op,
                          (m & VPAD_UP) ? 0.45f : 0.72f, (m & VPAD_UP) ? 0.92f : 0.78f, (m & VPAD_UP) ? 1.00f : 0.84f,
                          ((m & VPAD_UP) ? 0.96f : 0.62f) * op);
            push_dpad_arm(cx, cy, 0.0f, 1.0f, arm_w, arm_len, arm_w * 0.30f, thick,
                          (m & VPAD_DOWN) ? 0.18f : 0.12f, (m & VPAD_DOWN) ? 0.76f : 0.15f, (m & VPAD_DOWN) ? 0.96f : 0.18f,
                          ((m & VPAD_DOWN) ? 0.80f : 0.56f) * op,
                          (m & VPAD_DOWN) ? 0.45f : 0.72f, (m & VPAD_DOWN) ? 0.92f : 0.78f, (m & VPAD_DOWN) ? 1.00f : 0.84f,
                          ((m & VPAD_DOWN) ? 0.96f : 0.62f) * op);
            push_dpad_arm(cx, cy, -1.0f, 0.0f, arm_w, arm_len, arm_w * 0.30f, thick,
                          (m & VPAD_LEFT) ? 0.18f : 0.12f, (m & VPAD_LEFT) ? 0.76f : 0.15f, (m & VPAD_LEFT) ? 0.96f : 0.18f,
                          ((m & VPAD_LEFT) ? 0.80f : 0.56f) * op,
                          (m & VPAD_LEFT) ? 0.45f : 0.72f, (m & VPAD_LEFT) ? 0.92f : 0.78f, (m & VPAD_LEFT) ? 1.00f : 0.84f,
                          ((m & VPAD_LEFT) ? 0.96f : 0.62f) * op);
            push_dpad_arm(cx, cy, 1.0f, 0.0f, arm_w, arm_len, arm_w * 0.30f, thick,
                          (m & VPAD_RIGHT) ? 0.18f : 0.12f, (m & VPAD_RIGHT) ? 0.76f : 0.15f, (m & VPAD_RIGHT) ? 0.96f : 0.18f,
                          ((m & VPAD_RIGHT) ? 0.80f : 0.56f) * op,
                          (m & VPAD_RIGHT) ? 0.45f : 0.72f, (m & VPAD_RIGHT) ? 0.92f : 0.78f, (m & VPAD_RIGHT) ? 1.00f : 0.84f,
                          ((m & VPAD_RIGHT) ? 0.96f : 0.62f) * op);

            /* Center recessed thumb dimple */
            push_circle(cx, cy, r * 0.18f, 0.06f, 0.08f, 0.10f, 0.62f * op);
            push_ring(cx, cy, r * 0.18f, thick * 0.75f, 0.46f, 0.52f, 0.58f, 0.42f * op);

            draw_glyph_shadowed('^', cx, cy - arm_mid, ch_sz, thick * 1.1f, 0.94f, 0.97f, 1.0f, ((m & VPAD_UP)    ? 0.98f : 0.78f) * op);
            draw_glyph_shadowed('v', cx, cy + arm_mid, ch_sz, thick * 1.1f, 0.94f, 0.97f, 1.0f, ((m & VPAD_DOWN)  ? 0.98f : 0.78f) * op);
            draw_glyph_shadowed('<', cx - arm_mid, cy, ch_sz, thick * 1.1f, 0.94f, 0.97f, 1.0f, ((m & VPAD_LEFT)  ? 0.98f : 0.78f) * op);
            draw_glyph_shadowed('>', cx + arm_mid, cy, ch_sz, thick * 1.1f, 0.94f, 0.97f, 1.0f, ((m & VPAD_RIGHT) ? 0.98f : 0.78f) * op);
        } else {
            push_circle(cx, cy, r * 1.04f, 0.06f, 0.08f, 0.11f, 0.24f * op);
            push_ring(cx, cy, r * 1.04f, thick, 0.65f, 0.72f, 0.84f, 0.35f * op);

            push_quad(cx - arm_w, cy - arm_w, cx + arm_w, cy - arm_w,
                      cx + arm_w, cy + arm_w, cx - arm_w, cy + arm_w,
                      0.14f, 0.17f, 0.22f, 0.38f * op);

            push_dpad_arm(cx, cy, 0.0f, -1.0f, arm_w, arm_len, arm_w * 0.35f, thick,
                          (m & VPAD_UP) ? 0.35f : 0.14f, (m & VPAD_UP) ? 0.65f : 0.17f, (m & VPAD_UP) ? 0.95f : 0.22f,
                          ((m & VPAD_UP) ? 0.68f : 0.38f) * op, 0.75f, 0.82f, 0.94f, ((m & VPAD_UP) ? 0.90f : 0.52f) * op);
            push_dpad_arm(cx, cy, 0.0f, 1.0f, arm_w, arm_len, arm_w * 0.35f, thick,
                          (m & VPAD_DOWN) ? 0.35f : 0.14f, (m & VPAD_DOWN) ? 0.65f : 0.17f, (m & VPAD_DOWN) ? 0.95f : 0.22f,
                          ((m & VPAD_DOWN) ? 0.68f : 0.38f) * op, 0.75f, 0.82f, 0.94f, ((m & VPAD_DOWN) ? 0.90f : 0.52f) * op);
            push_dpad_arm(cx, cy, -1.0f, 0.0f, arm_w, arm_len, arm_w * 0.35f, thick,
                          (m & VPAD_LEFT) ? 0.35f : 0.14f, (m & VPAD_LEFT) ? 0.65f : 0.17f, (m & VPAD_LEFT) ? 0.95f : 0.22f,
                          ((m & VPAD_LEFT) ? 0.68f : 0.38f) * op, 0.75f, 0.82f, 0.94f, ((m & VPAD_LEFT) ? 0.90f : 0.52f) * op);
            push_dpad_arm(cx, cy, 1.0f, 0.0f, arm_w, arm_len, arm_w * 0.35f, thick,
                          (m & VPAD_RIGHT) ? 0.35f : 0.14f, (m & VPAD_RIGHT) ? 0.65f : 0.17f, (m & VPAD_RIGHT) ? 0.95f : 0.22f,
                          ((m & VPAD_RIGHT) ? 0.68f : 0.38f) * op, 0.75f, 0.82f, 0.94f, ((m & VPAD_RIGHT) ? 0.90f : 0.52f) * op);

            draw_glyph('^', cx, cy - arm_mid, ch_sz, thick * 1.1f, 0.92f, 0.96f, 1.0f, ((m & VPAD_UP)    ? 0.95f : 0.68f) * op);
            draw_glyph('v', cx, cy + arm_mid, ch_sz, thick * 1.1f, 0.92f, 0.96f, 1.0f, ((m & VPAD_DOWN)  ? 0.95f : 0.68f) * op);
            draw_glyph('<', cx - arm_mid, cy, ch_sz, thick * 1.1f, 0.92f, 0.96f, 1.0f, ((m & VPAD_LEFT)  ? 0.95f : 0.68f) * op);
            draw_glyph('>', cx + arm_mid, cy, ch_sz, thick * 1.1f, 0.92f, 0.96f, 1.0f, ((m & VPAD_RIGHT) ? 0.95f : 0.68f) * op);
        }
    }

    /* Face buttons: A, B, X, Y */
    {
        static const unsigned bits[4] = { VPAD_A, VPAD_B, VPAD_X, VPAD_Y };
        static const char labels[4] = { 'A', 'B', 'X', 'Y' };
        static const float cols[4][3] = {
            { 0.24f, 0.82f, 0.52f }, /* A: green */
            { 0.92f, 0.32f, 0.36f }, /* B: red   */
            { 0.32f, 0.62f, 0.96f }, /* X: blue  */
            { 0.92f, 0.74f, 0.24f }, /* Y: gold  */
        };
        int i;

        for (i = 0; i < 4; i++) {
            int pressed = (m & bits[i]) != 0;
            const CircleGeom *c = &L->face[i];
            if (pokedex) {
                /* Subtle split-ring Poke Ball aesthetic */
                float dome_a = (pressed ? 0.78f : 0.44f) * op;
                float bot_a  = (pressed ? 0.68f : 0.36f) * op;
                float rim_a  = (pressed ? 0.98f : 0.70f) * op;
                push_half_circle(c->cx, c->cy, c->r, 1, cols[i][0], cols[i][1], cols[i][2], dome_a);
                push_half_circle(c->cx, c->cy, c->r, 0, 0.88f, 0.90f, 0.93f, bot_a);
                push_line(c->cx - c->r * 0.95f, c->cy, c->cx + c->r * 0.95f, c->cy,
                          thick * 1.35f, 0.08f, 0.10f, 0.12f, 0.82f * op);
                push_ring(c->cx, c->cy, c->r, thick * 1.2f,
                          pressed ? cols[i][0] : 0.10f,
                          pressed ? cols[i][1] : 0.12f,
                          pressed ? cols[i][2] : 0.15f,
                          rim_a);
                if (pressed) {
                    push_ring(c->cx, c->cy, c->r * 1.07f, thick * 0.9f,
                              cols[i][0], cols[i][1], cols[i][2], 0.90f * op);
                }
                push_circle(c->cx, c->cy, c->r * 0.25f, 0.08f, 0.10f, 0.12f, 0.78f * op);
                push_circle(c->cx, c->cy, c->r * 0.16f, 0.92f, 0.94f, 0.96f, (pressed ? 0.95f : 0.55f) * op);
                draw_glyph_shadowed(labels[i], c->cx, c->cy, c->r * 0.70f, thick * 1.2f,
                                    0.98f, 0.99f, 1.0f, (pressed ? 1.00f : 0.90f) * op);
            } else {
                float fa = (pressed ? 0.65f : 0.28f) * op;
                float ba = (pressed ? 0.95f : 0.58f) * op;
                push_circle(c->cx, c->cy, c->r, cols[i][0], cols[i][1], cols[i][2], fa);
                push_ring(c->cx, c->cy, c->r, thick * 1.15f, cols[i][0], cols[i][1], cols[i][2], ba);
                draw_glyph(labels[i], c->cx, c->cy, c->r * 0.72f, thick * 1.15f,
                           0.96f, 0.98f, 1.0f, (pressed ? 0.98f : 0.80f) * op);
            }
        }
    }

    /* Shoulder & System pills: L, R, SEL, STA (vector symbols) */
    {
        struct {
            const RectGeom *rc;
            unsigned bit;
            int kind; /* 0 = L, 1 = R, 2 = SELECT, 3 = START */
        } pills[4] = {
            { &L->l_btn,      VPAD_L,      0 },
            { &L->r_btn,      VPAD_R,      1 },
            { &L->select_btn, VPAD_SELECT, 2 },
            { &L->start_btn,  VPAD_START,  3 },
        };
        int i;

        for (i = 0; i < 4; i++) {
            int pressed = (m & pills[i].bit) != 0;
            const RectGeom *rc = pills[i].rc;
            float ih = pill_icon_size(rc);
            float fg_a = (pressed ? (pokedex ? 1.00f : 0.98f) : (pokedex ? 0.88f : 0.78f)) * op;
            if (pokedex) {
                push_pill(rc, rc->hh * 0.72f, thick * 1.05f,
                          pressed ? 0.16f : 0.11f, pressed ? 0.62f : 0.14f, pressed ? 0.84f : 0.17f,
                          (pressed ? 0.84f : 0.52f) * op,
                          pressed ? 0.42f : 0.80f, pressed ? 0.90f : 0.16f, pressed ? 1.00f : 0.20f,
                          (pressed ? 0.98f : 0.72f) * op);
            } else {
                push_pill(rc, rc->hh * 0.72f, thick,
                          pressed ? 0.35f : 0.12f, pressed ? 0.62f : 0.15f, pressed ? 0.95f : 0.20f,
                          (pressed ? 0.68f : 0.34f) * op,
                          0.78f, 0.85f, 0.96f, (pressed ? 0.95f : 0.56f) * op);
            }
            switch (pills[i].kind) {
            case 0:
                draw_icon_bumper(0, rc->cx, rc->cy, ih, thick * 0.92f, 0.96f, 0.98f, 1.0f, fg_a);
                break;
            case 1:
                draw_icon_bumper(1, rc->cx, rc->cy, ih, thick * 0.92f, 0.96f, 0.98f, 1.0f, fg_a);
                break;
            case 2:
                draw_icon_select(rc->cx, rc->cy, ih, thick * 0.90f, 0.96f, 0.98f, 1.0f, fg_a);
                break;
            default:
                draw_icon_start(rc->cx, rc->cy, ih, thick * 0.90f, 0.96f, 0.98f, 1.0f, fg_a);
                break;
            }
        }
    }
}

void host_touch_render(SDL_Window *window)
{
    TouchLayout L;
    int pw = 0, ph = 0;
    GLint prev_fbo = 0, prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_vp[4] = { 0 };
    GLint prev_src_rgb = 0, prev_dst_rgb = 0, prev_src_a = 0, prev_dst_a = 0;
    GLint prev_eq_rgb = 0, prev_eq_a = 0;
    GLboolean prev_cmask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
    GLboolean prev_blend, prev_depth, prev_cull, prev_scissor;

    if (window == NULL || SDL_GL_GetCurrentContext() == NULL) {
        return;
    }
    update_window_metrics(window);
    if (!SDL_GetWindowSizeInPixels(window, &pw, &ph) || pw <= 0 || ph <= 0) {
        return;
    }

    compute_layout(&L);
    build_geometry(&L);
    if (g_vert_count <= 0) {
        return;
    }

    /* Save GLES3 state BEFORE ensure_gl() so initial VAO/VBO setup never clobbers caller bindings */
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_eq_a);
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_cmask);
    prev_blend   = glIsEnabled(GL_BLEND);
    prev_depth   = glIsEnabled(GL_DEPTH_TEST);
    prev_cull    = glIsEnabled(GL_CULL_FACE);
    prev_scissor = glIsEnabled(GL_SCISSOR_TEST);

    if (ensure_gl()) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, pw, ph);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        glUseProgram(g_prog);
        glBindVertexArray(g_vao);
        glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)g_vert_count * sizeof(TouchVertex)),
                     g_verts, GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, g_vert_count);
    }

    /* Restore GLES3 state */
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);
    glBlendEquationSeparate((GLenum)prev_eq_rgb, (GLenum)prev_eq_a);
    glBlendFuncSeparate((GLenum)prev_src_rgb, (GLenum)prev_dst_rgb,
                        (GLenum)prev_src_a, (GLenum)prev_dst_a);
    glColorMask(prev_cmask[0], prev_cmask[1], prev_cmask[2], prev_cmask[3]);
    if (!prev_blend)  glDisable(GL_BLEND);
    if (prev_depth)   glEnable(GL_DEPTH_TEST);
    if (prev_cull)    glEnable(GL_CULL_FACE);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
}

#endif /* __ANDROID__ */
