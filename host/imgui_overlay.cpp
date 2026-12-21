/*
 * host/imgui_overlay.cpp -- Dear ImGui v1.93.0 settings menu & FPS HUD over
 * SDL3 + OpenGL ES 3.0 on Android.
 */

#if defined(HOST_IMGUI)

#include "crash_handler.h"
#include "imgui_overlay.h"
#include "nftr_ttf.h"
#include "pokebw_events.h"
#include "pokebw_settings.h"
#include "pokebw_settings_ids.h"
#include "touch_controls.h"

#include <GLES3/gl3.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

namespace {

enum OverlayMode {
    OVERLAY_CLOSED    = 0,
    OVERLAY_COMPANION = 1,
    OVERLAY_SETTINGS  = 2,
};

int g_initialized = 0;
OverlayMode g_mode = OVERLAY_CLOSED;
float g_applied_scale = 0.0f;
int g_applied_theme = -1;
int g_applied_eidos_theme = -1;
ImGuiStyle g_base_style;
ImFont *g_eidos_font = nullptr;
std::mutex g_nftr_mu;
std::vector<uint8_t> g_nftr_cache;
bool g_nftr_pending = false;

GLuint g_dex_icon_atlas_tex = 0u;
uint32_t g_dex_icon_atlas_gen = 0u;
GLuint g_dex_sprite_tex = 0u;
uint32_t g_dex_sprite_gen = 0u;
int g_dex_sprite_w = 0;
int g_dex_sprite_h = 0;
PokebwDexDetail g_cached_dex_detail = {};

GLuint g_map_bg_tex = 0u;
uint32_t g_map_bg_tex_gen = 0u;
PokebwMapTexMeta g_map_bg_meta = {};
static_assert(sizeof(PokebwMapTexMeta) == 20u, "PokebwMapTexMeta ABI size mismatch");

int active_eidos_style(void)
{
    int t = host_eidos_opt_get(POKEBW_EIDOS_OPT_UI_THEME);
    return (t >= 0 && t <= 2) ? t : 0; /* 0=Kosmos, 1=Plasma, 2=Harmonia */
}

bool is_pokedex_eidos_mode(void)
{
    const PokebwSettings *s = host_settings_get();
    return (s == nullptr || s->ui_theme == 0);
}

ImU32 eidos_u32(uint32_t rgb, int alpha = 255)
{
    return IM_COL32((rgb >> 16) & 0xFFu, (rgb >> 8) & 0xFFu, rgb & 0xFFu,
                    std::clamp(alpha, 0, 255));
}

ImVec4 eidos_v4(uint32_t rgb, float alpha = 1.0f)
{
    return ImVec4(static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f,
                  static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
                  static_cast<float>(rgb & 0xFFu) / 255.0f,
                  alpha);
}

uint32_t eidos_mix(uint32_t a, uint32_t b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    int r = static_cast<int>(((a >> 16) & 0xFFu) * (1.0f - t) + ((b >> 16) & 0xFFu) * t);
    int g = static_cast<int>(((a >> 8) & 0xFFu) * (1.0f - t) + ((b >> 8) & 0xFFu) * t);
    int bl = static_cast<int>((a & 0xFFu) * (1.0f - t) + (b & 0xFFu) * t);
    return (static_cast<uint32_t>(std::clamp(r, 0, 255)) << 16) |
           (static_cast<uint32_t>(std::clamp(g, 0, 255)) << 8) |
           static_cast<uint32_t>(std::clamp(bl, 0, 255));
}

struct EidosPalette {
    uint32_t body;
    uint32_t body2;
    uint32_t edge;
    uint32_t edge2;
    uint32_t ink;
    uint32_t accent;
    uint32_t accent2;
    uint32_t text;
    uint32_t muted;
    uint32_t text_shadow;
    uint32_t sel_fill;
    uint32_t sel_fill_lo;
    uint32_t sel_edge;
    uint32_t sel_text;
    uint32_t sel_shadow;
};

EidosPalette get_eidos_palette(int eidos_theme)
{
    EidosPalette p;
    if (eidos_theme == 1) {
        /* Plasma: crisp dark glass + white surface on selection */
        p.body = 0x161618u;
        p.body2 = 0x26262Au;
        p.edge = 0x181818u;
        p.edge2 = 0x626262u;
        p.ink = 0x101010u;
        p.accent = 0x38B0FFu;
        p.accent2 = 0x16385Cu;
        p.text = 0xF8F8F8u;
        p.muted = 0xA8ACB4u;
        p.text_shadow = 0x202020u;
        p.sel_fill = 0xFFFFFFu;
        p.sel_fill_lo = 0xDCDEE8u;
        p.sel_edge = 0x141414u;
        p.sel_text = 0x202020u;
        p.sel_shadow = 0xC4C4C4u;
    } else if (eidos_theme == 2) {
        /* Harmonia: beveled DS folder tiles + white active tile */
        p.body = 0x18181Au;
        p.body2 = 0x28282Cu;
        p.edge = 0x4E4E4Eu;
        p.edge2 = 0x161616u;
        p.ink = 0x141414u;
        p.accent = 0x52CD29u;
        p.accent2 = 0x183820u;
        p.text = 0xF8F8F8u;
        p.muted = 0xA8ACB4u;
        p.text_shadow = 0x202020u;
        p.sel_fill = 0xFFFFFFu;
        p.sel_fill_lo = 0xDCDEE8u;
        p.sel_edge = 0x141414u;
        p.sel_text = 0x202020u;
        p.sel_shadow = 0xC4C4C4u;
    } else {
        /* Kosmos: cut-corner teal-accented panels */
        p.body = 0x101010u;
        p.body2 = 0x181818u;
        p.edge = 0x393939u;
        p.edge2 = 0x525252u;
        p.ink = 0x000000u;
        p.accent = 0x00D5C5u;
        p.accent2 = 0x008BACu;
        p.text = 0xFFFFFFu;
        p.muted = 0x9C9C9Cu;
        p.text_shadow = 0x313131u;
        p.sel_fill = 0x008BACu;
        p.sel_fill_lo = 0x006A84u;
        p.sel_edge = 0x00D5C5u;
        p.sel_text = 0xFFFFFFu;
        p.sel_shadow = 0x003C50u;
    }
    return p;
}

void draw_chamfer_poly(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float cut,
                       ImU32 fill_col, ImU32 edge_col, float edge_thick)
{
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    if (w <= 2.0f || h <= 2.0f) {
        return;
    }
    float c = std::clamp(cut, 0.0f, std::min(w, h) * 0.38f);
    if (c < 1.0f) {
        if ((fill_col >> 24) != 0) {
            dl->AddRectFilled(p0, p1, fill_col);
        }
        if ((edge_col >> 24) != 0 && edge_thick > 0.0f) {
            dl->AddRect(p0, p1, edge_col, 0.0f, 0, edge_thick);
        }
        return;
    }
    ImVec2 pts[6] = {
        ImVec2(p0.x + c, p0.y),
        ImVec2(p1.x,     p0.y),
        ImVec2(p1.x,     p1.y - c),
        ImVec2(p1.x - c, p1.y),
        ImVec2(p0.x,     p1.y),
        ImVec2(p0.x,     p0.y + c),
    };
    if ((fill_col >> 24) != 0) {
        dl->AddConvexPolyFilled(pts, 6, fill_col);
    }
    if ((edge_col >> 24) != 0 && edge_thick > 0.0f) {
        dl->AddPolyline(pts, 6, edge_col, ImDrawFlags_Closed, edge_thick);
    }
}

void draw_eidos_dot_mesh(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float ui_mul, int alpha)
{
    float step = std::max(6.0f, 7.5f * ui_mul);
    float dot = std::max(1.5f, 2.0f * ui_mul);
    ImU32 col = IM_COL32(62, 66, 72, std::clamp(alpha, 0, 255));
    dl->PushClipRect(p0, p1, true);
    for (float y = p0.y + 4.0f; y < p1.y - 2.0f; y += step) {
        for (float x = p0.x + 4.0f; x < p1.x - 2.0f; x += step) {
            dl->AddRectFilled(ImVec2(x, y), ImVec2(x + dot, y + dot), col);
        }
    }
    dl->PopClipRect();
}

void draw_eidos_lcd_backdrop(ImDrawList *dl, ImVec2 p0, ImVec2 p1,
                             int eidos_theme, float ui_mul)
{
    EidosPalette pal = get_eidos_palette(eidos_theme);
    float th = std::max(1.2f, 1.4f * ui_mul);
    dl->AddRectFilled(p0, p1, eidos_u32(pal.body, 252));
    if (eidos_theme != 0) {
        draw_eidos_dot_mesh(dl, p0, p1, ui_mul, eidos_theme == 1 ? 65 : 55);
    }
    dl->AddRect(p0, p1, eidos_u32(pal.ink, 245), 0.0f, 0, th);
    dl->AddRect(ImVec2(p0.x + th, p0.y + th), ImVec2(p1.x - th, p1.y - th),
                eidos_u32(pal.edge, 220), 0.0f, 0, std::max(1.0f, ui_mul));
}

void draw_eidos_panel_box(ImDrawList *dl, ImVec2 p0, ImVec2 p1, int eidos_theme,
                          uint32_t fill_rgb, uint32_t edge_rgb, uint32_t cap_rgb,
                          bool selected, bool hovered, float cut_px, float ui_mul)
{
    EidosPalette pal = get_eidos_palette(eidos_theme);
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    if (w <= 4.0f || h <= 4.0f) {
        return;
    }
    float bw = std::max(1.2f, 1.4f * ui_mul);

    if (eidos_theme == 1) {
        /* Plasma: crisp slanted chip with colored left end-cap & white surface on select */
        float lean = std::min(std::max(3.0f, h * 0.24f), std::min(12.0f * ui_mul, w * 0.14f));
        float cap = std::min(w * 0.24f, (selected ? 11.0f : 8.5f) * ui_mul);
        if (selected) {
            ImVec2 sh0(p0.x + 1.5f, p0.y + 2.5f * ui_mul);
            ImVec2 sh1(p1.x + 1.5f, p1.y + 2.5f * ui_mul);
            ImVec2 sh_pts[4] = {
                ImVec2(sh0.x + lean, sh0.y), ImVec2(sh1.x, sh0.y),
                ImVec2(sh1.x - lean, sh1.y), ImVec2(sh0.x, sh1.y)
            };
            dl->AddConvexPolyFilled(sh_pts, 4, IM_COL32(0, 0, 0, 95));
        }
        ImVec2 pts[4] = {
            ImVec2(p0.x + lean, p0.y),
            ImVec2(p1.x,        p0.y),
            ImVec2(p1.x - lean, p1.y),
            ImVec2(p0.x,        p1.y),
        };
        uint32_t top_col = selected ? pal.sel_fill : (hovered ? eidos_mix(fill_rgb, 0xFFFFFFu, 0.16f) : fill_rgb);
        uint32_t bot_col = selected ? pal.sel_fill_lo : eidos_mix(fill_rgb, 0x000000u, 0.25f);
        dl->AddConvexPolyFilled(pts, 4, eidos_u32(top_col, 245));
        if (bot_col != top_col) {
            ImVec2 lo[4] = {
                ImVec2(p0.x + lean * 0.5f, (p0.y + p1.y) * 0.5f),
                ImVec2(p1.x - lean * 0.5f, (p0.y + p1.y) * 0.5f),
                ImVec2(p1.x - lean,        p1.y),
                ImVec2(p0.x,               p1.y),
            };
            dl->AddConvexPolyFilled(lo, 4, eidos_u32(bot_col, 240));
        }
        if (cap_rgb != 0xFFFFFFFFu && cap >= 4.0f) {
            ImVec2 cap_pts[4] = {
                ImVec2(p0.x + lean,       p0.y),
                ImVec2(p0.x + lean + cap, p0.y),
                ImVec2(p0.x + cap,        p1.y),
                ImVec2(p0.x,              p1.y),
            };
            dl->AddConvexPolyFilled(cap_pts, 4, eidos_u32(cap_rgb, 255));
            dl->AddLine(ImVec2(p0.x + lean + cap, p0.y), ImVec2(p0.x + cap, p1.y),
                        eidos_u32(pal.ink, 220), bw);
        }
        if (!selected) {
            dl->AddLine(ImVec2(p0.x + lean + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p0.y + 1.0f),
                        IM_COL32(255, 255, 255, 78), std::max(1.0f, ui_mul * 0.9f));
        }
        dl->AddPolyline(pts, 4, eidos_u32(selected ? pal.sel_edge : pal.ink, 245), ImDrawFlags_Closed, bw);
        return;
    }

    if (eidos_theme == 2) {
        /* Harmonia: beveled DS folder tile + upper-right gloss + colored left tab */
        uint32_t body_col = selected ? pal.sel_fill : (hovered ? eidos_mix(fill_rgb, 0xFFFFFFu, 0.14f) : fill_rgb);
        dl->AddRectFilled(ImVec2(p0.x, p1.y), ImVec2(p1.x, p1.y + 2.2f * ui_mul), IM_COL32(0, 0, 0, 95));
        dl->AddRectFilled(p0, p1, eidos_u32(body_col, 250));
        if (!selected) {
            dl->AddLine(ImVec2(p0.x + bw, p0.y + bw), ImVec2(p1.x - bw, p0.y + bw),
                        IM_COL32(92, 92, 96, 220), std::max(1.0f, ui_mul));
            dl->AddLine(ImVec2(p0.x + bw, p0.y + bw), ImVec2(p0.x + bw, p1.y - bw),
                        IM_COL32(92, 92, 96, 220), std::max(1.0f, ui_mul));
            /* Upper-right diagonal DS gloss */
            float gx0 = p0.x + w * 0.48f;
            float gx1 = std::min(p1.x - 2.0f, gx0 + h * 0.55f);
            ImVec2 gloss[4] = {
                ImVec2(gx0, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p0.y + 2.0f),
                ImVec2(p1.x - 2.0f, p1.y - 2.0f), ImVec2(gx1, p1.y - 2.0f)
            };
            dl->AddConvexPolyFilled(gloss, 4, IM_COL32(255, 255, 255, 18));
        }
        if (cap_rgb != 0xFFFFFFFFu) {
            float bar_h = std::max(3.0f, std::min(5.0f * ui_mul, h * 0.22f));
            float bar_w = std::min(w * 0.42f, 44.0f * ui_mul);
            dl->AddRectFilled(ImVec2(p0.x + bw, p0.y + bw), ImVec2(p0.x + bw + bar_w, p0.y + bw + bar_h),
                              eidos_u32(cap_rgb, 255));
        }
        dl->AddRect(p0, p1, eidos_u32(pal.ink, 250), 0.0f, 0, bw);
        return;
    }

    /* Kosmos: 3-layer 45-degree chamfered cut-corner panel (ink -> edge -> fill) */
    uint32_t fcol = selected ? fill_rgb : (hovered ? eidos_mix(fill_rgb, edge_rgb, 0.45f) : fill_rgb);
    uint32_t ecol = selected ? edge_rgb : (hovered ? eidos_mix(edge_rgb, 0xFFFFFFu, 0.25f) : edge_rgb);
    draw_chamfer_poly(dl, p0, p1, cut_px, eidos_u32(fcol, 245), eidos_u32(pal.ink, 255), bw);
    draw_chamfer_poly(dl, ImVec2(p0.x + bw, p0.y + bw), ImVec2(p1.x - bw, p1.y - bw),
                      std::max(0.0f, cut_px - bw * 0.5f), 0, eidos_u32(ecol, 255), bw);
}

void eidos_draw_shadow_text(ImDrawList *dl, ImVec2 pos, uint32_t rgb, uint32_t sh_rgb,
                            const char *txt, const char *txt_end = nullptr)
{
    if (txt == nullptr || *txt == '\0') {
        return;
    }
    dl->AddText(ImVec2(pos.x + 1.4f, pos.y + 1.4f), eidos_u32(sh_rgb, 220), txt, txt_end);
    dl->AddText(pos, eidos_u32(rgb, 255), txt, txt_end);
}

void eidos_section_header(const char *title, const char *sub, const char *right,
                          uint32_t accent_rgb, int eidos_theme)
{
    EidosPalette pal = get_eidos_palette(eidos_theme);
    float ui_mul = std::max(1.0f, g_applied_scale * 0.50f);
    float h = ImGui::GetTextLineHeight() + 10.0f * ui_mul;
    float w = std::max(60.0f, ImGui::GetContentRegionAvail().x);

    ImGui::InvisibleButton(title, ImVec2(w, h));
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    draw_chamfer_poly(dl, p0, ImVec2(p1.x, p1.y - 2.0f), 7.0f * ui_mul,
                      eidos_u32(pal.body2, 245), 0, 0.0f);
    dl->AddRectFilled(ImVec2(p0.x, p1.y - 2.5f * ui_mul), ImVec2(p1.x, p1.y - 1.0f),
                      eidos_u32(accent_rgb, 255));
    dl->AddRectFilled(ImVec2(p0.x, p1.y - 1.0f), p1, eidos_u32(pal.ink, 255));

    /* Eidos right-pointing accent chevron */
    float cy = (p0.y + p1.y - 2.0f) * 0.5f;
    float ch = ImGui::GetTextLineHeight() * 0.34f;
    float cx = p0.x + 7.0f * ui_mul;
    dl->AddTriangleFilled(ImVec2(cx, cy - ch), ImVec2(cx + ch * 1.1f, cy),
                          ImVec2(cx, cy + ch), eidos_u32(accent_rgb, 255));

    float tx = cx + ch * 1.1f + 7.0f * ui_mul;
    float ty = p0.y + (h - 2.0f - ImGui::GetTextLineHeight()) * 0.5f;
    eidos_draw_shadow_text(dl, ImVec2(tx, ty), pal.text, pal.text_shadow, title);
    tx += ImGui::CalcTextSize(title).x;

    if (sub != nullptr && sub[0] != '\0') {
        float sx = tx + 6.0f * ui_mul;
        dl->AddLine(ImVec2(sx, p1.y - 5.0f * ui_mul), ImVec2(sx + 5.0f * ui_mul, p0.y + 4.0f * ui_mul),
                    eidos_u32(pal.edge2, 240), std::max(1.2f, ui_mul));
        eidos_draw_shadow_text(dl, ImVec2(sx + 9.0f * ui_mul, ty), pal.muted, pal.text_shadow, sub);
    }
    if (right != nullptr && right[0] != '\0') {
        float rw = ImGui::CalcTextSize(right).x;
        eidos_draw_shadow_text(dl, ImVec2(p1.x - rw - 8.0f * ui_mul, ty),
                               0xD5D5D5u, pal.text_shadow, right);
    }
}

bool eidos_button_ex(const char *label, ImVec2 size_arg, uint32_t accent_rgb,
                     bool selected, bool enabled, bool compact, int eidos_theme)
{
    EidosPalette pal = get_eidos_palette(eidos_theme);
    float ui_mul = std::max(1.0f, g_applied_scale * 0.50f);
    const char *vis_end = std::strstr(label, "##");
    size_t vis_len = (vis_end != nullptr) ? static_cast<size_t>(vis_end - label) : std::strlen(label);
    const char *lb = label;
    const char *le = label + vis_len;

    /* Compute wrapped/multiline text block size */
    float text_w = 0.0f;
    int line_count = 0;
    const char *p = lb;
    while (p <= le) {
        const char *nl = static_cast<const char *>(std::memchr(p, '\n', static_cast<size_t>(le - p)));
        const char *seg_end = (nl != nullptr) ? nl : le;
        ImVec2 lsz = ImGui::CalcTextSize(p, seg_end);
        text_w = std::max(text_w, lsz.x);
        line_count++;
        if (nl == nullptr) {
            break;
        }
        p = nl + 1;
    }

    float px = compact ? 7.0f * ui_mul : 10.0f * ui_mul;
    float py = compact ? 3.5f * ui_mul : 6.0f * ui_mul;
    float lean_extra = (eidos_theme == 1) ? 10.0f * ui_mul : 2.0f * ui_mul;
    float auto_w = text_w + px * 2.0f + lean_extra;
    float auto_h = ImGui::GetTextLineHeight() * static_cast<float>(line_count) + py * 2.0f;
    float avail_w = std::max(32.0f, ImGui::GetContentRegionAvail().x);

    ImVec2 sz(size_arg.x > 0.0f ? size_arg.x : (size_arg.x < 0.0f ? avail_w : auto_w),
              size_arg.y > 0.0f ? size_arg.y : auto_h);

    if (!enabled) {
        ImGui::BeginDisabled();
    }
    bool clicked = ImGui::InvisibleButton(label, sz);
    bool hovered = enabled && ImGui::IsItemHovered();
    bool active = enabled && ImGui::IsItemActive();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    if (!enabled) {
        ImGui::EndDisabled();
    }

    bool lit = selected || active;
    uint32_t fill_col = lit ? ((eidos_theme == 0) ? eidos_mix(pal.body2, accent_rgb, 0.55f) : pal.sel_fill)
                            : pal.body2;
    uint32_t edge_col = lit ? ((eidos_theme == 0) ? accent_rgb : pal.sel_edge)
                            : pal.edge2;
    float cut_px = (compact ? 4.0f : 6.0f) * ui_mul;
    ImDrawList *dl = ImGui::GetWindowDrawList();

    uint32_t cap = enabled ? accent_rgb : pal.edge;
    draw_eidos_panel_box(dl, p0, p1, eidos_theme, fill_col, edge_col, cap, lit, hovered, cut_px, ui_mul);

    bool white_bg = lit && (eidos_theme == 1 || eidos_theme == 2);
    uint32_t txt_col = !enabled ? pal.muted : (white_bg ? pal.sel_text : pal.text);
    uint32_t sh_col = white_bg ? pal.sel_shadow : pal.text_shadow;

    float cap_off = (eidos_theme == 1 && cap != 0xFFFFFFFFu) ? 5.0f * ui_mul : 0.0f;
    float line_h = ImGui::GetTextLineHeight();
    float tot_h = line_h * static_cast<float>(line_count);
    float y_cur = p0.y + ((p1.y - p0.y) - tot_h) * 0.5f;

    dl->PushClipRect(p0, p1, true);
    p = lb;
    while (p <= le) {
        const char *nl = static_cast<const char *>(std::memchr(p, '\n', static_cast<size_t>(le - p)));
        const char *seg_end = (nl != nullptr) ? nl : le;
        ImVec2 lsz = ImGui::CalcTextSize(p, seg_end);
        float tx = p0.x + cap_off + ((p1.x - p0.x - cap_off) - lsz.x) * 0.5f;
        eidos_draw_shadow_text(dl, ImVec2(tx, y_cur), txt_col, sh_col, p, seg_end);
        y_cur += line_h;
        if (nl == nullptr) {
            break;
        }
        p = nl + 1;
    }
    dl->PopClipRect();
    return clicked && enabled;
}

void eidos_badge(const char *label, uint32_t bg_rgb)
{
    float ui_mul = std::max(1.0f, g_applied_scale * 0.48f);
    ImVec2 lsz = ImGui::CalcTextSize(label);
    ImVec2 sz(lsz.x + 12.0f * ui_mul, lsz.y + 4.0f * ui_mul);
    ImGui::InvisibleButton(label, sz);
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    uint32_t dark = eidos_mix(bg_rgb, 0x000000u, 0.48f);
    draw_chamfer_poly(dl, p0, p1, 4.0f * ui_mul, eidos_u32(bg_rgb, 255), IM_COL32(0, 0, 0, 255),
                      std::max(1.0f, ui_mul));
    eidos_draw_shadow_text(dl, ImVec2(p0.x + (sz.x - lsz.x) * 0.5f, p0.y + (sz.y - lsz.y) * 0.5f),
                           0xFFFFFFu, dark, label);
}

void eidos_bar(float frac, float width_arg, float height_arg, uint32_t fill_rgb, const char *overlay)
{
    float ui_mul = std::max(1.0f, g_applied_scale * 0.48f);
    float avail_w = std::max(40.0f, ImGui::GetContentRegionAvail().x);
    float w = (width_arg <= 0.0f) ? avail_w : width_arg;
    float h = (height_arg > 0.0f) ? height_arg : (ImGui::GetTextLineHeight() + 5.0f * ui_mul);
    ImGui::Dummy(ImVec2(w, h));
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, IM_COL32(0, 0, 0, 255));
    dl->AddRectFilled(ImVec2(p0.x + 1.5f, p0.y + 1.5f), ImVec2(p1.x - 1.5f, p1.y - 1.5f),
                      IM_COL32(49, 49, 49, 255));

    frac = std::clamp(frac, 0.0f, 1.0f);
    float iw = (p1.x - p0.x) - 3.0f;
    float fw = iw * frac;
    if (fw >= 1.5f) {
        uint32_t hi = eidos_mix(fill_rgb, 0xFFFFFFu, 0.35f);
        dl->AddRectFilled(ImVec2(p0.x + 1.5f, p0.y + 1.5f),
                          ImVec2(p0.x + 1.5f + fw, p1.y - 1.5f),
                          eidos_u32(fill_rgb, 255));
        dl->AddRectFilled(ImVec2(p0.x + 1.5f, p0.y + 1.5f),
                          ImVec2(p0.x + 1.5f + fw, p0.y + 3.0f),
                          eidos_u32(hi, 255));
    }
    if (overlay != nullptr && overlay[0] != '\0') {
        ImVec2 tsz = ImGui::CalcTextSize(overlay);
        eidos_draw_shadow_text(dl, ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f),
                               0xFFFFFFu, 0x181818u, overlay);
    }
}

void eidos_tab_strip(const char *str_id, const char *const *labels,
                     const uint32_t *accents, int count, int &active_idx,
                     int eidos_theme)
{
    EidosPalette pal = get_eidos_palette(eidos_theme);
    float ui_mul = std::max(1.0f, g_applied_scale * 0.50f);
    float avail_w = std::max(80.0f, ImGui::GetContentRegionAvail().x);
    float gap = 5.0f * ui_mul;
    float pad_x = 9.0f * ui_mul;
    float pad_y = 4.5f * ui_mul;
    float tab_h = ImGui::GetTextLineHeight() + pad_y * 2.0f;

    ImGui::PushID(str_id);
    float x_cur = 0.0f;
    for (int i = 0; i < count; i++) {
        ImVec2 tsz = ImGui::CalcTextSize(labels[i]);
        float tw = tsz.x + pad_x * 2.0f + ((eidos_theme == 1) ? 8.0f * ui_mul : 0.0f);
        if (i > 0 && x_cur + gap + tw <= avail_w) {
            ImGui::SameLine(0.0f, gap);
            x_cur += gap;
        } else if (i > 0) {
            x_cur = 0.0f;
        }
        bool sel = (i == active_idx);
        char bid[64];
        std::snprintf(bid, sizeof(bid), "%s##etab_%d", labels[i], i);
        if (eidos_button_ex(bid, ImVec2(tw, tab_h), accents[i], sel, true, true, eidos_theme)) {
            active_idx = i;
        }
        x_cur += tw;
    }
    ImVec2 line_p0 = ImGui::GetCursorScreenPos();
    float line_w = std::max(40.0f, ImGui::GetContentRegionAvail().x);
    uint32_t active_acc = accents[std::clamp(active_idx, 0, count - 1)];
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(line_p0, ImVec2(line_p0.x + line_w, line_p0.y + 2.0f),
                      eidos_u32(active_acc, 255));
    dl->AddRectFilled(ImVec2(line_p0.x, line_p0.y + 2.0f),
                      ImVec2(line_p0.x + line_w, line_p0.y + 3.2f),
                      eidos_u32(pal.ink, 255));
    ImGui::Dummy(ImVec2(1.0f, 4.0f * ui_mul));
    ImGui::PopID();
}

Uint64 g_last_ns = 0;
float g_fps = 60.0f;

SDL_FRect g_pip_rect = { 0.0f, 0.0f, 0.0f, 0.0f };
float g_last_ww = 0.0f;
float g_last_wh = 0.0f;
int g_pip_finger_active = 0;
SDL_FingerID g_pip_finger_id = 0;
int g_pip_mouse_active = 0;

bool point_in_pip_rect(float x, float y)
{
    if (g_pip_rect.w <= 0.0f || g_pip_rect.h <= 0.0f) {
        return false;
    }
    const float slop = 4.0f;
    return x >= (g_pip_rect.x - slop) &&
           x <= (g_pip_rect.x + g_pip_rect.w + slop) &&
           y >= (g_pip_rect.y - slop) &&
           y <= (g_pip_rect.y + g_pip_rect.h + slop);
}

void apply_theme(ImGuiStyle &s, int ui_theme, int eidos_theme)
{
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = (ui_theme == 0) ? 16.0f : 14.0f;
    s.ChildRounding = (ui_theme == 0) ? 0.0f : 10.0f;
    s.FrameRounding = (ui_theme == 0) ? 0.0f : 8.0f;
    s.PopupRounding = (ui_theme == 0) ? 2.0f : 8.0f;
    s.ScrollbarRounding = (ui_theme == 0) ? 0.0f : 10.0f;
    s.GrabRounding = (ui_theme == 0) ? 0.0f : 8.0f;
    s.TabRounding = (ui_theme == 0) ? 0.0f : 8.0f;
    s.WindowBorderSize = (ui_theme == 0) ? 2.0f : 1.5f;
    s.FrameBorderSize = (ui_theme == 0) ? 1.5f : 1.0f;
    s.ChildBorderSize = (ui_theme == 0) ? 1.5f : 1.0f;
    s.WindowPadding = ImVec2(14.0f, 12.0f);
    s.FramePadding = ImVec2(12.0f, 8.0f);
    s.ItemSpacing = ImVec2(10.0f, 9.0f);
    s.ScrollbarSize = 24.0f;
    s.GrabMinSize = 22.0f;
    s.TouchExtraPadding = ImVec2(6.0f, 6.0f);

    ImVec4 *c = s.Colors;
    if (ui_theme == 0) {
        /* Gen 1 Kanto Pokedex outer shell + live-synced Eidos LCD interior */
        EidosPalette pal = get_eidos_palette(eidos_theme);
        c[ImGuiCol_WindowBg]            = ImVec4(0.68f, 0.08f, 0.12f, 0.97f);
        c[ImGuiCol_ChildBg]             = eidos_v4(pal.body, 0.97f);
        c[ImGuiCol_PopupBg]             = eidos_v4(pal.body2, 0.98f);
        c[ImGuiCol_Border]              = eidos_v4(pal.edge, 0.95f);
        c[ImGuiCol_BorderShadow]        = ImVec4(0.00f, 0.00f, 0.00f, 0.65f);
        c[ImGuiCol_Text]                = eidos_v4(pal.text, 1.00f);
        c[ImGuiCol_TextDisabled]        = eidos_v4(pal.muted, 1.00f);
        c[ImGuiCol_TitleBg]             = ImVec4(0.46f, 0.05f, 0.08f, 1.00f);
        c[ImGuiCol_TitleBgActive]       = ImVec4(0.58f, 0.07f, 0.10f, 1.00f);
        c[ImGuiCol_FrameBg]             = eidos_v4(pal.body2, 0.98f);
        c[ImGuiCol_FrameBgHovered]      = eidos_v4(eidos_mix(pal.body2, pal.edge2, 0.45f), 1.00f);
        c[ImGuiCol_FrameBgActive]       = eidos_v4(pal.accent2, 1.00f);
        c[ImGuiCol_CheckMark]           = eidos_v4(pal.accent, 1.00f);
        c[ImGuiCol_SliderGrab]          = eidos_v4(pal.accent, 1.00f);
        c[ImGuiCol_SliderGrabActive]    = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
        c[ImGuiCol_Button]              = eidos_v4(pal.body2, 0.98f);
        c[ImGuiCol_ButtonHovered]       = eidos_v4(eidos_mix(pal.body2, pal.edge2, 0.45f), 1.00f);
        c[ImGuiCol_ButtonActive]        = eidos_v4(pal.accent2, 1.00f);
        c[ImGuiCol_Tab]                 = eidos_v4(pal.body2, 0.98f);
        c[ImGuiCol_TabHovered]          = eidos_v4(eidos_mix(pal.body2, pal.accent, 0.35f), 1.00f);
        c[ImGuiCol_TabSelected]         = eidos_v4(pal.accent2, 1.00f);
        c[ImGuiCol_TabDimmed]           = eidos_v4(pal.body, 0.96f);
        c[ImGuiCol_TabDimmedSelected]   = eidos_v4(pal.accent2, 0.92f);
        c[ImGuiCol_Header]              = eidos_v4(pal.accent2, 0.92f);
        c[ImGuiCol_HeaderHovered]       = eidos_v4(eidos_mix(pal.accent2, pal.accent, 0.45f), 0.96f);
        c[ImGuiCol_HeaderActive]        = eidos_v4(pal.accent, 0.96f);
        c[ImGuiCol_Separator]           = eidos_v4(pal.edge2, 0.85f);
        c[ImGuiCol_TableHeaderBg]       = eidos_v4(pal.body2, 0.98f);
        c[ImGuiCol_TableBorderStrong]   = eidos_v4(pal.edge, 0.95f);
        c[ImGuiCol_TableBorderLight]    = eidos_v4(pal.edge, 0.55f);
        c[ImGuiCol_TableRowBg]          = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        c[ImGuiCol_TableRowBgAlt]       = ImVec4(1.0f, 1.0f, 1.0f, 0.04f);
        c[ImGuiCol_ScrollbarBg]         = eidos_v4(pal.ink, 0.95f);
        c[ImGuiCol_ScrollbarGrab]       = eidos_v4(pal.accent, 0.88f);
        c[ImGuiCol_ScrollbarGrabHovered]= eidos_v4(pal.accent, 1.00f);
        c[ImGuiCol_ScrollbarGrabActive] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
    } else {
        /* Classic Slate */
        c[ImGuiCol_WindowBg]         = ImVec4(0.08f, 0.10f, 0.14f, 0.94f);
        c[ImGuiCol_Border]           = ImVec4(0.32f, 0.45f, 0.65f, 0.65f);
        c[ImGuiCol_TitleBg]          = ImVec4(0.11f, 0.15f, 0.22f, 1.00f);
        c[ImGuiCol_TitleBgActive]    = ImVec4(0.14f, 0.22f, 0.34f, 1.00f);
        c[ImGuiCol_FrameBg]          = ImVec4(0.15f, 0.19f, 0.26f, 0.95f);
        c[ImGuiCol_FrameBgHovered]   = ImVec4(0.21f, 0.27f, 0.37f, 1.00f);
        c[ImGuiCol_FrameBgActive]    = ImVec4(0.25f, 0.35f, 0.48f, 1.00f);
        c[ImGuiCol_CheckMark]        = ImVec4(0.36f, 0.85f, 0.64f, 1.00f);
        c[ImGuiCol_SliderGrab]       = ImVec4(0.35f, 0.68f, 0.98f, 1.00f);
        c[ImGuiCol_SliderGrabActive] = ImVec4(0.50f, 0.78f, 1.00f, 1.00f);
        c[ImGuiCol_Button]           = ImVec4(0.20f, 0.31f, 0.46f, 0.95f);
        c[ImGuiCol_ButtonHovered]    = ImVec4(0.27f, 0.42f, 0.62f, 1.00f);
        c[ImGuiCol_ButtonActive]     = ImVec4(0.34f, 0.52f, 0.75f, 1.00f);
        c[ImGuiCol_Tab]              = ImVec4(0.13f, 0.18f, 0.26f, 0.95f);
        c[ImGuiCol_TabHovered]       = ImVec4(0.24f, 0.37f, 0.54f, 1.00f);
        c[ImGuiCol_TabSelected]      = ImVec4(0.22f, 0.40f, 0.62f, 1.00f);
        c[ImGuiCol_Header]           = ImVec4(0.20f, 0.32f, 0.48f, 0.90f);
    }
}

void draw_pokedex_lens(ImDrawList *dl, ImVec2 center, float r)
{
    dl->AddCircleFilled(center, r + 1.5f, IM_COL32(28, 10, 14, 240), 28);
    dl->AddCircleFilled(center, r, IM_COL32(236, 240, 244, 255), 28);
    dl->AddCircleFilled(center, r * 0.78f, IM_COL32(14, 108, 178, 255), 24);
    dl->AddCircleFilled(ImVec2(center.x - r * 0.08f, center.y - r * 0.08f), r * 0.56f,
                        IM_COL32(42, 198, 246, 255), 20);
    dl->AddCircleFilled(ImVec2(center.x - r * 0.24f, center.y - r * 0.24f), r * 0.22f,
                        IM_COL32(215, 248, 255, 245), 14);
}

void draw_pokedex_led(ImDrawList *dl, ImVec2 center, float r,
                      ImU32 core_col, ImU32 glow_col, ImU32 hi_col)
{
    dl->AddCircleFilled(center, r * 1.45f, glow_col, 16);
    dl->AddCircleFilled(center, r + 1.0f, IM_COL32(28, 8, 12, 235), 16);
    dl->AddCircleFilled(center, r, core_col, 16);
    dl->AddCircleFilled(ImVec2(center.x - r * 0.26f, center.y - r * 0.26f),
                        std::max(1.2f, r * 0.30f), hi_col, 10);
}

void draw_pokedex_chassis_chrome(ImDrawList *dl, ImVec2 wp, ImVec2 ws,
                                 float ui_mul, bool draw_hinge, bool compact)
{
    float rnd = compact ? 10.0f : 16.0f;
    /* Subtle molded top bevel + outer dark seam */
    dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f),
                ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f),
                IM_COL32(246, 120, 126, 95), rnd, 0, std::max(1.2f, 1.5f * ui_mul));

    float hx_right = wp.x + ws.x;
    if (draw_hinge && ws.x > 120.0f * ui_mul) {
        float hw = 11.0f * ui_mul;
        float hx0 = wp.x + ws.x - hw - 3.0f;
        float hx1 = wp.x + ws.x - 3.0f;
        hx_right = hx0;
        dl->AddRectFilled(ImVec2(hx0, wp.y + 8.0f), ImVec2(hx1, wp.y + ws.y - 8.0f),
                          IM_COL32(138, 14, 24, 245), 4.0f);
        dl->AddRectFilled(ImVec2(hx0 + hw * 0.22f, wp.y + 10.0f),
                          ImVec2(hx0 + hw * 0.55f, wp.y + ws.y - 10.0f),
                          IM_COL32(215, 58, 68, 145), 2.0f);
        dl->AddLine(ImVec2(hx0, wp.y + 8.0f), ImVec2(hx0, wp.y + ws.y - 8.0f),
                    IM_COL32(36, 4, 8, 225), std::max(1.2f, 1.5f * ui_mul));
        /* Two Kanto Pokédex cylindrical hinge joints */
        float jy1 = wp.y + ws.y * 0.24f;
        float jy2 = wp.y + ws.y * 0.76f;
        for (int j = 0; j < 2; j++) {
            float jy = (j == 0) ? jy1 : jy2;
            float jh = 10.0f * ui_mul;
            dl->AddLine(ImVec2(hx0, jy - jh * 0.5f), ImVec2(hx1, jy - jh * 0.5f),
                        IM_COL32(32, 4, 8, 235), std::max(1.4f, 1.5f * ui_mul));
            dl->AddLine(ImVec2(hx0, jy + jh * 0.5f), ImVec2(hx1, jy + jh * 0.5f),
                        IM_COL32(246, 128, 134, 150), std::max(1.0f, 1.1f * ui_mul));
        }
    }

    /* Signature Kanto stepped top header band */
    float y_hi = wp.y + (compact ? 25.0f : 44.0f) * ui_mul;
    float y_lo = wp.y + (compact ? 19.0f : 32.0f) * ui_mul;
    float x_step1 = wp.x + ws.x * (compact ? 0.36f : 0.32f);
    float x_step2 = x_step1 + (compact ? 12.0f : 22.0f) * ui_mul;
    if (x_step2 < hx_right - 12.0f) {
        dl->AddRectFilled(ImVec2(wp.x + 2.0f, wp.y + 2.0f),
                          ImVec2(hx_right, y_lo),
                          IM_COL32(126, 12, 20, 170), rnd, ImDrawFlags_RoundCornersTop);
        ImVec2 step_poly[4] = {
            ImVec2(wp.x + 2.0f, y_lo),
            ImVec2(x_step2, y_lo),
            ImVec2(x_step1, y_hi),
            ImVec2(wp.x + 2.0f, y_hi)
        };
        dl->AddConvexPolyFilled(step_poly, 4, IM_COL32(126, 12, 20, 170));

        ImVec2 seam[4] = {
            ImVec2(wp.x + 2.0f, y_hi),
            ImVec2(x_step1, y_hi),
            ImVec2(x_step2, y_lo),
            ImVec2(hx_right, y_lo)
        };
        dl->AddPolyline(seam, 4, IM_COL32(34, 4, 8, 235), 0, std::max(1.5f, 2.0f * ui_mul));
        ImVec2 seam_hi[4] = {
            ImVec2(wp.x + 2.0f, y_hi + 1.8f),
            ImVec2(x_step1 + 1.0f, y_hi + 1.8f),
            ImVec2(x_step2 + 1.0f, y_lo + 1.8f),
            ImVec2(hx_right, y_lo + 1.8f)
        };
        dl->AddPolyline(seam_hi, 4, IM_COL32(246, 114, 120, 140), 0, std::max(1.0f, 1.1f * ui_mul));
    }
}

void draw_lcd_screen_bezel(ImDrawList *dl, ImVec2 b0, ImVec2 b1,
                           float ui_mul, bool compact)
{
    float rnd = compact ? 7.0f : 11.0f;
    /* Matte off-white/silver Gen 1 LCD housing */
    dl->AddRectFilled(b0, b1, IM_COL32(214, 218, 222, 248), rnd);
    dl->AddRect(b0, b1, IM_COL32(32, 6, 10, 235), rnd, 0, std::max(1.4f, 1.8f * ui_mul));
    dl->AddRect(ImVec2(b0.x + 1.5f, b0.y + 1.5f), ImVec2(b1.x - 1.5f, b1.y - 1.5f),
                IM_COL32(245, 248, 250, 200), rnd, 0, 1.0f);

    /* Top twin alignment sensor dots */
    float mid_x = (b0.x + b1.x) * 0.5f;
    float dot_y = b0.y + (compact ? 3.2f : 5.0f) * ui_mul;
    float dot_dx = (compact ? 6.0f : 10.0f) * ui_mul;
    float dot_r = std::max(1.3f, (compact ? 1.5f : 2.1f) * ui_mul);
    dl->AddCircleFilled(ImVec2(mid_x - dot_dx, dot_y), dot_r, IM_COL32(42, 46, 52, 235), 10);
    dl->AddCircleFilled(ImVec2(mid_x + dot_dx, dot_y), dot_r, IM_COL32(42, 46, 52, 235), 10);

    if (!compact && (b1.y - b0.y) > 80.0f) {
        /* Bottom bezel: crimson power dot on left + 3-slot speaker grill on right */
        float bot_y = b1.y - 8.5f * ui_mul;
        float red_x = b0.x + 18.0f * ui_mul;
        float red_r = std::max(2.6f, 4.0f * ui_mul);
        dl->AddCircleFilled(ImVec2(red_x, bot_y), red_r + 1.0f, IM_COL32(55, 18, 22, 240), 14);
        dl->AddCircleFilled(ImVec2(red_x, bot_y), red_r, IM_COL32(226, 46, 54, 255), 14);

        float spk_x1 = b1.x - 16.0f * ui_mul;
        float spk_x0 = spk_x1 - 24.0f * ui_mul;
        for (int k = -1; k <= 1; k++) {
            float sy = bot_y + static_cast<float>(k) * 3.4f * ui_mul;
            dl->AddLine(ImVec2(spk_x0, sy), ImVec2(spk_x1, sy),
                        IM_COL32(56, 60, 68, 235), std::max(1.5f, 1.8f * ui_mul));
        }
    }
}

void update_scale(SDL_Window *window, int ui_theme, int eidos_theme)
{
    int ww = 0, wh = 0;
    if (!SDL_GetWindowSize(window, &ww, &wh) || ww <= 0 || wh <= 0) {
        return;
    }
    float short_side = static_cast<float>(std::min(ww, wh));
    float scale = std::clamp(short_side / 360.0f, 1.50f, 4.20f);
    if (std::fabs(scale - g_applied_scale) > 0.05f ||
        ui_theme != g_applied_theme ||
        eidos_theme != g_applied_eidos_theme) {
        apply_theme(g_base_style, ui_theme, eidos_theme);
        ImGuiStyle s = g_base_style;
        s.ScaleAllSizes(scale * 0.78f);
        s.FontScaleMain = scale * ((g_eidos_font != nullptr) ? 0.90f : 1.00f);
        ImGui::GetStyle() = s;
        g_applied_scale = scale;
        g_applied_theme = ui_theme;
        g_applied_eidos_theme = eidos_theme;
    }
}

bool ensure_init(SDL_Window *window)
{
    if (g_initialized) {
        return true;
    }
    SDL_GLContext ctx = SDL_GL_GetCurrentContext();
    if (window == nullptr || ctx == nullptr) {
        return false;
    }
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; /* Keep CWD clean on Android */
    io.ConfigFlags |= ImGuiConfigFlags_IsTouchScreen;

    int init_theme = host_settings_get() ? host_settings_get()->ui_theme : 0;
    int init_eidos = active_eidos_style();
    apply_theme(g_base_style, init_theme, init_eidos);
    ImGui::GetStyle() = g_base_style;

    if (!ImGui_ImplSDL3_InitForOpenGL(window, ctx)) {
        ImGui::DestroyContext();
        return false;
    }
    if (!ImGui_ImplOpenGL3_Init("#version 300 es")) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        return false;
    }
    g_applied_scale = 0.0f;
    g_applied_theme = init_theme;
    g_applied_eidos_theme = init_eidos;
    g_initialized = 1;
    return true;
}

void help_marker(const char *help)
{
    if (help != nullptr && help[0] != '\0') {
        ImGui::SameLine();
        ImGui::PushID(help);
        bool pokedex = is_pokedex_eidos_mode();
        bool pressed = pokedex
                           ? eidos_button_ex("?##help_btn", ImVec2(0, 0),
                                             get_eidos_palette(active_eidos_style()).accent,
                                             false, true, true, active_eidos_style())
                           : ImGui::SmallButton("?");
        if (pressed) {
            ImGui::OpenPopup("##help_pop");
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", help);
        }
        if (ImGui::BeginPopup("##help_pop")) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
            ImGui::TextUnformatted(help);
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
            if (is_pokedex_eidos_mode()) {
                if (eidos_button_ex("Close##help_close", ImVec2(0, 0),
                                    get_eidos_palette(active_eidos_style()).accent,
                                    true, true, true, active_eidos_style())) {
                    ImGui::CloseCurrentPopup();
                }
            } else if (ImGui::Button("Close")) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
}

bool setting_checkbox(const char *label, const char *help, int *field, bool disabled = false)
{
    bool v = (*field != 0);
    if (disabled) {
        ImGui::BeginDisabled();
    }
    bool changed = ImGui::Checkbox(label, &v);
    if (disabled) {
        ImGui::EndDisabled();
    }
    if (changed) {
        *field = v ? 1 : 0;
        host_settings_save();
    }
    help_marker(help);
    return changed;
}

bool eidos_checkbox(const char *label, const char *help, int opt_id)
{
    bool v = (host_eidos_opt_get(opt_id) != 0);
    bool changed = ImGui::Checkbox(label, &v);
    if (changed) {
        host_eidos_opt_set(opt_id, v ? 1 : 0);
    }
    help_marker(help);
    return changed;
}

bool eidos_combo(const char *label, const char *help, int opt_id,
                 const char *const *items, int count)
{
    int v = host_eidos_opt_get(opt_id);
    if (v < 0 || v >= count) {
        v = 0;
    }
    bool changed = ImGui::Combo(label, &v, items, count);
    if (changed) {
        host_eidos_opt_set(opt_id, v);
    }
    help_marker(help);
    return changed;
}

bool eidos_slider(const char *label, const char *help, int opt_id, int min_v, int max_v)
{
    int v = std::clamp(host_eidos_opt_get(opt_id), min_v, max_v);
    bool changed = ImGui::SliderInt(label, &v, min_v, max_v);
    if (changed) {
        host_eidos_opt_set(opt_id, v);
    }
    help_marker(help);
    return changed;
}

void draw_fps_badge(const SDL_Rect &safe, bool top_right, int ui_theme)
{
    int et = active_eidos_style();
    EidosPalette pal = get_eidos_palette(et);
    ImVec2 pos = top_right
                     ? ImVec2(static_cast<float>(safe.x + safe.w - 12),
                              static_cast<float>(safe.y + 12))
                     : ImVec2(static_cast<float>(safe.x + 12),
                              static_cast<float>(safe.y + 12));
    ImVec2 pivot = top_right ? ImVec2(1.0f, 0.0f) : ImVec2(0.0f, 0.0f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
    ImGui::SetNextWindowBgAlpha(ui_theme == 0 ? 0.0f : 0.55f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav;
    if (ui_theme == 0) {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, eidos_v4(pal.text, 1.0f));
    }
    if (ImGui::Begin("##fps_badge", nullptr, flags)) {
        if (ui_theme == 0) {
            ImVec2 wp = ImGui::GetWindowPos();
            ImVec2 ws = ImGui::GetWindowSize();
            float ui_mul = std::max(1.0f, g_applied_scale * 0.45f);
            ImDrawList *dl = ImGui::GetWindowDrawList();
            draw_chamfer_poly(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y), 5.0f * ui_mul,
                              eidos_u32(pal.body, 238), IM_COL32(214, 36, 46, 245),
                              std::max(1.4f, 1.5f * ui_mul));
        }
        ImGui::Text("%.0f FPS", g_fps);
    }
    ImGui::End();
    if (ui_theme == 0) {
        ImGui::PopStyleColor(1);
        ImGui::PopStyleVar(1);
    }
}

const ImVec4 k_type_colors[18] = {
    ImVec4(0.67f, 0.64f, 0.58f, 1.0f), /* Normal */
    ImVec4(0.75f, 0.19f, 0.16f, 1.0f), /* Fighting */
    ImVec4(0.66f, 0.56f, 0.94f, 1.0f), /* Flying */
    ImVec4(0.63f, 0.25f, 0.63f, 1.0f), /* Poison */
    ImVec4(0.88f, 0.75f, 0.41f, 1.0f), /* Ground */
    ImVec4(0.72f, 0.63f, 0.22f, 1.0f), /* Rock */
    ImVec4(0.66f, 0.72f, 0.13f, 1.0f), /* Bug */
    ImVec4(0.44f, 0.35f, 0.60f, 1.0f), /* Ghost */
    ImVec4(0.72f, 0.72f, 0.82f, 1.0f), /* Steel */
    ImVec4(0.96f, 0.32f, 0.19f, 1.0f), /* Fire */
    ImVec4(0.41f, 0.56f, 0.94f, 1.0f), /* Water */
    ImVec4(0.47f, 0.78f, 0.31f, 1.0f), /* Grass */
    ImVec4(0.97f, 0.82f, 0.19f, 1.0f), /* Electric */
    ImVec4(0.97f, 0.35f, 0.53f, 1.0f), /* Psychic */
    ImVec4(0.60f, 0.85f, 0.85f, 1.0f), /* Ice */
    ImVec4(0.44f, 0.22f, 0.97f, 1.0f), /* Dragon */
    ImVec4(0.44f, 0.35f, 0.28f, 1.0f), /* Dark */
    ImVec4(0.32f, 0.32f, 0.32f, 1.0f)  /* ??? */
};

void format_status_badge(uint8_t status, const char **out_label, ImVec4 *out_col)
{
    /* Gen 5 party status bitmask: 0x07 sleep turns, 0x08 PSN, 0x10 BRN, 0x20 FRZ, 0x40 PAR, 0x80 TOX */
    if ((status & 0x07u) != 0u) {
        *out_label = "SLP";
        *out_col = ImVec4(0.65f, 0.65f, 0.72f, 1.0f);
    } else if ((status & 0x80u) != 0u) {
        *out_label = "TOX";
        *out_col = ImVec4(0.78f, 0.30f, 0.78f, 1.0f);
    } else if ((status & 0x08u) != 0u) {
        *out_label = "PSN";
        *out_col = ImVec4(0.72f, 0.34f, 0.72f, 1.0f);
    } else if ((status & 0x10u) != 0u) {
        *out_label = "BRN";
        *out_col = ImVec4(0.94f, 0.42f, 0.22f, 1.0f);
    } else if ((status & 0x20u) != 0u) {
        *out_label = "FRZ";
        *out_col = ImVec4(0.38f, 0.82f, 0.94f, 1.0f);
    } else if ((status & 0x40u) != 0u) {
        *out_label = "PAR";
        *out_col = ImVec4(0.95f, 0.80f, 0.20f, 1.0f);
    } else {
        *out_label = nullptr;
    }
}

static const char *const k_nature_names[25] = {
    "Hardy", "Lonely", "Brave", "Adamant", "Naughty",
    "Bold", "Docile", "Relaxed", "Impish", "Lax",
    "Timid", "Hasty", "Serious", "Jolly", "Naive",
    "Modest", "Mild", "Quiet", "Bashful", "Rash",
    "Calm", "Gentle", "Sassy", "Careful", "Quirky"
};

static const char *daycare_lang_tag(uint8_t lang)
{
    switch (lang) {
    case 1: return "JP";
    case 2: return "EN";
    case 3: return "FR";
    case 4: return "IT";
    case 5: return "DE";
    case 7: return "ES";
    case 8: return "KO";
    default: return "??";
    }
}

static const char *const k_type_names[18] = {
    "Normal", "Fighting", "Flying", "Poison", "Ground", "Rock",
    "Bug", "Ghost", "Steel", "Fire", "Water", "Grass",
    "Electric", "Psychic", "Ice", "Dragon", "Dark", "???"
};

static const char *const k_egg_group_names[16] = {
    "None", "Monster", "Water 1", "Bug", "Flying", "Field", "Fairy", "Grass",
    "Human-Like", "Water 3", "Mineral", "Amorphous", "Water 2", "Ditto",
    "Dragon", "Undiscovered"
};

static bool dex_icontains(const char *haystack, const char *needle)
{
    if (needle[0] == '\0') {
        return true;
    }
    for (const char *h = haystack; *h != '\0'; h++) {
        const char *p = h;
        const char *q = needle;
        while (*p != '\0' && *q != '\0' &&
               std::tolower(static_cast<unsigned char>(*p)) ==
                   std::tolower(static_cast<unsigned char>(*q))) {
            p++;
            q++;
        }
        if (*q == '\0') {
            return true;
        }
    }
    return false;
}

static int dex_icmp(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        int ca = std::tolower(static_cast<unsigned char>(*a));
        int cb = std::tolower(static_cast<unsigned char>(*b));
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}

static void sync_dex_textures(PokebwDexDetail *out_det, bool *out_have_det)
{
    uint32_t ig = host_dex_icons_gen();
    if (ig != 0u && ig != g_dex_icon_atlas_gen) {
        std::vector<PokebwDexIconAtlas> atlas(1);
        uint32_t got_gen = 0u;
        if (host_dex_icons_copy(atlas.data(), &got_gen) && atlas[0].valid != 0u) {
            constexpr int kCols = 26;
            constexpr int kRows = 25;
            constexpr int kAtlasW = kCols * 32;
            constexpr int kAtlasH = kRows * 32;
            std::vector<uint8_t> rgba(static_cast<size_t>(kAtlasW) * static_cast<size_t>(kAtlasH) * 4u, 0u);
            for (int sp = 1; sp <= POKEBW_DEX_MAX_SPECIES; sp++) {
                int cx = (sp % kCols) * 32;
                int cy = (sp / kCols) * 32;
                int bank = atlas[0].pal_bank[sp] < 3u ? static_cast<int>(atlas[0].pal_bank[sp]) : 0;
                const uint16_t *pal = atlas[0].pal_bgr555[bank];
                const uint8_t *tiles = atlas[0].tiles[sp];
                for (int ty = 0; ty < 4; ty++) {
                    for (int tx = 0; tx < 4; tx++) {
                        const uint8_t *tile = tiles + (ty * 4 + tx) * 32;
                        for (int py = 0; py < 8; py++) {
                            for (int px = 0; px < 4; px++) {
                                uint8_t b = tile[py * 4 + px];
                                uint8_t idx[2] = { static_cast<uint8_t>(b & 0x0Fu),
                                                   static_cast<uint8_t>((b >> 4) & 0x0Fu) };
                                for (int k = 0; k < 2; k++) {
                                    uint8_t ci = idx[k];
                                    if (ci == 0u) {
                                        continue;
                                    }
                                    uint16_t c = pal[ci];
                                    int ox = cx + tx * 8 + px * 2 + k;
                                    int oy = cy + ty * 8 + py;
                                    size_t dst = (static_cast<size_t>(oy) * kAtlasW + static_cast<size_t>(ox)) * 4u;
                                    rgba[dst + 0] = static_cast<uint8_t>(((c & 31u) * 255u + 15u) / 31u);
                                    rgba[dst + 1] = static_cast<uint8_t>((((c >> 5) & 31u) * 255u + 15u) / 31u);
                                    rgba[dst + 2] = static_cast<uint8_t>((((c >> 10) & 31u) * 255u + 15u) / 31u);
                                    rgba[dst + 3] = 255u;
                                }
                            }
                        }
                    }
                }
            }
            if (g_dex_icon_atlas_tex == 0u) {
                glGenTextures(1, &g_dex_icon_atlas_tex);
            }
            if (g_dex_icon_atlas_tex != 0u) {
                GLint prev_tex = 0, prev_align = 4;
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
                glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_align);
                glBindTexture(GL_TEXTURE_2D, g_dex_icon_atlas_tex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, kAtlasW, kAtlasH, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
                glPixelStorei(GL_UNPACK_ALIGNMENT, prev_align);
                glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex));
            }
            g_dex_icon_atlas_gen = got_gen;
        }
    }

    uint32_t dg = host_dex_detail_gen();
    if (dg != 0u && dg != g_dex_sprite_gen) {
        uint32_t got_gen = 0u;
        if (host_dex_detail_copy(&g_cached_dex_detail, &got_gen)) {
            int sw = static_cast<int>(g_cached_dex_detail.sprite_w);
            int sh = static_cast<int>(g_cached_dex_detail.sprite_h);
            if (sw > 0 && sh > 0 && sw <= POKEBW_DEX_SPRITE_MAX && sh <= POKEBW_DEX_SPRITE_MAX) {
                if (g_dex_sprite_tex == 0u) {
                    glGenTextures(1, &g_dex_sprite_tex);
                }
                if (g_dex_sprite_tex != 0u) {
                    GLint prev_tex = 0, prev_align = 4;
                    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
                    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_align);
                    glBindTexture(GL_TEXTURE_2D, g_dex_sprite_tex);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, sw, sh, 0,
                                 GL_RGBA, GL_UNSIGNED_BYTE, g_cached_dex_detail.sprite_rgba);
                    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_align);
                    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex));
                }
                g_dex_sprite_w = sw;
                g_dex_sprite_h = sh;
            } else {
                g_dex_sprite_w = 0;
                g_dex_sprite_h = 0;
            }
            g_dex_sprite_gen = got_gen;
        }
    }

    if (out_det != nullptr) {
        *out_det = g_cached_dex_detail;
    }
    if (out_have_det != nullptr) {
        *out_have_det = (g_cached_dex_detail.valid != 0u);
    }
}

void ensure_map_bg_tex(void)
{
    uint32_t mg = host_map_tex_gen();
    if (mg == 0u || mg == g_map_bg_tex_gen) {
        return;
    }
    static std::vector<uint8_t> rgba;
    rgba.resize(POKEBW_MAP_TEX_BYTES);
    PokebwMapTexMeta meta = {};
    uint32_t got_gen = 0u;
    if (!host_map_tex_copy(&meta, rgba.data(), static_cast<uint32_t>(rgba.size()), &got_gen)) {
        return;
    }
    if (meta.width != POKEBW_MAP_TEX_DIM || meta.height != POKEBW_MAP_TEX_DIM) {
        g_map_bg_tex_gen = got_gen;
        return;
    }
    if (g_map_bg_tex == 0u) {
        glGenTextures(1, &g_map_bg_tex);
    }
    if (g_map_bg_tex != 0u) {
        GLint prev_tex = 0, prev_align = 4;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_align);
        glBindTexture(GL_TEXTURE_2D, g_map_bg_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA,
                     static_cast<GLsizei>(meta.width), static_cast<GLsizei>(meta.height),
                     0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glPixelStorei(GL_UNPACK_ALIGNMENT, prev_align);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prev_tex));
    }
    g_map_bg_meta = meta;
    g_map_bg_tex_gen = got_gen;
}

static float dex_unit_from_w(float inner_w, bool wide)
{
    float ref = wide ? inner_w : (inner_w * 1.45f);
    return std::clamp(ref / 548.0f, 0.85f, 4.20f);
}

static void dex_draw_text_sz(ImDrawList *dl, ImVec2 pos, float font_sz,
                             uint32_t rgb, int32_t sh_rgb,
                             const char *txt, const char *txt_end = nullptr)
{
    if (txt == nullptr || *txt == '\0' || txt == txt_end) {
        return;
    }
    ImFont *font = ImGui::GetFont();
    float sh_off = std::max(1.0f, font_sz * 0.075f);
    if (sh_rgb >= 0) {
        dl->AddText(font, font_sz, ImVec2(pos.x + sh_off, pos.y + sh_off),
                    eidos_u32(static_cast<uint32_t>(sh_rgb), 225), txt, txt_end);
    }
    dl->AddText(font, font_sz, pos, eidos_u32(rgb, 255), txt, txt_end);
}

static ImVec2 dex_calc_text_sz(float font_sz, const char *txt, const char *txt_end = nullptr)
{
    if (txt == nullptr || *txt == '\0' || txt == txt_end) {
        return ImVec2(0.0f, font_sz);
    }
    return ImGui::GetFont()->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, txt, txt_end);
}

static void draw_dex_caught_mark(ImDrawList *dl, ImVec2 center, float r, uint8_t state)
{
    if (state == 2u) {
        dl->AddCircleFilled(center, r, IM_COL32(230, 30, 60, 255), 16);
        dl->PathClear();
        dl->PathArcTo(center, r, 0.0f, 3.14159265f, 12);
        dl->PathFillConvex(IM_COL32(244, 244, 250, 255));
        dl->AddRectFilled(ImVec2(center.x - r, center.y - std::max(1.0f, r * 0.14f)),
                          ImVec2(center.x + r, center.y + std::max(1.0f, r * 0.14f)),
                          IM_COL32(0, 0, 0, 255));
        dl->AddCircle(center, r, IM_COL32(0, 0, 0, 255), 16, std::max(1.2f, r * 0.22f));
        dl->AddCircleFilled(center, std::max(1.6f, r * 0.34f), IM_COL32(252, 252, 255, 255), 12);
        dl->AddCircle(center, std::max(1.6f, r * 0.34f), IM_COL32(0, 0, 0, 255), 12,
                      std::max(1.0f, r * 0.18f));
    } else if (state == 1u) {
        dl->AddCircle(center, r * 0.80f, IM_COL32(213, 213, 213, 245), 16, std::max(1.3f, r * 0.24f));
    }
    /* state == 0: blank left gutter matching recipe_dex.c */
}

static uint32_t dex_type_rgb(uint8_t type_id)
{
    static const uint32_t k_eidos_type_rgb[18] = {
        0xACA494u, 0xC03028u, 0xA890F0u, 0xA040A0u, 0xE0C068u, 0xB8A038u,
        0xA8B820u, 0x705898u, 0xB8B8D0u, 0xF65231u, 0x6890F0u, 0x78C850u,
        0xF8D030u, 0xF85888u, 0x98D8D8u, 0x7038F8u, 0x705848u, 0x525252u
    };
    return k_eidos_type_rgb[type_id < 18u ? static_cast<int>(type_id) : 17];
}

static void draw_dex_panel_frame(ImDrawList *dl, ImVec2 p0, ImVec2 p1, float cut,
                                 uint32_t fill_rgb, uint32_t edge_rgb, float k,
                                 bool with_ink = true)
{
    float bw = std::max(1.2f, 0.95f * k);
    if (with_ink) {
        draw_chamfer_poly(dl, p0, p1, cut, eidos_u32(fill_rgb, 248),
                          IM_COL32(0, 0, 0, 255), bw);
        draw_chamfer_poly(dl, ImVec2(p0.x + bw, p0.y + bw), ImVec2(p1.x - bw, p1.y - bw),
                          std::max(0.0f, cut - bw * 0.5f), 0,
                          eidos_u32(edge_rgb, 255), bw);
    } else {
        draw_chamfer_poly(dl, p0, p1, cut, eidos_u32(fill_rgb, 250),
                          eidos_u32(edge_rgb, 255), bw);
    }
}

static void draw_dex_modal_header(ImDrawList *dl, ImVec2 p0, float w, float h,
                                  const char *title, const char *sub,
                                  const char *right, float k)
{
    ImVec2 p1(p0.x + w, p0.y + h);
    float cut = 6.0f * k;
    float rule_h = std::max(1.5f, 1.2f * k);
    float ink_h = std::max(1.0f, 1.0f * k);
    float body_bot = p1.y - rule_h - ink_h;

    ImVec2 pts[5] = {
        ImVec2(p0.x + cut, p0.y),
        ImVec2(p1.x,       p0.y),
        ImVec2(p1.x,       body_bot),
        ImVec2(p0.x,       body_bot),
        ImVec2(p0.x,       p0.y + cut),
    };
    dl->AddConvexPolyFilled(pts, 5, eidos_u32(0x181818u, 252));
    dl->AddRectFilled(ImVec2(p0.x, body_bot), ImVec2(p1.x, body_bot + rule_h),
                      eidos_u32(0xE61E3Cu, 255));
    dl->AddRectFilled(ImVec2(p0.x, body_bot + rule_h), p1, IM_COL32(0, 0, 0, 255));

    float font_lg = 13.5f * k;
    float cy = (p0.y + body_bot) * 0.5f;
    float ch = 5.0f * k;
    float cx = p0.x + 6.0f * k;
    dl->AddTriangleFilled(ImVec2(cx, cy - ch), ImVec2(cx + ch * 1.1f, cy),
                          ImVec2(cx, cy + ch), eidos_u32(0xE61E3Cu, 255));

    float tx = cx + ch * 1.1f + 6.0f * k;
    float ty = p0.y + ((body_bot - p0.y) - font_lg) * 0.5f;
    dex_draw_text_sz(dl, ImVec2(tx, ty), font_lg, 0xFFFFFFu, 0x393939, title);
    tx += dex_calc_text_sz(font_lg, title).x;

    float right_w = 0.0f;
    if (right != nullptr && right[0] != '\0') {
        right_w = dex_calc_text_sz(font_lg, right).x;
        dex_draw_text_sz(dl, ImVec2(p1.x - right_w - 8.0f * k, ty),
                         font_lg, 0xD5D5D5u, 0x393939, right);
    }
    if (sub != nullptr && sub[0] != '\0') {
        float sx = tx + 6.0f * k;
        dl->AddLine(ImVec2(sx, body_bot - 3.5f * k),
                    ImVec2(sx + 5.0f * k, p0.y + 3.5f * k),
                    eidos_u32(0x525252u, 255), std::max(1.2f, k));
        float sub_max_x = (right_w > 0.0f) ? (p1.x - right_w - 14.0f * k) : (p1.x - 6.0f * k);
        dl->PushClipRect(ImVec2(sx + 8.0f * k, p0.y), ImVec2(std::max(sx + 20.0f, sub_max_x), body_bot), true);
        dex_draw_text_sz(dl, ImVec2(sx + 9.0f * k, ty), font_lg, 0x9C9C9Cu, 0x393939, sub);
        dl->PopClipRect();
    }
}

static void draw_dex_type_tag_upper(ImDrawList *dl, ImVec2 p0, float w, float h,
                                    uint8_t type_id, float k)
{
    int ti = type_id < 18u ? static_cast<int>(type_id) : 17;
    char up[16];
    const char *src = k_type_names[ti];
    int n = 0;
    while (src[n] != '\0' && n + 1 < static_cast<int>(sizeof(up))) {
        up[n] = static_cast<char>(std::toupper(static_cast<unsigned char>(src[n])));
        n++;
    }
    up[n] = '\0';

    ImVec2 p1(p0.x + w, p0.y + h);
    uint32_t bg = dex_type_rgb(type_id);
    uint32_t dark = eidos_mix(bg, 0x000000u, 0.50f);
    /* Flat ui_def_type_tag: solid fill without outer black outline */
    draw_chamfer_poly(dl, p0, p1, 3.0f * k, eidos_u32(bg, 255), 0, 0.0f);
    float font_sm = 9.6f * k;
    ImVec2 tsz = dex_calc_text_sz(font_sm, up);
    float tx = p0.x + (w - tsz.x) * 0.5f;
    float ty = p0.y + (h - tsz.y) * 0.5f;
    dl->PushClipRect(p0, p1, true);
    dex_draw_text_sz(dl, ImVec2(tx, ty), font_sm, 0xFFFFFFu, static_cast<int32_t>(dark), up);
    dl->PopClipRect();
}

static void draw_dex_info_bar(const char *label, const char *val, float k,
                              int eidos_theme, float width_override = 0.0f)
{
    (void)eidos_theme;
    float w = (width_override > 0.0f) ? width_override : std::max(60.0f, ImGui::GetContentRegionAvail().x);
    float font_md = 11.4f * k;
    float h = 15.5f * k;
    ImGui::Dummy(ImVec2(w, h));
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    draw_dex_panel_frame(dl, p0, p1, 3.0f * k, 0x181818u, 0x393939u, k, true);
    float ty = p0.y + (h - font_md) * 0.5f;
    float pad_x = 6.5f * k;
    dex_draw_text_sz(dl, ImVec2(p0.x + pad_x, ty), font_md, 0x9C9C9Cu, 0x393939, label);
    float lw = dex_calc_text_sz(font_md, label).x;
    float vw = dex_calc_text_sz(font_md, val).x;
    float vx = std::max(p0.x + pad_x + lw + 6.0f * k, p1.x - pad_x - vw);
    dl->PushClipRect(ImVec2(p0.x + pad_x + lw + 4.0f * k, p0.y),
                     ImVec2(p1.x - pad_x + 1.0f, p1.y), true);
    dex_draw_text_sz(dl, ImVec2(vx, ty), font_md, 0xFFFFFFu, 0x393939, val);
    dl->PopClipRect();
}

static bool draw_dex_tab_bar(const char *str_id, const char *const *labels, int count,
                             int &active_idx, float k,
                             uint32_t active_fill = 0x780E20u,
                             uint32_t active_edge = 0xE61E3Cu,
                             float max_w = 0.0f, bool draw_rule = true)
{
    float avail_w = (max_w > 0.0f) ? max_w : std::max(80.0f, ImGui::GetContentRegionAvail().x);
    float font_sm = 9.8f * k;
    float gap = 3.5f * k;
    float pad_x = 6.5f * k;
    float tab_h = 14.5f * k;
    int prev_active = active_idx;

    ImGui::PushID(str_id);
    float x_cur = 0.0f;
    for (int i = 0; i < count; i++) {
        ImVec2 tsz = dex_calc_text_sz(font_sm, labels[i]);
        float tw = tsz.x + pad_x * 2.0f;
        if (i > 0 && x_cur + gap + tw <= avail_w) {
            ImGui::SameLine(0.0f, gap);
            x_cur += gap;
        } else if (i > 0) {
            x_cur = 0.0f;
        }
        char bid[48];
        std::snprintf(bid, sizeof(bid), "##dtab_%d", i);
        bool clicked = ImGui::InvisibleButton(bid, ImVec2(tw, tab_h));
        bool hovered = ImGui::IsItemHovered();
        ImVec2 p0 = ImGui::GetItemRectMin();
        ImVec2 p1 = ImGui::GetItemRectMax();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        bool sel = (i == active_idx);
        uint32_t fill = sel ? active_fill : (hovered ? 0x241018u : 0x181818u);
        uint32_t edge = sel ? active_edge : (hovered ? active_fill : 0x393939u);
        draw_dex_panel_frame(dl, p0, p1, 4.0f * k, fill, edge, k, true);
        dex_draw_text_sz(dl, ImVec2(p0.x + (tw - tsz.x) * 0.5f, p0.y + (tab_h - tsz.y) * 0.5f),
                         font_sm, sel ? 0xFFFFFFu : 0x9C9C9Cu, sel ? -1 : 0x393939, labels[i]);
        if (clicked) {
            active_idx = i;
        }
        x_cur += tw;
    }
    if (draw_rule) {
        ImVec2 lp = ImGui::GetCursorScreenPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(lp, ImVec2(lp.x + avail_w, lp.y + std::max(1.2f, 1.0f * k)),
                          eidos_u32(0x780E20u, 255));
        ImGui::Dummy(ImVec2(1.0f, 3.5f * k));
    }
    ImGui::PopID();
    return active_idx != prev_active;
}

static bool draw_dex_footer_btn(const char *key, const char *label, bool active,
                                bool enabled, float k)
{
    float font_sm = 9.8f * k;
    ImVec2 ksz = dex_calc_text_sz(font_sm, key);
    ImVec2 lsz = dex_calc_text_sz(font_sm, label);
    float kw = std::max(ksz.x + 6.0f * k, 13.0f * k);
    float h = 13.5f * k;
    float w = kw + 4.0f * k + lsz.x + 4.0f * k;

    if (!enabled) {
        ImGui::BeginDisabled();
    }
    char bid[64];
    std::snprintf(bid, sizeof(bid), "##df_%s_%s", key, label);
    bool clicked = ImGui::InvisibleButton(bid, ImVec2(w, h));
    bool hovered = enabled && ImGui::IsItemHovered();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (!enabled) {
        ImGui::EndDisabled();
    }

    if (active || hovered) {
        dl->AddRectFilled(p0, p1, eidos_u32(active ? 0x3C0812u : 0x393939u, 220), 2.0f);
    }
    ImVec2 kp0(p0.x + 1.0f, p0.y + 0.5f);
    ImVec2 kp1(kp0.x + kw, p1.y - 0.5f);
    draw_dex_panel_frame(dl, kp0, kp1, 2.2f * k,
                         active ? 0x780E20u : 0x101010u,
                         active ? 0xE61E3Cu : 0x525252u, k * 0.85f, true);
    dex_draw_text_sz(dl, ImVec2(kp0.x + (kw - ksz.x) * 0.5f, kp0.y + ((kp1.y - kp0.y) - ksz.y) * 0.5f),
                     font_sm, 0xFFFFFFu, 0x393939, key);
    dex_draw_text_sz(dl, ImVec2(kp1.x + 4.0f * k, p0.y + (h - lsz.y) * 0.5f),
                     font_sm, enabled ? (active ? 0xFF90A8u : 0xD5D5D5u) : 0x6C707Au,
                     0x393939, label);
    return clicked && enabled;
}

static void format_gender_ratio(uint8_t ratio, char *out, size_t cap)
{
    if (ratio == 255u) {
        std::snprintf(out, cap, "Genderless");
    } else if (ratio == 0u) {
        std::snprintf(out, cap, "100%% M");
    } else if (ratio == 254u) {
        std::snprintf(out, cap, "100%% F");
    } else if (ratio == 31u) {
        std::snprintf(out, cap, "87.5%% M / 12.5%% F");
    } else if (ratio == 63u) {
        std::snprintf(out, cap, "75%% M / 25%% F");
    } else if (ratio == 127u) {
        std::snprintf(out, cap, "50%% M / 50%% F");
    } else if (ratio == 191u) {
        std::snprintf(out, cap, "25%% M / 75%% F");
    } else if (ratio == 225u) {
        std::snprintf(out, cap, "12.5%% M / 87.5%% F");
    } else {
        double f_pct = (static_cast<double>(ratio) * 100.0) / 255.0;
        std::snprintf(out, cap, "%.0f%% M / %.0f%% F", 100.0 - f_pct, f_pct);
    }
}

static void format_dex_evo_desc(const PokebwDexEvo &e, bool trade_fix, char *out, size_t cap)
{
    const char *pname = (e.param_name[0] != '\0') ? e.param_name : "Required Item";

    switch (e.method) {
    case 1: std::snprintf(out, cap, "High Friendship"); break;
    case 2: std::snprintf(out, cap, "Friendship (Day)"); break;
    case 3: std::snprintf(out, cap, "Friendship (Night)"); break;
    case 4: std::snprintf(out, cap, "Lv. %u", (unsigned)e.param); break;
    case 5:
        std::snprintf(out, cap, trade_fix ? "Trade or Lv. 36+" : "Trade");
        break;
    case 6:
        if (e.param_name[0] != '\0') {
            std::snprintf(out, cap, trade_fix ? "Lv-Up / Trade w/ %s" : "Trade w/ %s", pname);
        } else {
            std::snprintf(out, cap, trade_fix ? "Lv-Up / Trade w/ Item #%u" : "Trade w/ Item #%u",
                          (unsigned)e.param);
        }
        break;
    case 7:
        if (trade_fix) {
            std::snprintf(out, cap, "Lv. 36+ or w/ counterpart in party");
        } else {
            std::snprintf(out, cap, "Trade w/ Karrablast / Shelmet");
        }
        break;
    case 8:  std::snprintf(out, cap, "Use %s", pname); break;
    case 9:  std::snprintf(out, cap, "Lv. %u (Atk > Def)", (unsigned)e.param); break;
    case 10: std::snprintf(out, cap, "Lv. %u (Atk = Def)", (unsigned)e.param); break;
    case 11: std::snprintf(out, cap, "Lv. %u (Atk < Def)", (unsigned)e.param); break;
    case 12: std::snprintf(out, cap, "Lv. %u (Personality)", (unsigned)e.param); break;
    case 13: std::snprintf(out, cap, "Lv. %u (Personality)", (unsigned)e.param); break;
    case 14: std::snprintf(out, cap, "Lv. %u", (unsigned)e.param); break;
    case 15: std::snprintf(out, cap, "Lv. 20 (Empty Party Slot + Poke Ball)"); break;
    case 16: std::snprintf(out, cap, "High Beauty (%u)", (unsigned)e.param); break;
    case 17: std::snprintf(out, cap, "Use %s (Male)", pname); break;
    case 18: std::snprintf(out, cap, "Use %s (Female)", pname); break;
    case 19: std::snprintf(out, cap, "Lv-Up w/ %s (Day)", pname); break;
    case 20: std::snprintf(out, cap, "Lv-Up w/ %s (Night)", pname); break;
    case 21:
        std::snprintf(out, cap, "Lv-Up knowing %s",
                      e.param_name[0] != '\0' ? e.param_name : "Move");
        break;
    case 22:
        std::snprintf(out, cap, "Lv-Up w/ %s in party",
                      e.param_name[0] != '\0' ? e.param_name : "Partner");
        break;
    case 23: std::snprintf(out, cap, "Lv. %u (Male)", (unsigned)e.param); break;
    case 24: std::snprintf(out, cap, "Lv. %u (Female)", (unsigned)e.param); break;
    case 25: std::snprintf(out, cap, "Lv-Up in Chargestone Cave"); break;
    case 26: std::snprintf(out, cap, "Lv-Up near Moss Rock (Pinwheel)"); break;
    case 27: std::snprintf(out, cap, "Lv-Up near Ice Rock (Twist Mt.)"); break;
    case 28: std::snprintf(out, cap, "Lv-Up in special Unova zone"); break;
    default: std::snprintf(out, cap, "Method %u", (unsigned)e.method); break;
    }
}

struct TouchDragScrollState {
    bool  pressed_inside = false;
    bool  dragging       = false;
    bool  stopped_fling  = false;
    bool  suppress_click = false;
    float start_y        = 0.0f;
    float start_scroll_y = 0.0f;
    float last_y         = 0.0f;
    float velocity       = 0.0f;
    float fade_alpha     = 0.0f;
    bool  reset_pending  = false;
};

static void touch_drag_scroll_reset(TouchDragScrollState &st)
{
    st.pressed_inside = false;
    st.dragging = false;
    st.stopped_fling = false;
    st.suppress_click = false;
    st.velocity = 0.0f;
    st.fade_alpha = 0.0f;
    st.reset_pending = true;
}

static void touch_drag_scroll_begin(TouchDragScrollState &st, float k)
{
    if (st.reset_pending) {
        st.reset_pending = false;
        ImGui::SetScrollY(0.0f);
    }

    ImVec2 w0 = ImGui::GetWindowPos();
    ImVec2 ws = ImGui::GetWindowSize();
    ImVec2 w1(w0.x + ws.x, w0.y + ws.y);
    ImGuiIO &io = ImGui::GetIO();
    ImVec2 mp = io.MousePos;
    float dt = std::clamp(io.DeltaTime, 0.001f, 0.05f);

    bool in_rect = (mp.x >= w0.x && mp.x <= w1.x && mp.y >= w0.y && mp.y <= w1.y);
    bool hovered_win = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    float max_scroll = ImGui::GetScrollMaxY();
    float cur_scroll = ImGui::GetScrollY();
    float drag_thresh = std::clamp(8.0f * k, 6.0f, 18.0f);
    st.suppress_click = false;

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (in_rect && hovered_win && max_scroll > 0.5f) {
            st.pressed_inside = true;
            st.dragging = false;
            st.stopped_fling = (std::fabs(st.velocity) > 80.0f);
            st.start_y = mp.y;
            st.last_y = mp.y;
            st.start_scroll_y = cur_scroll;
            st.velocity = 0.0f;
        } else {
            st.pressed_inside = false;
            st.dragging = false;
            st.stopped_fling = false;
        }
    }

    if (st.pressed_inside && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        float total_dy = mp.y - st.start_y;
        float step_dy = mp.y - st.last_y;
        st.last_y = mp.y;
        if (!st.dragging && std::fabs(total_dy) >= drag_thresh) {
            st.dragging = true;
            st.start_y = mp.y;
            st.start_scroll_y = cur_scroll;
        }
        if (st.dragging) {
            st.suppress_click = true;
            float target = std::clamp(st.start_scroll_y - (mp.y - st.start_y), 0.0f, max_scroll);
            ImGui::SetScrollY(target);
            float inst_v = -step_dy / dt;
            st.velocity = st.velocity * 0.55f + inst_v * 0.45f;
            st.fade_alpha = 1.0f;
        }
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (st.pressed_inside) {
            if (st.dragging || st.stopped_fling) {
                st.suppress_click = true;
            }
            if (st.dragging) {
                st.velocity = std::clamp(st.velocity, -4000.0f, 4000.0f);
                if (std::fabs(st.velocity) < 35.0f) {
                    st.velocity = 0.0f;
                }
            }
            st.pressed_inside = false;
            st.dragging = false;
            st.stopped_fling = false;
        }
        if (std::fabs(st.velocity) > 5.0f && max_scroll > 0.5f) {
            float next_y = cur_scroll + st.velocity * dt;
            if (next_y <= 0.0f || next_y >= max_scroll) {
                next_y = std::clamp(next_y, 0.0f, max_scroll);
                st.velocity = 0.0f;
            } else {
                st.velocity *= std::exp(-5.5f * dt);
            }
            ImGui::SetScrollY(next_y);
            st.fade_alpha = 1.0f;
        } else {
            st.velocity = 0.0f;
            if (hovered_win && max_scroll > 0.5f && std::fabs(io.MouseWheel) > 0.0f) {
                st.fade_alpha = 1.0f;
            } else {
                st.fade_alpha = std::max(0.0f, st.fade_alpha - dt * 2.2f);
            }
        }
    }
}

static void touch_drag_scroll_end(const TouchDragScrollState &st, float k, uint32_t thumb_rgb = 0xE61E3Cu)
{
    if (st.fade_alpha <= 0.01f) {
        return;
    }
    float max_s = ImGui::GetScrollMaxY();
    if (max_s <= 1.0f) {
        return;
    }

    ImVec2 wp = ImGui::GetWindowPos();
    ImVec2 ws = ImGui::GetWindowSize();
    float bar_w = std::clamp(2.6f * k, 2.5f, 5.0f);
    float pad_v = 3.0f;
    float track_h = std::max(12.0f, ws.y - pad_v * 2.0f);
    float total_h = ws.y + max_s;
    float thumb_h = std::clamp(track_h * (ws.y / total_h), std::max(14.0f, 10.0f * k), track_h);
    float frac = std::clamp(ImGui::GetScrollY() / max_s, 0.0f, 1.0f);
    float ty0 = wp.y + pad_v + frac * (track_h - thumb_h);
    float tx1 = wp.x + ws.x - 1.5f;
    float tx0 = tx1 - bar_w;
    uint8_t a = static_cast<uint8_t>(std::clamp(215.0f * st.fade_alpha, 0.0f, 255.0f));
    ImGui::GetWindowDrawList()->AddRectFilled(
        ImVec2(tx0, ty0), ImVec2(tx1, ty0 + thumb_h),
        eidos_u32(thumb_rgb, a), bar_w * 0.5f);
}

static void draw_dex_move_table(const char *table_id, const PokebwDexMove *moves, int count,
                                int mode, float avail_w, float k)
{
    static TouchDragScrollState s_tbl_scroll[4];
    if (count <= 0) {
        ImGui::TextDisabled("None.");
        return;
    }
    TouchDragScrollState &ts = s_tbl_scroll[mode & 3];
    float font_md = 11.2f * k;
    float font_sm = 9.6f * k;
    float row_h = 19.0f * k;
    float tag_h = 13.0f * k;
    float tag_w = 48.0f * k;
    float scroll_h = std::max(60.0f, ImGui::GetContentRegionAvail().y);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * k, 2.0f * k));
    if (ImGui::BeginChild(table_id, ImVec2(avail_w, scroll_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        touch_drag_scroll_begin(ts, k);
        float row_w = std::max(100.0f, ImGui::GetContentRegionAvail().x);
        float pwr_col_w = std::max(dex_calc_text_sz(font_sm, "Pwr 120").x + 6.0f * k, 44.0f * k);
        float tag_col_w = (mode == 2) ? 0.0f : std::max(dex_calc_text_sz(font_sm, "Lv. 99").x + 8.0f * k, 42.0f * k);

        ImGuiListClipper clipper;
        clipper.Begin(count, row_h + ImGui::GetStyle().ItemSpacing.y);
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                const PokebwDexMove &m = moves[i];
                ImGui::Dummy(ImVec2(row_w, row_h));
                ImVec2 p0 = ImGui::GetItemRectMin();
                ImVec2 p1 = ImGui::GetItemRectMax();
                ImDrawList *dl = ImGui::GetWindowDrawList();
                draw_dex_panel_frame(dl, p0, p1, 3.0f * k, 0x181818u, 0x393939u, k, true);

                float pad_x = 6.5f * k;
                float cy = (p0.y + p1.y) * 0.5f;
                float mx = p0.x + pad_x;

                if (mode != 2) {
                    char tbuf[16];
                    if (mode == 0) {
                        if (m.tag <= 1u) {
                            std::snprintf(tbuf, sizeof(tbuf), "Start");
                        } else {
                            std::snprintf(tbuf, sizeof(tbuf), "Lv. %02u", (unsigned)m.tag);
                        }
                    } else {
                        if (m.tag > 100u) {
                            std::snprintf(tbuf, sizeof(tbuf), "HM%02u", (unsigned)(m.tag - 100u));
                        } else {
                            std::snprintf(tbuf, sizeof(tbuf), "TM%02u", (unsigned)m.tag);
                        }
                    }
                    dex_draw_text_sz(dl, ImVec2(mx, cy - font_sm * 0.5f),
                                     font_sm, 0x9C9C9Cu, 0x393939, tbuf);
                    mx += tag_col_w;
                }

                char pbuf[16];
                if (m.power == 0u) {
                    std::snprintf(pbuf, sizeof(pbuf), "--");
                } else {
                    std::snprintf(pbuf, sizeof(pbuf), "Pwr %u", (unsigned)m.power);
                }
                float pw = dex_calc_text_sz(font_sm, pbuf).x;
                float px = p1.x - pad_x - pw;
                dex_draw_text_sz(dl, ImVec2(px, cy - font_sm * 0.5f),
                                 font_sm, 0xD5D5D5u, 0x393939, pbuf);

                float tgx = p1.x - pad_x - pwr_col_w - tag_w;
                draw_dex_type_tag_upper(dl, ImVec2(tgx, cy - tag_h * 0.5f),
                                        tag_w, tag_h, m.type, k);

                float name_max_x = std::max(mx + 20.0f, tgx - 5.0f * k);
                dl->PushClipRect(ImVec2(mx, p0.y), ImVec2(name_max_x, p1.y), true);
                dex_draw_text_sz(dl, ImVec2(mx, cy - font_md * 0.5f),
                                 font_md, 0xFFFFFFu, 0x393939, m.name);
                dl->PopClipRect();
            }
        }
        touch_drag_scroll_end(ts, k, 0x94EE18u);
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
}

static_assert(sizeof(PokebwMapSnapshot) == 9996u, "PokebwMapSnapshot ABI size mismatch");

enum {
    MAP_TARGET_NONE = 0,
    MAP_TARGET_ITEM = 1,
    MAP_TARGET_WARP = 2,
    MAP_TARGET_ENT  = 3
};

struct MapTrackState {
    uint16_t zone_id;
    int      kind;
    int      idx;
};

static MapTrackState g_map_track = { 0xFFFFu, MAP_TARGET_NONE, -1 };

struct MapRenderOpts {
    float zoom;
    float cam_gx;
    float cam_gz;
    bool  show_exits;
    bool  show_items;
    bool  show_collected;
    bool  show_trainers;
    bool  show_wilds;
    bool  pip_mode;
    bool  exit_labels;
    bool  allow_pan_tap;
    int   track_kind;
    int   track_idx;
    int   pip_preset; /* 0=ALL, 1=ITEMS, 2=CLEAN */
};

struct MapCanvasInteraction {
    bool  panned;
    float pan_dgx;
    float pan_dgz;
    bool  tapped;
    int   tap_kind;
    int   tap_idx;
    int   pip_zoom_delta;
    bool  pip_cycle_preset;
    bool  pip_reset_cam;
};

static uint8_t map_tile_type_at(const PokebwMapSnapshot *amap, int gx, int gz)
{
    int tx = gx - static_cast<int>(amap->origin_x);
    int tz = gz - static_cast<int>(amap->origin_z);
    if (tx < 0 || tx >= static_cast<int>(amap->grid_w) ||
        tz < 0 || tz >= static_cast<int>(amap->grid_h)) {
        return POKEBW_TILE_VOID;
    }
    return POKEBW_TILE_TYPE(amap->tiles[tz * POKEBW_MAP_MAX_W + tx]);
}

static uint8_t map_tile_elev_at(const PokebwMapSnapshot *amap, int gx, int gz)
{
    int tx = gx - static_cast<int>(amap->origin_x);
    int tz = gz - static_cast<int>(amap->origin_z);
    if (tx < 0 || tx >= static_cast<int>(amap->grid_w) ||
        tz < 0 || tz >= static_cast<int>(amap->grid_h)) {
        return 8u;
    }
    return POKEBW_TILE_ELEV(amap->tiles[tz * POKEBW_MAP_MAX_W + tx]);
}

static bool map_tile_is_open(uint8_t t)
{
    return t != POKEBW_TILE_VOID && t != POKEBW_TILE_BLOCKED;
}

static ImU32 map_warp_color(uint8_t kind, int alpha = 255)
{
    switch (kind) {
    case POKEBW_WARP_CENTER: return IM_COL32(222, 24, 74, alpha);
    case POKEBW_WARP_CAVE:   return IM_COL32(255, 189, 41, alpha);
    case POKEBW_WARP_DOOR:   return IM_COL32(0, 213, 197, alpha);
    default:                 return IM_COL32(49, 180, 255, alpha);
    }
}

static uint32_t map_warp_rgb(uint8_t kind)
{
    switch (kind) {
    case POKEBW_WARP_CENTER: return 0xDE184Au;
    case POKEBW_WARP_CAVE:   return 0xFFBD29u;
    case POKEBW_WARP_DOOR:   return 0x00D5C5u;
    default:                 return 0x31B4FFu;
    }
}

static void format_grid_offset(int dx, int dz, char *out, size_t cap)
{
    if (dx == 0 && dz == 0) {
        std::snprintf(out, cap, "Here");
        return;
    }
    int ax = dx < 0 ? -dx : dx;
    int az = dz < 0 ? -dz : dz;
    if (ax > 0 && az > 0) {
        std::snprintf(out, cap, "%d%c %d%c",
                      az, dz < 0 ? 'N' : 'S', ax, dx < 0 ? 'W' : 'E');
    } else if (az > 0) {
        std::snprintf(out, cap, "%d%c", az, dz < 0 ? 'N' : 'S');
    } else {
        std::snprintf(out, cap, "%d%c", ax, dx < 0 ? 'W' : 'E');
    }
}

static void draw_map_pokeball_icon(ImDrawList *dl, ImVec2 c, float r, bool shadow = true)
{
    if (shadow) {
        dl->AddCircleFilled(ImVec2(c.x + r * 0.20f, c.y + r * 0.25f), r * 1.02f,
                            IM_COL32(0, 0, 0, 145), 14);
    }
    dl->PathClear();
    dl->PathArcTo(c, r, -3.14159265f, 0.0f, 12);
    dl->PathFillConvex(IM_COL32(238, 52, 48, 255));
    dl->PathClear();
    dl->PathArcTo(c, r, 0.0f, 3.14159265f, 12);
    dl->PathFillConvex(IM_COL32(246, 246, 250, 255));
    float stroke = std::max(1.1f, r * 0.24f);
    dl->AddCircle(c, r, IM_COL32(16, 18, 22, 255), 14, stroke);
    dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), IM_COL32(16, 18, 22, 255), stroke);
    dl->AddCircleFilled(c, std::max(1.3f, r * 0.30f), IM_COL32(255, 255, 255, 255), 10);
}

static void draw_map_diamond_icon(ImDrawList *dl, ImVec2 c, float r,
                                  ImU32 fill, ImU32 edge, ImU32 ring = 0)
{
    if (ring != 0) {
        dl->AddCircle(c, r + std::max(2.0f, r * 0.45f), ring, 16, std::max(1.2f, r * 0.24f));
    }
    float sh = std::max(1.0f, r * 0.20f);
    dl->AddQuadFilled(ImVec2(c.x + sh, c.y - r + sh), ImVec2(c.x + r + sh, c.y + sh),
                      ImVec2(c.x + sh, c.y + r + sh), ImVec2(c.x - r + sh, c.y + sh),
                      IM_COL32(0, 0, 0, 130));
    ImVec2 top(c.x, c.y - r), right(c.x + r, c.y), bot(c.x, c.y + r), left(c.x - r, c.y);
    dl->AddQuadFilled(top, right, bot, left, fill);
    dl->AddQuad(top, right, bot, left, edge, std::max(1.1f, r * 0.24f));
}

static void draw_map_star4(ImDrawList *dl, ImVec2 c, float r, ImU32 col, ImU32 halo)
{
    dl->AddCircleFilled(c, r * 1.45f, halo, 14);
    float inner = r * 0.36f;
    ImVec2 v1[3] = { ImVec2(c.x, c.y - r), ImVec2(c.x + inner, c.y), ImVec2(c.x - inner, c.y) };
    ImVec2 v2[3] = { ImVec2(c.x, c.y + r), ImVec2(c.x + inner, c.y), ImVec2(c.x - inner, c.y) };
    ImVec2 h1[3] = { ImVec2(c.x - r, c.y), ImVec2(c.x, c.y - inner), ImVec2(c.x, c.y + inner) };
    ImVec2 h2[3] = { ImVec2(c.x + r, c.y), ImVec2(c.x, c.y - inner), ImVec2(c.x, c.y + inner) };
    dl->AddTriangleFilled(v1[0], v1[1], v1[2], col);
    dl->AddTriangleFilled(v2[0], v2[1], v2[2], col);
    dl->AddTriangleFilled(h1[0], h1[1], h1[2], col);
    dl->AddTriangleFilled(h2[0], h2[1], h2[2], col);
    dl->AddCircleFilled(c, std::max(1.2f, r * 0.25f), IM_COL32(255, 255, 255, 255), 8);
}

static void draw_map_dashed_line(ImDrawList *dl, ImVec2 a, ImVec2 b, ImU32 col,
                                 float dash_len, float gap_len, float thick)
{
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist < 1.0f) {
        return;
    }
    float ux = dx / dist;
    float uy = dy / dist;
    for (float cur = 0.0f; cur < dist; cur += dash_len + gap_len) {
        float seg_end = std::min(dist, cur + dash_len);
        dl->AddLine(ImVec2(a.x + ux * cur, a.y + uy * cur),
                    ImVec2(a.x + ux * seg_end, a.y + uy * seg_end),
                    col, thick);
    }
}

static bool resolve_map_track_pos(const PokebwMapSnapshot *amap, int kind, int idx,
                                  float &out_wx, float &out_wz)
{
    if (amap == nullptr || amap->valid == 0u || idx < 0) {
        return false;
    }
    if (kind == MAP_TARGET_ITEM && idx < static_cast<int>(amap->item_count)) {
        out_wx = static_cast<float>(amap->items[idx].gx) + 0.5f;
        out_wz = static_cast<float>(amap->items[idx].gz) + 0.5f;
        return true;
    }
    if (kind == MAP_TARGET_WARP && idx < static_cast<int>(amap->warp_count)) {
        const PokebwMapWarp &wp = amap->warps[idx];
        out_wx = static_cast<float>(wp.gx) + static_cast<float>(std::max<int>(1, (int)wp.size_x)) * 0.5f;
        out_wz = static_cast<float>(wp.gz) + static_cast<float>(std::max<int>(1, (int)wp.size_z)) * 0.5f;
        return true;
    }
    if (kind == MAP_TARGET_ENT && idx < static_cast<int>(amap->entity_count)) {
        const PokebwMapEntity &ent = amap->entities[idx];
        out_wx = static_cast<float>(ent.gx) + static_cast<float>(ent.sub_x) / 256.0f;
        out_wz = static_cast<float>(ent.gz) + static_cast<float>(ent.sub_z) / 256.0f;
        return true;
    }
    return false;
}

static void draw_map_canvas(const char *id, const PokebwMapSnapshot *amap,
                            float canvas_w, float canvas_h, const MapRenderOpts &opts,
                            MapCanvasInteraction *out_act = nullptr)
{
    if (out_act != nullptr) {
        *out_act = {};
    }

    ImGui::InvisibleButton(id, ImVec2(canvas_w, canvas_h));
    bool btn_active = ImGui::IsItemActive();
    bool btn_hovered = ImGui::IsItemHovered();
    bool btn_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool pokedex_mode = (host_settings_get() && host_settings_get()->ui_theme == 0);

    dl->AddRectFilled(p0, p1, IM_COL32(16, 24, 21, 255), opts.pip_mode ? 4.0f : 2.0f);

    if (amap == nullptr || amap->valid == 0u) {
        dl->AddRect(p0, p1,
                    pokedex_mode ? eidos_u32(0x780E20u, 255) : IM_COL32(75, 85, 105, 255),
                    2.0f, 0, 1.5f);
        return;
    }

    ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    float ui_mul = std::max(1.0f, g_applied_scale * (opts.pip_mode ? 0.52f : 0.62f));
    float tile_px = 7.8f * ui_mul * opts.zoom;
    float cam_gx = opts.cam_gx;
    float cam_gz = opts.cam_gz;

    auto g2s = [&](float wx, float wz) -> ImVec2 {
        return ImVec2(center.x + (wx - cam_gx) * tile_px,
                      center.y + (wz - cam_gz) * tile_px);
    };

    dl->PushClipRect(p0, p1, true);

    bool use_real_map = (host_settings_get() == nullptr || host_settings_get()->map_visual_style == 0);
    if (use_real_map) {
        ensure_map_bg_tex();
    }
    bool have_real_tex = use_real_map &&
                         g_map_bg_tex != 0u &&
                         g_map_bg_meta.valid != 0u &&
                         g_map_bg_meta.zone_id == amap->zone_id &&
                         g_map_bg_meta.grid_w > 0u &&
                         g_map_bg_meta.grid_h > 0u;

    if (have_real_tex) {
        /* 1A. Real In-Game Top-Down 3D Render (Ground, Buildings & Trees) */
        ImVec2 tp0 = g2s(static_cast<float>(g_map_bg_meta.origin_x),
                         static_cast<float>(g_map_bg_meta.origin_z));
        ImVec2 tp1 = g2s(static_cast<float>(g_map_bg_meta.origin_x + static_cast<int>(g_map_bg_meta.grid_w)),
                         static_cast<float>(g_map_bg_meta.origin_z + static_cast<int>(g_map_bg_meta.grid_h)));
        dl->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(g_map_bg_tex)), tp0, tp1);

        /* Keep one-way jump ledge chevrons clear over 3D terrain */
        if (tile_px >= 7.0f) {
            for (int tz = 0; tz < static_cast<int>(amap->grid_h); tz++) {
                int world_z = static_cast<int>(amap->origin_z) + tz;
                float y0 = center.y + (static_cast<float>(world_z) - cam_gz) * tile_px;
                float y1 = y0 + tile_px;
                if (y1 < p0.y || y0 > p1.y) continue;
                for (int tx = 0; tx < static_cast<int>(amap->grid_w); tx++) {
                    uint8_t t = POKEBW_TILE_TYPE(amap->tiles[tz * POKEBW_MAP_MAX_W + tx]);
                    if (t < POKEBW_TILE_LEDGE_N || t > POKEBW_TILE_LEDGE_E) continue;
                    int world_x = static_cast<int>(amap->origin_x) + tx;
                    float x0 = center.x + (static_cast<float>(world_x) - cam_gx) * tile_px;
                    float x1 = x0 + tile_px;
                    if (x1 < p0.x || x0 > p1.x) continue;
                    ImVec2 mc((x0 + x1) * 0.5f, (y0 + y1) * 0.5f);
                    float ar = std::max(2.2f, tile_px * 0.26f);
                    if (t == POKEBW_TILE_LEDGE_S) {
                        dl->AddTriangleFilled(ImVec2(mc.x, mc.y + ar * 0.7f), ImVec2(mc.x - ar, mc.y - ar * 0.4f),
                                              ImVec2(mc.x + ar, mc.y - ar * 0.4f), IM_COL32(255, 232, 168, 220));
                    } else if (t == POKEBW_TILE_LEDGE_N) {
                        dl->AddTriangleFilled(ImVec2(mc.x, mc.y - ar * 0.7f), ImVec2(mc.x - ar, mc.y + ar * 0.4f),
                                              ImVec2(mc.x + ar, mc.y + ar * 0.4f), IM_COL32(255, 232, 168, 220));
                    } else if (t == POKEBW_TILE_LEDGE_W) {
                        dl->AddTriangleFilled(ImVec2(mc.x - ar * 0.7f, mc.y), ImVec2(mc.x + ar * 0.4f, mc.y - ar),
                                              ImVec2(mc.x + ar * 0.4f, mc.y + ar), IM_COL32(255, 232, 168, 220));
                    } else {
                        dl->AddTriangleFilled(ImVec2(mc.x + ar * 0.7f, mc.y), ImVec2(mc.x - ar * 0.4f, mc.y - ar),
                                              ImVec2(mc.x - ar * 0.4f, mc.y + ar), IM_COL32(255, 232, 168, 220));
                    }
                }
            }
        }
    } else {
        /* Subtle dark canopy dots in exterior space */
        {
            float dot_step = std::max(10.0f, tile_px * 1.35f);
            float dot_r = std::max(1.2f, tile_px * 0.16f);
            for (float wy = std::floor(cam_gz - (p1.y - p0.y) / (2.0f * tile_px)) - 1.0f;
                 wy <= cam_gz + (p1.y - p0.y) / (2.0f * tile_px) + 1.0f; wy += 2.0f) {
                for (float wx = std::floor(cam_gx - (p1.x - p0.x) / (2.0f * tile_px)) - 1.0f;
                     wx <= cam_gx + (p1.x - p0.x) / (2.0f * tile_px) + 1.0f; wx += 2.0f) {
                    int iwx = static_cast<int>(wx);
                    int iwz = static_cast<int>(wy);
                    if (((iwx * 7 + iwz * 13) & 3) == 0 &&
                        map_tile_type_at(amap, iwx, iwz) == POKEBW_TILE_VOID) {
                        ImVec2 dc = g2s(wx + 0.5f, wy + 0.5f);
                        if (dot_step >= 10.0f) {
                            dl->AddCircleFilled(dc, dot_r, IM_COL32(24, 38, 32, 175), 6);
                        }
                    }
                }
            }
        }

        /* 1. Auto-Tiled Cartographic Terrain & Quantized Elevation */
        for (int tz = 0; tz < static_cast<int>(amap->grid_h); tz++) {
            int world_z = static_cast<int>(amap->origin_z) + tz;
            float y0 = center.y + (static_cast<float>(world_z) - cam_gz) * tile_px;
            float y1 = y0 + tile_px;
            if (y1 < p0.y || y0 > p1.y) {
                continue;
            }
            for (int tx = 0; tx < static_cast<int>(amap->grid_w); tx++) {
                uint8_t raw = amap->tiles[tz * POKEBW_MAP_MAX_W + tx];
                uint8_t t = POKEBW_TILE_TYPE(raw);
                uint8_t elev = POKEBW_TILE_ELEV(raw);
                if (t == POKEBW_TILE_VOID) {
                    continue;
                }
                int world_x = static_cast<int>(amap->origin_x) + tx;
                float x0 = center.x + (static_cast<float>(world_x) - cam_gx) * tile_px;
                float x1 = x0 + tile_px;
                if (x1 < p0.x || x0 > p1.x) {
                    continue;
                }
                ImVec2 q0(x0, y0), q1(x1 + 0.6f, y1 + 0.6f);

                uint8_t tn = map_tile_type_at(amap, world_x, world_z - 1);
                uint8_t ts = map_tile_type_at(amap, world_x, world_z + 1);
                uint8_t tw = map_tile_type_at(amap, world_x - 1, world_z);
                uint8_t te = map_tile_type_at(amap, world_x + 1, world_z);

                if (t == POKEBW_TILE_BLOCKED) {
                    bool near_open = map_tile_is_open(tn) || map_tile_is_open(ts) ||
                                     map_tile_is_open(tw) || map_tile_is_open(te);
                    if (!near_open) {
                        if (((world_x * 5 + world_z * 11) & 3) == 0 && tile_px >= 6.0f) {
                            dl->AddCircleFilled(ImVec2((x0 + x1) * 0.5f, (y0 + y1) * 0.5f),
                                                tile_px * 0.34f, IM_COL32(24, 40, 31, 210), 8);
                        }
                        continue;
                    }
                    dl->AddRectFilled(q0, q1, IM_COL32(38, 44, 54, 255));
                    float cap_h = std::max(1.5f, tile_px * 0.22f);
                    if (map_tile_is_open(tn)) {
                        dl->AddRectFilled(q0, ImVec2(q1.x, y0 + cap_h), IM_COL32(74, 84, 100, 255));
                    }
                    if (map_tile_is_open(ts)) {
                        dl->AddRectFilled(ImVec2(q0.x, y1 - cap_h), q1, IM_COL32(20, 24, 30, 255));
                    }
                    continue;
                } else if (t == POKEBW_TILE_WALKABLE) {
                    ImU32 rcol = (elev > 8u)
                                     ? IM_COL32(96, 92, 82, 255)
                                     : ((elev < 8u) ? IM_COL32(66, 74, 86, 255) : IM_COL32(76, 84, 96, 255));
                    dl->AddRectFilled(q0, q1, rcol);
                    if (((world_x * 11 + world_z * 5) % 7) == 0 && tile_px >= 6.0f) {
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.3f, y0 + tile_px * 0.3f),
                                          ImVec2(x0 + tile_px * 0.5f, y0 + tile_px * 0.5f),
                                          IM_COL32(255, 255, 255, 18));
                    }
                } else if (t == POKEBW_TILE_COUNTER) {
                    dl->AddRectFilled(q0, q1, IM_COL32(120, 60, 70, 255));
                    dl->AddRectFilled(q0, ImVec2(q1.x, y0 + std::max(1.5f, tile_px * 0.25f)),
                                      IM_COL32(186, 106, 118, 255));
                } else if (t == POKEBW_TILE_GRASS || t == POKEBW_TILE_DARK_GRASS) {
                    bool dark = (t == POKEBW_TILE_DARK_GRASS);
                    ImU32 gbase = dark ? IM_COL32(25, 77, 41, 255) : IM_COL32(41, 116, 62, 255);
                    ImU32 gblade = dark ? IM_COL32(53, 140, 76, 235) : IM_COL32(80, 200, 102, 235);
                    ImU32 grim = dark ? IM_COL32(14, 43, 23, 255) : IM_COL32(23, 66, 34, 255);
                    dl->AddRectFilled(q0, q1, gbase);
                    float rim = std::max(1.0f, tile_px * 0.12f);
                    if (tn != t) dl->AddRectFilled(q0, ImVec2(q1.x, y0 + rim), grim);
                    if (ts != t) dl->AddRectFilled(ImVec2(q0.x, y1 - rim), q1, grim);
                    if (tw != t) dl->AddRectFilled(q0, ImVec2(x0 + rim, q1.y), grim);
                    if (te != t) dl->AddRectFilled(ImVec2(x1 - rim, q0.y), q1, grim);
                    if (tile_px >= 6.0f) {
                        float bw = std::max(1.0f, tile_px * 0.12f);
                        float bh = std::max(2.0f, tile_px * 0.34f);
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.24f, y0 + tile_px * 0.30f),
                                          ImVec2(x0 + tile_px * 0.24f + bw, y0 + tile_px * 0.30f + bh), gblade);
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.62f, y0 + tile_px * 0.44f),
                                          ImVec2(x0 + tile_px * 0.62f + bw, y0 + tile_px * 0.44f + bh), gblade);
                        if (dark && tile_px >= 8.0f) {
                            dl->AddRectFilled(ImVec2(x0 + tile_px * 0.44f, y0 + tile_px * 0.18f),
                                              ImVec2(x0 + tile_px * 0.44f + bw, y0 + tile_px * 0.18f + bh), gblade);
                        }
                    }
                } else if (t == POKEBW_TILE_WATER || t == POKEBW_TILE_WATERFALL) {
                    bool is_wf = (t == POKEBW_TILE_WATERFALL);
                    auto is_w = [](uint8_t nb) {
                        return nb == POKEBW_TILE_WATER || nb == POKEBW_TILE_WATERFALL;
                    };
                    bool shore = !is_w(tn) || !is_w(ts) || !is_w(tw) || !is_w(te);
                    ImU32 wcol = is_wf ? IM_COL32(52, 146, 232, 255)
                                       : (shore ? IM_COL32(42, 118, 200, 255) : IM_COL32(26, 82, 148, 255));
                    dl->AddRectFilled(q0, q1, wcol);
                    float foam = std::max(1.2f, tile_px * 0.18f);
                    if (!is_w(tn)) dl->AddRectFilled(q0, ImVec2(q1.x, y0 + foam), IM_COL32(158, 234, 255, 225));
                    if (!is_w(ts)) dl->AddRectFilled(ImVec2(q0.x, y1 - foam * 0.8f), q1, IM_COL32(158, 234, 255, 185));
                    if (!is_w(tw)) dl->AddRectFilled(q0, ImVec2(x0 + foam, q1.y), IM_COL32(158, 234, 255, 210));
                    if (!is_w(te)) dl->AddRectFilled(ImVec2(x1 - foam * 0.8f, q0.y), q1, IM_COL32(158, 234, 255, 185));
                    if (is_wf) {
                        float st = std::max(1.2f, tile_px * 0.15f);
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.25f, y0 + tile_px * 0.15f),
                                          ImVec2(x0 + tile_px * 0.25f + st, y1 - tile_px * 0.15f),
                                          IM_COL32(224, 248, 255, 220));
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.65f, y0 + tile_px * 0.20f),
                                          ImVec2(x0 + tile_px * 0.65f + st, y1 - tile_px * 0.10f),
                                          IM_COL32(224, 248, 255, 200));
                    } else if (!shore && ((world_x + world_z) % 3) == 0 && tile_px >= 6.5f) {
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.22f, y0 + tile_px * 0.48f),
                                          ImVec2(x0 + tile_px * 0.72f, y0 + tile_px * 0.58f),
                                          IM_COL32(94, 168, 240, 190));
                    }
                } else if (t == POKEBW_TILE_PUDDLE) {
                    dl->AddRectFilled(q0, q1, IM_COL32(76, 84, 96, 255));
                    dl->AddRectFilled(ImVec2(x0 + tile_px * 0.15f, y0 + tile_px * 0.15f),
                                      ImVec2(x1 - tile_px * 0.15f, y1 - tile_px * 0.15f),
                                      IM_COL32(58, 114, 174, 225), 2.0f);
                } else if (t == POKEBW_TILE_SAND) {
                    dl->AddRectFilled(q0, q1, IM_COL32(200, 182, 130, 255));
                    if (((world_x + world_z * 3) % 3) == 0 && tile_px >= 6.0f) {
                        dl->AddRectFilled(ImVec2(x0 + tile_px * 0.30f, y0 + tile_px * 0.45f),
                                          ImVec2(x0 + tile_px * 0.44f, y0 + tile_px * 0.59f),
                                          IM_COL32(158, 138, 92, 210));
                    }
                } else if (t == POKEBW_TILE_SNOW_ICE) {
                    dl->AddRectFilled(q0, q1, IM_COL32(178, 212, 232, 255));
                    if (((world_x + world_z) & 1) == 0 && tile_px >= 7.0f) {
                        dl->AddLine(ImVec2(x0 + tile_px * 0.25f, y0 + tile_px * 0.70f),
                                    ImVec2(x0 + tile_px * 0.70f, y0 + tile_px * 0.25f),
                                    IM_COL32(230, 246, 255, 190), 1.2f);
                    }
                } else if (t >= POKEBW_TILE_LEDGE_N && t <= POKEBW_TILE_LEDGE_E) {
                    dl->AddRectFilled(q0, q1, IM_COL32(76, 84, 96, 255));
                    float lip = std::max(2.0f, tile_px * 0.28f);
                    ImVec2 mc((x0 + x1) * 0.5f, (y0 + y1) * 0.5f);
                    float ar = std::max(2.2f, tile_px * 0.26f);
                    if (t == POKEBW_TILE_LEDGE_S) {
                        dl->AddRectFilled(ImVec2(x0, mc.y - lip * 0.4f), ImVec2(q1.x, mc.y + lip * 0.6f), IM_COL32(143, 114, 70, 255));
                        dl->AddRectFilled(ImVec2(x0, mc.y + lip * 0.6f), ImVec2(q1.x, mc.y + lip * 1.3f), IM_COL32(24, 18, 12, 225));
                        if (tile_px >= 7.0f) {
                            dl->AddTriangleFilled(ImVec2(mc.x, mc.y + ar * 0.7f), ImVec2(mc.x - ar, mc.y - ar * 0.4f),
                                                  ImVec2(mc.x + ar, mc.y - ar * 0.4f), IM_COL32(255, 232, 168, 240));
                        }
                    } else if (t == POKEBW_TILE_LEDGE_N) {
                        dl->AddRectFilled(ImVec2(x0, mc.y - lip * 0.6f), ImVec2(q1.x, mc.y + lip * 0.4f), IM_COL32(143, 114, 70, 255));
                        if (tile_px >= 7.0f) {
                            dl->AddTriangleFilled(ImVec2(mc.x, mc.y - ar * 0.7f), ImVec2(mc.x - ar, mc.y + ar * 0.4f),
                                                  ImVec2(mc.x + ar, mc.y + ar * 0.4f), IM_COL32(255, 232, 168, 240));
                        }
                    } else if (t == POKEBW_TILE_LEDGE_W) {
                        dl->AddRectFilled(ImVec2(mc.x - lip * 0.5f, y0), ImVec2(mc.x + lip * 0.5f, q1.y), IM_COL32(143, 114, 70, 255));
                        if (tile_px >= 7.0f) {
                            dl->AddTriangleFilled(ImVec2(mc.x - ar * 0.7f, mc.y), ImVec2(mc.x + ar * 0.4f, mc.y - ar),
                                                  ImVec2(mc.x + ar * 0.4f, mc.y + ar), IM_COL32(255, 232, 168, 240));
                        }
                    } else {
                        dl->AddRectFilled(ImVec2(mc.x - lip * 0.5f, y0), ImVec2(mc.x + lip * 0.5f, q1.y), IM_COL32(143, 114, 70, 255));
                        if (tile_px >= 7.0f) {
                            dl->AddTriangleFilled(ImVec2(mc.x + ar * 0.7f, mc.y), ImVec2(mc.x - ar * 0.4f, mc.y - ar),
                                                  ImVec2(mc.x - ar * 0.4f, mc.y + ar), IM_COL32(255, 232, 168, 240));
                        }
                    }
                }

                /* Elevation contour drop-shadow cast from north higher tile */
                if (tn != POKEBW_TILE_VOID && map_tile_elev_at(amap, world_x, world_z - 1) > elev) {
                    dl->AddRectFilled(q0, ImVec2(q1.x, y0 + std::max(2.0f, tile_px * 0.26f)),
                                      IM_COL32(8, 10, 14, 135));
                }
            }
        }
    }

    /* 2. World-aligned tactical grid */
    if ((!have_real_tex || !opts.pip_mode) && tile_px * 4.0f >= 14.0f) {
        ImU32 grid_col = have_real_tex ? IM_COL32(255, 255, 255, 24) : IM_COL32(28, 72, 74, 52);
        int x_start = (static_cast<int>(std::floor(cam_gx - (p1.x - p0.x) / (2.0f * tile_px))) / 4) * 4;
        int x_end = static_cast<int>(std::ceil(cam_gx + (p1.x - p0.x) / (2.0f * tile_px))) + 4;
        for (int wx = x_start; wx <= x_end; wx += 4) {
            float sx = g2s(static_cast<float>(wx), cam_gz).x;
            dl->AddLine(ImVec2(sx, p0.y), ImVec2(sx, p1.y), grid_col, 1.0f);
        }
        int z_start = (static_cast<int>(std::floor(cam_gz - (p1.y - p0.y) / (2.0f * tile_px))) / 4) * 4;
        int z_end = static_cast<int>(std::ceil(cam_gz + (p1.y - p0.y) / (2.0f * tile_px))) + 4;
        for (int wz = z_start; wz <= z_end; wz += 4) {
            float sy = g2s(cam_gx, static_cast<float>(wz)).y;
            dl->AddLine(ImVec2(p0.x, sy), ImVec2(p1.x, sy), grid_col, 1.0f);
        }
    }

    /* 3. Warps / Exits & Smart Non-Overlapping Labels */
    if (opts.show_exits) {
        struct LabelBox { float x0, y0, x1, y1; };
        LabelBox placed[8];
        int placed_n = 0;

        for (int w = 0; w < static_cast<int>(amap->warp_count) && w < POKEBW_MAP_MAX_WARPS; w++) {
            const PokebwMapWarp &wp = amap->warps[w];
            ImVec2 w0 = g2s(static_cast<float>(wp.gx), static_cast<float>(wp.gz));
            ImVec2 w1 = g2s(static_cast<float>(wp.gx + std::max<int>(1, (int)wp.size_x)),
                            static_cast<float>(wp.gz + std::max<int>(1, (int)wp.size_z)));
            ImU32 wfill = map_warp_color(wp.kind, 95);
            ImU32 wedge = map_warp_color(wp.kind, 235);
            dl->AddRectFilled(w0, w1, wfill);
            dl->AddRect(w0, w1, wedge, 0.0f, 0, 1.6f);

            if (opts.exit_labels && !opts.pip_mode && wp.dest_name[0] != '\0' && placed_n < 8) {
                int dx_p = static_cast<int>(wp.gx) - static_cast<int>(amap->player_gx);
                int dz_p = static_cast<int>(wp.gz) - static_cast<int>(amap->player_gz);
                if (dx_p * dx_p + dz_p * dz_p > 46 * 46) {
                    continue;
                }
                char lbl[36];
                bool off_r = (w0.x >= p1.x - 4.0f);
                bool off_l = (w1.x <= p0.x + 4.0f);
                if (wp.kind == POKEBW_WARP_ROUTE && off_r) {
                    std::snprintf(lbl, sizeof(lbl), "%s >", wp.dest_name);
                } else if (wp.kind == POKEBW_WARP_ROUTE && off_l) {
                    std::snprintf(lbl, sizeof(lbl), "< %s", wp.dest_name);
                } else {
                    std::snprintf(lbl, sizeof(lbl), "%s", wp.dest_name);
                }
                float fsz = std::clamp(tile_px * 0.92f, 9.5f * ui_mul, 12.5f * ui_mul);
                ImVec2 tsz = dex_calc_text_sz(fsz, lbl);
                float pad_x = 5.0f * ui_mul;
                float bw = tsz.x + pad_x * 2.0f;
                float bh = tsz.y + 4.0f * ui_mul;
                float cx_l = (w0.x + w1.x) * 0.5f;
                float bx0 = std::clamp(cx_l - bw * 0.5f, p0.x + 4.0f, p1.x - bw - 4.0f);
                float by0 = (w0.y - bh - 4.0f > p0.y + 20.0f * ui_mul)
                                ? (w0.y - bh - 4.0f)
                                : (w1.y + 4.0f);
                by0 = std::clamp(by0, p0.y + 4.0f, p1.y - bh - 22.0f * ui_mul);
                float bx1 = bx0 + bw;
                float by1 = by0 + bh;
                bool overlap = false;
                for (int pi = 0; pi < placed_n; pi++) {
                    if (bx0 < placed[pi].x1 + 3.0f && bx1 + 3.0f > placed[pi].x0 &&
                        by0 < placed[pi].y1 + 3.0f && by1 + 3.0f > placed[pi].y0) {
                        overlap = true;
                        break;
                    }
                }
                if (!overlap) {
                    placed[placed_n++] = { bx0, by0, bx1, by1 };
                    draw_dex_panel_frame(dl, ImVec2(bx0, by0), ImVec2(bx1, by1),
                                         2.2f * ui_mul, 0x101216u, map_warp_rgb(wp.kind),
                                         ui_mul * 0.85f, true);
                    dex_draw_text_sz(dl, ImVec2(bx0 + pad_x, by0 + 2.0f * ui_mul),
                                     fsz, 0xFFFFFFu, 0x393939, lbl);
                }
            }
        }
    }

    /* 4. Live Trainers, NPCs, Overworld Wilds & Follower */
    for (int i = 0; i < static_cast<int>(amap->entity_count) && i < POKEBW_MAP_MAX_ENTITIES; i++) {
        const PokebwMapEntity &ent = amap->entities[i];
        bool is_tr = (ent.kind == POKEBW_ENT_NPC ||
                      ent.kind == POKEBW_ENT_TRAINER_ACTIVE ||
                      ent.kind == POKEBW_ENT_TRAINER_DEFEATED);
        bool is_wl = (ent.kind == POKEBW_ENT_WILD ||
                      ent.kind == POKEBW_ENT_WILD_SHINY ||
                      ent.kind == POKEBW_ENT_FOLLOWER);
        if ((is_tr && !opts.show_trainers) || (is_wl && !opts.show_wilds)) {
            continue;
        }
        float wx = static_cast<float>(ent.gx) + static_cast<float>(ent.sub_x) / 256.0f;
        float wz = static_cast<float>(ent.gz) + static_cast<float>(ent.sub_z) / 256.0f;
        ImVec2 ep = g2s(wx, wz);

        if (ent.kind == POKEBW_ENT_TRAINER_ACTIVE) {
            static const int k_dx[4] = { 0, 0, -1, 1 };
            static const int k_dz[4] = { -1, 1, 0, 0 };
            int d = ent.dir < 4u ? static_cast<int>(ent.dir) : 1;
            int sr = std::min<int>(8, static_cast<int>(ent.sight_range));
            for (int step = 1; step <= sr; step++) {
                int fgx = static_cast<int>(ent.gx) + k_dx[d] * step;
                int fgz = static_cast<int>(ent.gz) + k_dz[d] * step;
                uint8_t ft = map_tile_type_at(amap, fgx, fgz);
                if (ft == POKEBW_TILE_BLOCKED || ft == POKEBW_TILE_VOID) {
                    break;
                }
                ImVec2 c0 = g2s(static_cast<float>(fgx) + 0.14f, static_cast<float>(fgz) + 0.14f);
                ImVec2 c1 = g2s(static_cast<float>(fgx) + 0.86f, static_cast<float>(fgz) + 0.86f);
                int alpha = std::max(18, 76 - step * 11);
                dl->AddRectFilled(c0, c1, IM_COL32(230, 30, 60, alpha), 1.5f);
            }
            float rad = std::clamp(tile_px * 0.36f, 3.2f, 8.0f);
            dl->AddCircleFilled(ep, rad + 1.2f, IM_COL32(0, 0, 0, 225), 12);
            dl->AddCircleFilled(ep, rad, IM_COL32(222, 24, 74, 255), 12);
            dl->AddCircleFilled(ImVec2(ep.x + k_dx[d] * rad * 0.45f,
                                       ep.y + k_dz[d] * rad * 0.45f),
                                std::max(1.2f, rad * 0.38f), IM_COL32(255, 255, 255, 235), 8);
        } else if (ent.kind == POKEBW_ENT_TRAINER_DEFEATED) {
            float rad = std::clamp(tile_px * 0.28f, 2.5f, 6.2f);
            dl->AddCircleFilled(ep, rad + 1.0f, IM_COL32(0, 0, 0, 195), 10);
            dl->AddCircleFilled(ep, rad, IM_COL32(140, 146, 158, 235), 10);
        } else if (ent.kind == POKEBW_ENT_NPC) {
            float rad = std::clamp(tile_px * 0.30f, 2.6f, 6.5f);
            dl->AddCircleFilled(ep, rad + 1.0f, IM_COL32(0, 0, 0, 210), 10);
            dl->AddCircleFilled(ep, rad, IM_COL32(57, 255, 189, 255), 10);
        } else if (ent.kind == POKEBW_ENT_WILD_SHINY) {
            draw_map_star4(dl, ep, std::clamp(tile_px * 0.48f, 4.5f, 11.0f),
                           IM_COL32(255, 218, 56, 255), IM_COL32(255, 165, 24, 95));
        } else if (ent.kind == POKEBW_ENT_WILD) {
            float rad = std::clamp(tile_px * 0.30f, 2.6f, 6.5f);
            dl->AddCircleFilled(ep, rad + 1.1f, IM_COL32(10, 34, 18, 225), 10);
            dl->AddCircleFilled(ep, rad, IM_COL32(94, 238, 128, 245), 10);
        } else if (ent.kind == POKEBW_ENT_FOLLOWER) {
            float rad = std::clamp(tile_px * 0.33f, 2.8f, 7.0f);
            dl->AddCircleFilled(ep, rad + 1.2f, IM_COL32(0, 0, 0, 235), 10);
            dl->AddCircleFilled(ep, rad, IM_COL32(57, 255, 189, 255), 10);
        } else if (ent.kind == POKEBW_ENT_CUT_TREE) {
            float rad = std::clamp(tile_px * 0.40f, 3.6f, 8.8f);
            dl->AddCircleFilled(ImVec2(ep.x + 1.0f, ep.y + 1.2f), rad, IM_COL32(0, 0, 0, 165), 10);
            dl->AddCircleFilled(ep, rad + 1.1f, IM_COL32(16, 46, 18, 255), 10);
            dl->AddCircleFilled(ep, rad, IM_COL32(72, 212, 74, 255), 10);
            dl->AddLine(ImVec2(ep.x - rad * 0.55f, ep.y + rad * 0.55f),
                        ImVec2(ep.x + rad * 0.55f, ep.y - rad * 0.55f),
                        IM_COL32(255, 255, 255, 245), std::max(1.4f, rad * 0.30f));
        } else if (ent.kind == POKEBW_ENT_BOULDER) {
            float rad = std::clamp(tile_px * 0.40f, 3.6f, 8.8f);
            dl->AddCircleFilled(ImVec2(ep.x + 1.0f, ep.y + 1.2f), rad, IM_COL32(0, 0, 0, 165), 8);
            dl->AddCircleFilled(ep, rad + 1.1f, IM_COL32(26, 20, 14, 255), 8);
            dl->AddCircleFilled(ep, rad, IM_COL32(182, 144, 102, 255), 8);
            dl->AddCircleFilled(ImVec2(ep.x - rad * 0.26f, ep.y - rad * 0.26f),
                                std::max(1.2f, rad * 0.34f), IM_COL32(236, 212, 180, 225), 6);
        }
    }

    /* 5. Tracked Waypoint Guide Line & Pulsing Target Ring */
    float p_wx = static_cast<float>(amap->player_gx) + static_cast<float>(amap->player_sub_x) / 256.0f;
    float p_wz = static_cast<float>(amap->player_gz) + static_cast<float>(amap->player_sub_z) / 256.0f;
    ImVec2 pp = g2s(p_wx, p_wz);
    float twx = 0.0f, twz = 0.0f;
    if (resolve_map_track_pos(amap, opts.track_kind, opts.track_idx, twx, twz)) {
        ImVec2 tp = g2s(twx, twz);
        draw_map_dashed_line(dl, pp, tp, IM_COL32(90, 245, 255, 215),
                             6.0f * ui_mul, 4.0f * ui_mul, std::max(1.6f, 1.8f * ui_mul));
        dl->AddCircle(tp, std::clamp(tile_px * 0.78f, 8.5f, 18.0f),
                      IM_COL32(90, 245, 255, 245), 20, std::max(1.6f, 1.8f * ui_mul));
    }

    /* 6. Items & Off-Screen Edge Chevrons */
    if (opts.show_items) {
        for (int i = 0; i < static_cast<int>(amap->item_count) && i < POKEBW_MAP_MAX_ITEMS; i++) {
            const PokebwMapItem &it = amap->items[i];
            if (it.collected != 0u && !opts.show_collected) {
                continue;
            }
            ImVec2 ip = g2s(static_cast<float>(it.gx) + 0.5f,
                            static_cast<float>(it.gz) + 0.5f);
            bool in_view = (ip.x >= p0.x + 5.0f && ip.x <= p1.x - 5.0f &&
                            ip.y >= p0.y + 5.0f && ip.y <= p1.y - 5.0f);
            if (!in_view) {
                if (it.collected == 0u) {
                    float dx = ip.x - center.x;
                    float dy = ip.y - center.y;
                    float margin = 8.0f * ui_mul;
                    float half_w = (p1.x - p0.x) * 0.5f - margin;
                    float half_h = (p1.y - p0.y) * 0.5f - margin;
                    float sc = std::min(dx != 0.0f ? half_w / std::fabs(dx) : 1e6f,
                                        dy != 0.0f ? half_h / std::fabs(dy) : 1e6f);
                    if (sc < 1.0f) {
                        float ex = center.x + dx * sc;
                        float ey = center.y + dy * sc;
                        float len = std::sqrt(dx * dx + dy * dy);
                        float ux = (len > 0.01f) ? (dx / len) : 0.0f;
                        float uy = (len > 0.01f) ? (dy / len) : -1.0f;
                        float a_tip = 5.5f * ui_mul;
                        float a_back = 4.5f * ui_mul;
                        float a_wing = 4.0f * ui_mul;
                        ImU32 acol = (it.kind == POKEBW_ITEM_BALL)
                                         ? IM_COL32(255, 85, 75, 240)
                                         : IM_COL32(255, 218, 56, 240);
                        dl->AddTriangleFilled(
                            ImVec2(ex + ux * a_tip, ey + uy * a_tip),
                            ImVec2(ex - ux * a_back - uy * a_wing, ey - uy * a_back + ux * a_wing),
                            ImVec2(ex - ux * a_back + uy * a_wing, ey - uy * a_back - ux * a_wing),
                            acol);
                    }
                }
                continue;
            }

            if (it.collected != 0u) {
                float cr = std::clamp(tile_px * 0.34f, 3.5f, 8.0f);
                dl->AddCircleFilled(ip, cr, IM_COL32(142, 148, 160, 145), 12);
                dl->AddCircle(ip, cr + 0.4f, IM_COL32(90, 96, 108, 175), 12, 1.1f);
            } else if (it.kind == POKEBW_ITEM_BALL) {
                draw_map_pokeball_icon(dl, ip, std::clamp(tile_px * 0.46f, 4.2f, 12.0f));
            } else {
                ImU32 ring = (it.kind == POKEBW_ITEM_HIDDEN_DAILY)
                                 ? IM_COL32(206, 120, 255, 230)
                                 : IM_COL32(255, 220, 80, 130);
                draw_map_diamond_icon(dl, ip, std::clamp(tile_px * 0.50f, 4.4f, 13.0f),
                                      IM_COL32(255, 214, 48, 255), IM_COL32(34, 26, 8, 255), ring);
            }
        }
    }

    /* 7. Player Chevron (0=N, 1=S, 2=W, 3=E) */
    {
        static const float k_dir_dx[4] = { 0.0f, 0.0f, -1.0f, 1.0f };
        static const float k_dir_dy[4] = { -1.0f, 1.0f, 0.0f, 0.0f };
        int d = amap->player_dir < 4u ? static_cast<int>(amap->player_dir) : 1;
        float ux = k_dir_dx[d], uy = k_dir_dy[d];
        float pr = std::clamp(tile_px * 0.58f, 5.0f, 13.5f);
        dl->AddCircleFilled(pp, pr * 1.30f, IM_COL32(0, 213, 197, 72), 14);
        ImVec2 tip(pp.x + ux * (pr + 2.0f), pp.y + uy * (pr + 2.0f));
        ImVec2 b1(pp.x - ux * pr - uy * pr * 0.80f, pp.y - uy * pr + ux * pr * 0.80f);
        ImVec2 b2(pp.x - ux * pr + uy * pr * 0.80f, pp.y - uy * pr - ux * pr * 0.80f);
        dl->AddTriangleFilled(tip, b1, b2, IM_COL32(255, 255, 255, 255));
        dl->AddTriangle(tip, b1, b2, IM_COL32(10, 14, 22, 255), std::max(1.5f, 1.4f * ui_mul));
    }

    /* 8. Overlaid In-Map Corner HUD Pills */
    bool consumed_corner_click = false;
    if (opts.pip_mode) {
        /* Top-Left Route + Counts Pill */
        float fsz = std::clamp(9.2f * ui_mul, 10.0f, 18.0f);
        float ph = fsz + 7.0f * ui_mul;
        char zshort[28];
        std::snprintf(zshort, sizeof(zshort), "%s", amap->zone_name);
        if (std::strlen(zshort) > 15) {
            zshort[13] = '.';
            zshort[14] = '.';
            zshort[15] = '\0';
        }
        char bbuf[8], hbuf[8];
        std::snprintf(bbuf, sizeof(bbuf), "%u", (unsigned)amap->uncollected_balls);
        std::snprintf(hbuf, sizeof(hbuf), "%u", (unsigned)amap->uncollected_hidden);
        float zw = dex_calc_text_sz(fsz, zshort).x;
        float bw_t = dex_calc_text_sz(fsz, bbuf).x;
        float hw_t = dex_calc_text_sz(fsz, hbuf).x;
        float icon_r = std::max(3.2f, fsz * 0.34f);
        float pw = 8.0f * ui_mul + zw + 8.0f * ui_mul + icon_r * 2.0f + 3.0f * ui_mul + bw_t +
                   6.0f * ui_mul + icon_r * 2.0f + 3.0f * ui_mul + hw_t + 6.0f * ui_mul;
        float max_pw = (p1.x - p0.x) * 0.62f;
        pw = std::min(pw, max_pw);
        ImVec2 tp0(p0.x + 4.0f * ui_mul, p0.y + 4.0f * ui_mul);
        ImVec2 tp1(tp0.x + pw, tp0.y + ph);
        draw_dex_panel_frame(dl, tp0, tp1, 2.2f * ui_mul, 0x0A0E12u, 0x780E20u, ui_mul * 0.8f, true);
        dl->PushClipRect(ImVec2(tp0.x + 2.0f, tp0.y), ImVec2(tp1.x - 2.0f, tp1.y), true);
        float tx = tp0.x + 6.0f * ui_mul;
        float ty = tp0.y + (ph - fsz) * 0.5f;
        dex_draw_text_sz(dl, ImVec2(tx, ty), fsz, 0xFFFFFFu, 0x393939, zshort);
        tx += zw + 7.0f * ui_mul;
        draw_map_pokeball_icon(dl, ImVec2(tx + icon_r, tp0.y + ph * 0.5f), icon_r, false);
        tx += icon_r * 2.0f + 3.0f * ui_mul;
        dex_draw_text_sz(dl, ImVec2(tx, ty), fsz, 0xFF6458u, 0x393939, bbuf);
        tx += bw_t + 6.0f * ui_mul;
        draw_map_diamond_icon(dl, ImVec2(tx + icon_r, tp0.y + ph * 0.5f), icon_r,
                              IM_COL32(255, 212, 50, 255), IM_COL32(34, 24, 6, 255));
        tx += icon_r * 2.0f + 3.0f * ui_mul;
        dex_draw_text_sz(dl, ImVec2(tx, ty), fsz, 0xFFD432u, 0x393939, hbuf);
        dl->PopClipRect();

        /* Top-Right [- | + | N] Pill */
        float seg_w = ph * 1.10f;
        float zbw = seg_w * 3.0f;
        ImVec2 zp0(p1.x - zbw - 4.0f * ui_mul, p0.y + 4.0f * ui_mul);
        ImVec2 zp1(zp0.x + zbw, zp0.y + ph);
        draw_dex_panel_frame(dl, zp0, zp1, 2.2f * ui_mul, 0x0A0E12u, 0x525252u, ui_mul * 0.8f, true);
        dl->AddLine(ImVec2(zp0.x + seg_w, zp0.y + 3.0f), ImVec2(zp0.x + seg_w, zp1.y - 3.0f),
                    eidos_u32(0x393939u, 255), 1.0f);
        dl->AddLine(ImVec2(zp0.x + seg_w * 2.0f, zp0.y + 3.0f), ImVec2(zp0.x + seg_w * 2.0f, zp1.y - 3.0f),
                    eidos_u32(0x393939u, 255), 1.0f);
        const char *z_lbls[3] = { "-", "+", "N" };
        const uint32_t z_cols[3] = { 0xD5D5D5u, 0xD5D5D5u, 0x00D5C5u };
        for (int zi = 0; zi < 3; zi++) {
            ImVec2 lsz = dex_calc_text_sz(fsz, z_lbls[zi]);
            dex_draw_text_sz(dl,
                             ImVec2(zp0.x + seg_w * zi + (seg_w - lsz.x) * 0.5f,
                                    zp0.y + (ph - lsz.y) * 0.5f),
                             fsz, z_cols[zi], 0x393939, z_lbls[zi]);
        }

        /* Bottom-Left Layer Preset Pill [ALL / ITEMS / CLEAN] */
        static const char *const k_presets[3] = { "ALL", "ITEMS", "CLEAN" };
        const char *plbl = k_presets[std::clamp(opts.pip_preset, 0, 2)];
        float lbw = std::max(38.0f * ui_mul, dex_calc_text_sz(fsz, plbl).x + 12.0f * ui_mul);
        float lbh = ph * 0.90f;
        ImVec2 lp0(p0.x + 4.0f * ui_mul, p1.y - lbh - 4.0f * ui_mul);
        ImVec2 lp1(lp0.x + lbw, lp0.y + lbh);
        draw_dex_panel_frame(dl, lp0, lp1, 2.0f * ui_mul, 0x0A0E12u, 0x39FFBDu, ui_mul * 0.8f, true);
        ImVec2 lsz = dex_calc_text_sz(fsz, plbl);
        dex_draw_text_sz(dl, ImVec2(lp0.x + (lbw - lsz.x) * 0.5f, lp0.y + (lbh - lsz.y) * 0.5f),
                         fsz, 0x39FFBDu, 0x393939, plbl);

        if (btn_clicked && out_act != nullptr) {
            ImVec2 mp = ImGui::GetMousePos();
            if (mp.x >= zp0.x && mp.x <= zp1.x && mp.y >= zp0.y && mp.y <= zp1.y) {
                consumed_corner_click = true;
                if (mp.x < zp0.x + seg_w) {
                    out_act->pip_zoom_delta = -1;
                } else if (mp.x < zp0.x + seg_w * 2.0f) {
                    out_act->pip_zoom_delta = +1;
                } else {
                    out_act->pip_reset_cam = true;
                }
            } else if (mp.x >= lp0.x && mp.x <= lp1.x && mp.y >= lp0.y && mp.y <= lp1.y) {
                consumed_corner_click = true;
                out_act->pip_cycle_preset = true;
            }
        }
    } else {
        /* Companion Map Top-Right N Compass Badge */
        float fsz = std::clamp(9.8f * ui_mul, 10.5f, 19.0f);
        float cw_c = 19.0f * ui_mul;
        float ch_c = 23.0f * ui_mul;
        ImVec2 cp0(p1.x - cw_c - 6.0f * ui_mul, p0.y + 6.0f * ui_mul);
        ImVec2 cp1(cp0.x + cw_c, cp0.y + ch_c);
        draw_dex_panel_frame(dl, cp0, cp1, 2.2f * ui_mul, 0x0C1014u, 0x780E20u, ui_mul * 0.8f, true);
        ImVec2 nsz = dex_calc_text_sz(fsz, "N");
        dex_draw_text_sz(dl, ImVec2(cp0.x + (cw_c - nsz.x) * 0.5f, cp0.y + 2.0f * ui_mul),
                         fsz, 0xE61E3Cu, 0x393939, "N");
        float ax = (cp0.x + cp1.x) * 0.5f;
        float ay_t = cp0.y + nsz.y + 2.5f * ui_mul;
        dl->AddTriangleFilled(ImVec2(ax, ay_t), ImVec2(ax - 3.0f * ui_mul, cp1.y - 3.0f * ui_mul),
                              ImVec2(ax + 3.0f * ui_mul, cp1.y - 3.0f * ui_mul),
                              IM_COL32(255, 255, 255, 235));

        /* Bottom-Left Touch Micro Hint Pill */
        const char *htxt = "Drag: Pan | Tap: Track";
        float hfsz = std::clamp(8.8f * ui_mul, 9.5f, 16.5f);
        ImVec2 hsz = dex_calc_text_sz(hfsz, htxt);
        float hbw = hsz.x + 12.0f * ui_mul;
        float hbh = hsz.y + 5.0f * ui_mul;
        if (hbw < (p1.x - p0.x) * 0.72f) {
            ImVec2 hp0(p0.x + 6.0f * ui_mul, p1.y - hbh - 5.0f * ui_mul);
            ImVec2 hp1(hp0.x + hbw, hp0.y + hbh);
            draw_dex_panel_frame(dl, hp0, hp1, 2.0f * ui_mul, 0x0A0E12u, 0x393939u, ui_mul * 0.8f, true);
            dex_draw_text_sz(dl, ImVec2(hp0.x + 6.0f * ui_mul, hp0.y + 2.5f * ui_mul),
                             hfsz, 0xD5D5D5u, 0x393939, htxt);
        }
    }

    dl->PopClipRect();
    dl->AddRect(p0, p1, pokedex_mode ? eidos_u32(0x780E20u, 255) : IM_COL32(75, 85, 105, 255),
                2.0f, 0, std::max(1.4f, 1.2f * ui_mul));

    /* 9. Touch Pan & Tap-to-Track Interaction */
    if (opts.allow_pan_tap && out_act != nullptr && !consumed_corner_click) {
        if (btn_active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
            ImVec2 delta = ImGui::GetIO().MouseDelta;
            if ((delta.x != 0.0f || delta.y != 0.0f) && tile_px > 0.5f) {
                out_act->panned = true;
                out_act->pan_dgx = -delta.x / tile_px;
                out_act->pan_dgz = -delta.y / tile_px;
            }
        } else if (btn_hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                   !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
            ImVec2 mp = ImGui::GetMousePos();
            if (mp.x >= p0.x && mp.x <= p1.x && mp.y >= p0.y && mp.y <= p1.y) {
                float best_d2 = std::max(225.0f, (tile_px * 1.4f) * (tile_px * 1.4f));
                int best_kind = MAP_TARGET_NONE;
                int best_idx = -1;

                if (opts.show_items) {
                    for (int i = 0; i < static_cast<int>(amap->item_count); i++) {
                        if (amap->items[i].collected != 0u && !opts.show_collected) continue;
                        ImVec2 ip = g2s(static_cast<float>(amap->items[i].gx) + 0.5f,
                                        static_cast<float>(amap->items[i].gz) + 0.5f);
                        float d2 = (ip.x - mp.x) * (ip.x - mp.x) + (ip.y - mp.y) * (ip.y - mp.y);
                        if (d2 < best_d2) {
                            best_d2 = d2;
                            best_kind = MAP_TARGET_ITEM;
                            best_idx = i;
                        }
                    }
                }
                if (opts.show_exits) {
                    for (int w = 0; w < static_cast<int>(amap->warp_count); w++) {
                        float wx = static_cast<float>(amap->warps[w].gx) +
                                   static_cast<float>(std::max<int>(1, (int)amap->warps[w].size_x)) * 0.5f;
                        float wz = static_cast<float>(amap->warps[w].gz) +
                                   static_cast<float>(std::max<int>(1, (int)amap->warps[w].size_z)) * 0.5f;
                        ImVec2 wp_s = g2s(wx, wz);
                        float d2 = (wp_s.x - mp.x) * (wp_s.x - mp.x) + (wp_s.y - mp.y) * (wp_s.y - mp.y);
                        if (d2 < best_d2) {
                            best_d2 = d2;
                            best_kind = MAP_TARGET_WARP;
                            best_idx = w;
                        }
                    }
                }
                for (int e = 0; e < static_cast<int>(amap->entity_count); e++) {
                    const PokebwMapEntity &ent = amap->entities[e];
                    bool is_tr = (ent.kind <= POKEBW_ENT_TRAINER_DEFEATED);
                    bool is_wl = (ent.kind >= POKEBW_ENT_WILD && ent.kind <= POKEBW_ENT_FOLLOWER);
                    if ((is_tr && !opts.show_trainers) || (is_wl && !opts.show_wilds)) continue;
                    ImVec2 ep = g2s(static_cast<float>(ent.gx) + static_cast<float>(ent.sub_x) / 256.0f,
                                    static_cast<float>(ent.gz) + static_cast<float>(ent.sub_z) / 256.0f);
                    float d2 = (ep.x - mp.x) * (ep.x - mp.x) + (ep.y - mp.y) * (ep.y - mp.y);
                    if (d2 < best_d2) {
                        best_d2 = d2;
                        best_kind = MAP_TARGET_ENT;
                        best_idx = e;
                    }
                }
                if (best_kind != MAP_TARGET_NONE) {
                    out_act->tapped = true;
                    out_act->tap_kind = best_kind;
                    out_act->tap_idx = best_idx;
                }
            }
        }
    }
}

static bool is_wide_companion_layout(void)
{
    float avail = ImGui::GetContentRegionAvail().x;
    if (g_last_ww > 0.0f && g_last_wh > 0.0f) {
        float aspect = g_last_ww / g_last_wh;
        if (aspect >= 0.78f && avail >= 420.0f) {
            return true;
        }
    }
    return avail >= ImGui::GetFontSize() * 24.0f;
}

void draw_companion_hmtm_tab(const PokebwGearSnapshot *gear)
{
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();
    if (pokedex) {
        eidos_section_header("FIELD MOVES", "HM & TM", nullptr, 0x00D5C5u, et);
    } else {
        ImGui::Spacing();
    }
    if (gear->valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to use field moves.");
        return;
    }

    static const char *const k_fm_names[POKEBW_GEAR_FIELD_MOVES] = {
        "Cut", "Fly", "Surf", "Strength", "Waterfall", "Dive", "Flash", "Dig"
    };
    static const uint32_t k_fm_colors[POKEBW_GEAR_FIELD_MOVES] = {
        0xACA494u, 0xA890F0u, 0x6890F0u, 0xACA494u, 0x6890F0u, 0x6890F0u, 0xF8D030u, 0xE0C068u
    };
    int order[POKEBW_GEAR_FIELD_MOVES];
    int count = 0;

    for (int tier = 0; tier < 3; tier++) {
        for (int i = 0; i < POKEBW_GEAR_FIELD_MOVES; i++) {
            const PokebwGearFieldMove &fm = gear->field_moves[i];
            int t = fm.usable ? 0 : (fm.party_slot < 6u ? 1 : 2);
            if (t == tier) {
                order[count++] = i;
            }
        }
    }

    int cols = (ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 42.0f) ? 4 : 2;
    float btn_h = ImGui::GetFrameHeight() * 1.55f;
    if (ImGui::BeginTable("##hm_grid", cols, ImGuiTableFlags_SizingStretchSame)) {
        for (int k = 0; k < count; k++) {
            int idx = order[k];
            const PokebwGearFieldMove &fm = gear->field_moves[idx];
            const char *mname = k_fm_names[idx];

            ImGui::TableNextColumn();
            ImGui::PushID(idx);
            if (fm.usable && fm.party_slot < gear->party_count) {
                char btn[64];
                std::snprintf(btn, sizeof(btn), "%s\n(%s)##fm_btn",
                              mname, gear->party[fm.party_slot].name);
                bool clicked = false;
                if (pokedex) {
                    clicked = eidos_button_ex(btn, ImVec2(-1.0f, btn_h), k_fm_colors[idx],
                                              false, true, false, et);
                } else {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.52f, 0.36f, 0.94f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.64f, 0.44f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.10f, 0.42f, 0.28f, 1.0f));
                    clicked = ImGui::Button(btn, ImVec2(-1.0f, btn_h));
                    ImGui::PopStyleColor(3);
                }
                if (clicked) {
                    host_hm_request_use((int)fm.skill_index,
                                        static_cast<unsigned long long>(SDL_GetTicks()));
                    g_mode = OVERLAY_CLOSED;
                }
            } else {
                const char *reason = "No user";
                if (fm.party_slot < 6u) {
                    switch (fm.skill_index) {
                    case 0:  reason = "Face tree";     break;
                    case 4:  reason = "Outdoors only"; break;
                    case 1:  reason = "Face water";    break;
                    case 3:  reason = "Face boulder";  break;
                    case 2:  reason = "Face falls";    break;
                    case 10: reason = "Deep water";    break;
                    case 5:  reason = "Dark cave";     break;
                    case 7:  reason = "Caves only";    break;
                    default: reason = "Blocked";       break;
                    }
                }
                char btn[64];
                std::snprintf(btn, sizeof(btn), "%s\n%s##fm_dis", mname, reason);
                if (pokedex) {
                    eidos_button_ex(btn, ImVec2(-1.0f, btn_h), 0x393939u,
                                    false, false, false, et);
                } else {
                    ImGui::BeginDisabled();
                    ImGui::Button(btn, ImVec2(-1.0f, btn_h));
                    ImGui::EndDisabled();
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (host_hm_last_status() < 0) {
        ImGui::Spacing();
        ImGui::TextDisabled("Field move unavailable right now (free-roam overworld only).");
    }
}

void draw_party_member_card(const PokebwGearMon &mon)
{
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();
    float ui_mul = std::max(1.0f, g_applied_scale * 0.48f);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 card_p0 = ImGui::GetCursorScreenPos();
    float card_w = std::max(60.0f, ImGui::GetContentRegionAvail().x);

    if (pokedex) {
        ImGui::Indent(6.0f * ui_mul);
        ImGui::Dummy(ImVec2(1.0f, 3.0f * ui_mul));
    }

    ImGui::BeginGroup();
    if (mon.is_egg) {
        ImGui::Text("Egg");
        if (mon.egg_hatch_boost != 0u) {
            ImGui::SameLine();
            if (pokedex) {
                eidos_badge("2x HATCH", 0x3C9E4Au);
            } else {
                ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.48f, 1.0f), "[2x Hatch]");
            }
        }
        if (mon.egg_steps_left == 0u) {
            ImGui::TextColored(ImVec4(0.32f, 0.94f, 0.44f, 1.0f),
                               "Ready to hatch on next step!");
        } else {
            float efrac = (mon.egg_steps_max > 0u)
                              ? std::clamp(1.0f - static_cast<float>(mon.egg_steps_left) /
                                                      static_cast<float>(mon.egg_steps_max),
                                           0.0f, 1.0f)
                              : 0.0f;
            char egg_buf[48];
            std::snprintf(egg_buf, sizeof(egg_buf), "%u steps left (%u cyc)",
                          (unsigned)mon.egg_steps_left, (unsigned)mon.egg_cycles_left);
            if (pokedex) {
                eidos_bar(efrac, -1.0f, 0.0f, 0xFFBD29u, egg_buf);
            } else {
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.72f, 0.24f, 1.0f));
                ImGui::ProgressBar(efrac, ImVec2(-1.0f, 0.0f), egg_buf);
                ImGui::PopStyleColor();
            }
        }
    } else {
        if (std::strcmp(mon.name, mon.species_name) != 0) {
            ImGui::Text("%s (%s)  Lv.%u", mon.name, mon.species_name, (unsigned)mon.level);
        } else {
            ImGui::Text("%s  Lv.%u", mon.name, (unsigned)mon.level);
        }
        const char *st_label = nullptr;
        ImVec4 st_col(1.0f, 1.0f, 1.0f, 1.0f);
        uint32_t st_rgb = 0x961428u;
        if (mon.hp == 0u) {
            st_label = "FNT";
            st_col = ImVec4(0.88f, 0.22f, 0.26f, 1.0f);
            st_rgb = 0x961428u;
        } else {
            format_status_badge(mon.status, &st_label, &st_col);
            if ((mon.status & 0x07u) != 0u) st_rgb = 0x8C8C8Cu;
            else if ((mon.status & 0x88u) != 0u) st_rgb = 0xA040A0u;
            else if ((mon.status & 0x10u) != 0u) st_rgb = 0xE65A28u;
            else if ((mon.status & 0x20u) != 0u) st_rgb = 0x5AC8E6u;
            else if ((mon.status & 0x40u) != 0u) st_rgb = 0xE6BE1Eu;
        }
        if (st_label != nullptr) {
            ImGui::SameLine();
            if (pokedex) {
                eidos_badge(st_label, st_rgb);
            } else {
                ImGui::TextColored(st_col, "[%s]", st_label);
            }
        }
        {
            char fr_buf[24];
            uint32_t fr_rgb = (mon.friendship >= 220u) ? 0x3C9E4Au : 0xD85080u;
            ImVec4 fr_col = (mon.friendship >= 220u)
                                ? ImVec4(0.42f, 0.92f, 0.50f, 1.0f)
                                : ImVec4(0.94f, 0.56f, 0.72f, 1.0f);
            std::snprintf(fr_buf, sizeof(fr_buf), "FRND %u/255", (unsigned)mon.friendship);
            ImGui::SameLine();
            if (pokedex) {
                eidos_badge(fr_buf, fr_rgb);
            } else {
                ImGui::TextColored(fr_col, "Frnd %u/255", (unsigned)mon.friendship);
            }
        }

        float frac = mon.max_hp > 0u
                         ? std::clamp(static_cast<float>(mon.hp) / static_cast<float>(mon.max_hp), 0.0f, 1.0f)
                         : 0.0f;
        char hp_buf[32];
        std::snprintf(hp_buf, sizeof(hp_buf), "HP %u/%u", (unsigned)mon.hp, (unsigned)mon.max_hp);
        if (pokedex) {
            uint32_t hp_rgb = (frac > 0.5f) ? 0x62FF62u : ((frac > 0.2f) ? 0xFFDE31u : 0xFF5231u);
            eidos_bar(frac, -1.0f, 0.0f, hp_rgb, hp_buf);
        } else {
            ImVec4 hp_col = frac > 0.5f
                                ? ImVec4(0.24f, 0.80f, 0.40f, 1.0f)
                                : (frac > 0.2f ? ImVec4(0.92f, 0.78f, 0.22f, 1.0f)
                                               : ImVec4(0.92f, 0.28f, 0.24f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, hp_col);
            ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), hp_buf);
            ImGui::PopStyleColor();
        }

        if (mon.move_count > 0u && ImGui::BeginTable("##moves", 2, ImGuiTableFlags_SizingStretchSame)) {
            static const uint32_t k_mv_type_rgb[18] = {
                0xACA494u, 0xC03028u, 0xA890F0u, 0xA040A0u, 0xE0C068u, 0xB8A038u,
                0xA8B820u, 0x705898u, 0xB8B8D0u, 0xF65231u, 0x6890F0u, 0x78C850u,
                0xF8D030u, 0xF85888u, 0x98D8D8u, 0x7038F8u, 0x705848u, 0x525252u
            };
            for (int m = 0; m < (int)mon.move_count && m < POKEBW_GEAR_MAX_MOVES; m++) {
                const PokebwGearMove &mv = mon.moves[m];
                int ti = mv.type < 18u ? (int)mv.type : 17;
                char mv_buf[48];
                std::snprintf(mv_buf, sizeof(mv_buf), "%s  %u/%u##pmv_%d",
                              mv.name, (unsigned)mv.pp, (unsigned)mv.max_pp, m);

                ImGui::TableNextColumn();
                if (pokedex) {
                    eidos_button_ex(mv_buf, ImVec2(-1.0f, 0.0f), k_mv_type_rgb[ti],
                                    false, true, true, et);
                } else {
                    ImVec4 tc = k_type_colors[ti];
                    ImVec4 fill(tc.x * 0.42f, tc.y * 0.42f, tc.z * 0.42f, 0.95f);
                    ImVec4 border(tc.x * 0.88f, tc.y * 0.88f, tc.z * 0.88f, 1.0f);
                    ImGui::PushStyleColor(ImGuiCol_Button, fill);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, fill);
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, fill);
                    ImGui::PushStyleColor(ImGuiCol_Border, border);
                    ImGui::Button(mv_buf, ImVec2(-1.0f, 0.0f));
                    ImGui::PopStyleColor(4);
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndGroup();

    if (pokedex) {
        ImGui::Dummy(ImVec2(1.0f, 4.0f * ui_mul));
        ImGui::Unindent(6.0f * ui_mul);
        ImVec2 end_pos = ImGui::GetItemRectMax();
        EidosPalette pal = get_eidos_palette(et);
        float bw = std::max(1.2f, 1.4f * ui_mul);
        ImVec2 c1(card_p0.x + card_w, end_pos.y + 2.0f * ui_mul);
        draw_chamfer_poly(dl, card_p0, c1, (et == 2) ? 0.0f : 6.0f * ui_mul,
                          0u, eidos_u32((et == 0) ? 0x084A73u : pal.edge2, 235), bw);
        dl->AddRectFilled(ImVec2(card_p0.x + 2.0f, card_p0.y),
                          ImVec2(card_p0.x + std::min(card_w * 0.28f, 36.0f * ui_mul), card_p0.y + 2.5f * ui_mul),
                          eidos_u32(0x08B4FFu, 255));
        ImGui::Dummy(ImVec2(1.0f, 3.0f * ui_mul));
    }
}

void draw_companion_party_tab(const PokebwGearSnapshot *gear)
{
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();
    if (pokedex) {
        char rbuf[24];
        std::snprintf(rbuf, sizeof(rbuf), "%u/6", (unsigned)gear->party_count);
        eidos_section_header("PARTY", nullptr, gear->valid ? rbuf : nullptr, 0x08B4FFu, et);
    } else {
        ImGui::Spacing();
    }
    if (gear->valid == 0u || gear->party_count == 0u) {
        ImGui::TextDisabled("Enter the overworld to sync party data.");
        return;
    }

    if (is_wide_companion_layout() && gear->party_count > 1u) {
        if (ImGui::BeginTable("##party_cols", 2,
                              ImGuiTableFlags_SizingStretchSame |
                                  ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_BordersInnerH)) {
            for (int p = 0; p < (int)gear->party_count && p < POKEBW_GEAR_MAX_PARTY; p++) {
                ImGui::TableNextColumn();
                ImGui::PushID(p);
                draw_party_member_card(gear->party[p]);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    } else {
        for (int p = 0; p < (int)gear->party_count && p < POKEBW_GEAR_MAX_PARTY; p++) {
            ImGui::PushID(p);
            draw_party_member_card(gear->party[p]);
            if (!pokedex && p + 1 < (int)gear->party_count) {
                ImGui::Separator();
            }
            ImGui::PopID();
        }
    }
}

void draw_daycare_status_block(const PokebwGearSnapshot *gear)
{
    const PokebwGearDaycare &dc = gear->daycare;
    if (gear->valid == 0u || dc.valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to read Route 3 Day Care status.");
        return;
    }

    if (dc.egg_ready != 0u) {
        ImGui::TextColored(ImVec4(0.32f, 0.96f, 0.48f, 1.0f),
                           "EGG READY! Talk to the Day Care Man on Route 3.");
        ImGui::Spacing();
    }

    if (dc.parent_count == 0u) {
        ImGui::TextDisabled("No Pokemon currently deposited in Day Care.");
        return;
    }

    static const char *const k_iv_names[6] = {
        "HP", "Atk", "Def", "SpA", "SpD", "Spe"
    };
    for (int s = 0; s < 2; s++) {
        const PokebwGearDaycareParent &p = dc.parents[s];
        if (!p.present) {
            continue;
        }
        const char *nat = (p.nature < 25u) ? k_nature_names[p.nature] : "Hardy";
        const char *gstr = (p.gender == 0u) ? "M" : (p.gender == 1u ? "F" : "-");
        ImGui::Text("Slot %d: %s [%s] Lv.%u", s + 1, p.name, gstr, (unsigned)p.level);
        if (p.levels_gained > 0u) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.45f, 0.88f, 0.52f, 1.0f), "(+%u)",
                               (unsigned)p.levels_gained);
        }
        ImGui::SameLine();
        ImGui::TextDisabled("| %s | %s", nat, daycare_lang_tag(p.language));
        if (p.held_item != 0u && p.item_name[0] != '\0') {
            ImGui::Text("  Holding: %s", p.item_name);
        }
        char iv_buf[96];
        int off = 0;
        for (int k = 0; k < 6; k++) {
            int n = std::snprintf(iv_buf + off, sizeof(iv_buf) - static_cast<size_t>(off),
                                  "%s%s %u%s", k > 0 ? " | " : "",
                                  k_iv_names[k], (unsigned)p.ivs[k],
                                  (dc.power_stat[s] == k) ? "*" : "");
            if (n > 0) off += n;
        }
        ImGui::TextDisabled("  IVs: %s", iv_buf);
    }

    if (dc.parent_count == 2u) {
        ImGui::Separator();
        if (dc.compat_score == 0u) {
            ImGui::TextColored(ImVec4(0.95f, 0.34f, 0.32f, 1.0f),
                               "Compatibility: Incompatible (0%% - will not produce an Egg)");
        } else {
            ImVec4 ccol = (dc.compat_score >= 70u)
                              ? ImVec4(0.32f, 0.94f, 0.48f, 1.0f)
                              : (dc.compat_score >= 50u ? ImVec4(0.95f, 0.82f, 0.24f, 1.0f)
                                                        : ImVec4(0.96f, 0.56f, 0.22f, 1.0f));
            const char *clabel = (dc.compat_score >= 70u) ? "High (fast)"
                                 : (dc.compat_score >= 50u ? "Medium" : "Low (slow)");
            ImGui::TextColored(ccol, "Compatibility: %s (%u/1600 per 16 steps)",
                               clabel, (unsigned)dc.compat_score);
            if (dc.egg_ready == 0u) {
                ImGui::TextDisabled("Next egg check in %u step%s",
                                    (unsigned)dc.egg_check_steps,
                                    dc.egg_check_steps == 1u ? "" : "s");
            }

            if (dc.egg_species != 0u) {
                unsigned base_steps = static_cast<unsigned>(dc.egg_cycles) * 257u;
                if (dc.egg_alt_flag == 1u) {
                    ImGui::Text("Egg Species: Nidoran F / Nidoran M (50/50) (~%u steps)",
                                base_steps);
                } else if (dc.egg_alt_flag == 2u) {
                    ImGui::Text("Egg Species: Volbeat / Illumise (50/50) (~%u steps)",
                                base_steps);
                } else {
                    ImGui::Text("Egg Species: %s (~%u steps, %u cycles)",
                                dc.egg_species_name, base_steps, (unsigned)dc.egg_cycles);
                }
            }

            if (dc.egg_move_count > 0u) {
                char mv_line[128];
                int off = 0;
                for (int m = 0; m < (int)dc.egg_move_count && m < 4; m++) {
                    int n = std::snprintf(mv_line + off,
                                          sizeof(mv_line) - static_cast<size_t>(off),
                                          "%s%s", m > 0 ? ", " : "", dc.egg_move_names[m]);
                    if (n > 0) off += n;
                }
                ImGui::TextWrapped("Egg Moves: %s", mv_line);
            }

            if (dc.everstone_mask == 3u) {
                const char *n0 = k_nature_names[dc.everstone_nature[0] % 25u];
                const char *n1 = k_nature_names[dc.everstone_nature[1] % 25u];
                ImGui::TextWrapped("Nature: 25%% %s / 25%% %s / 50%% Random (Dual Everstone)", n0, n1);
            } else if (dc.everstone_mask == 1u || dc.everstone_mask == 2u) {
                int es = (dc.everstone_mask == 2u) ? 1 : 0;
                const char *enat = k_nature_names[dc.everstone_nature[es] % 25u];
                ImGui::Text("Nature: 50%% %s (Everstone on Slot %d)", enat, es + 1);
            } else {
                ImGui::TextDisabled("Nature: Random (1/25 each - equip Everstone for 50%%)");
            }

            if (dc.power_stat[0] >= 0 && dc.power_stat[1] >= 0) {
                int s0 = dc.power_stat[0], s1 = dc.power_stat[1];
                ImGui::TextWrapped("IVs: 50%% %s (%u) / 50%% %s (%u) + 2 Random from Parents",
                                   k_iv_names[s0], (unsigned)dc.parents[0].ivs[s0],
                                   k_iv_names[s1], (unsigned)dc.parents[1].ivs[s1]);
            } else if (dc.power_stat[0] >= 0 || dc.power_stat[1] >= 0) {
                int ps = (dc.power_stat[0] >= 0) ? 0 : 1;
                int st = dc.power_stat[ps];
                ImGui::TextWrapped("IVs: Guaranteed %s (%u) from Slot %d + 2 Random from Parents",
                                   k_iv_names[st], (unsigned)dc.parents[ps].ivs[st], ps + 1);
            } else {
                ImGui::TextDisabled("IVs: 3 Random IVs inherited from parents (no Power Item)");
            }

            static const char *const k_mult_odds[5] = {
                "1/8192", "1/1024", "1/256", "1/64", "100%"
            };
            int ms = static_cast<int>(dc.shiny_odds_setting);
            if (ms < 0 || ms > 4) ms = 0;
            if (dc.shiny_odds_setting > 0u) {
                ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.28f, 1.0f),
                                   "Shiny Odds: %s (Shiny Multiplier active%s)",
                                   k_mult_odds[ms],
                                   dc.masuda_active ? " + Masuda" : "");
            } else if (dc.masuda_active) {
                ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.28f, 1.0f),
                                   "Shiny Odds: ~1/1365 (Masuda Method active - 6x rolls)");
            } else {
                ImGui::TextDisabled("Shiny Odds: 1/8192 (Masuda inactive - same language)");
            }
        }
    }
}

void draw_party_eggs_block(const PokebwGearSnapshot *gear)
{
    ImGui::TextColored(ImVec4(0.96f, 0.80f, 0.36f, 1.0f), "Party Eggs Hatch Tracker");
    if (gear->valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to track Egg steps.");
        return;
    }
    int eggs = 0;
    for (int p = 0; p < (int)gear->party_count && p < POKEBW_GEAR_MAX_PARTY; p++) {
        const PokebwGearMon &mon = gear->party[p];
        if (!mon.is_egg) {
            continue;
        }
        eggs++;
        ImGui::PushID(400 + p);
        ImGui::Text("Party Slot %d", p + 1);
        if (mon.egg_hatch_boost != 0u) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.48f, 1.0f), "[2x Boost]");
        }
        if (mon.egg_steps_left == 0u) {
            ImGui::TextColored(ImVec4(0.32f, 0.94f, 0.44f, 1.0f), "Ready to hatch next step!");
        } else {
            float efrac = (mon.egg_steps_max > 0u)
                              ? std::clamp(1.0f - static_cast<float>(mon.egg_steps_left) /
                                                      static_cast<float>(mon.egg_steps_max),
                                           0.0f, 1.0f)
                              : 0.0f;
            char egg_buf[48];
            std::snprintf(egg_buf, sizeof(egg_buf), "%u steps left (%u cycles)",
                          (unsigned)mon.egg_steps_left, (unsigned)mon.egg_cycles_left);
            if (is_pokedex_eidos_mode()) {
                eidos_bar(efrac, -1.0f, 0.0f, 0xFFBD29u, egg_buf);
            } else {
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.72f, 0.24f, 1.0f));
                ImGui::ProgressBar(efrac, ImVec2(-1.0f, 0.0f), egg_buf);
                ImGui::PopStyleColor();
            }
        }
        ImGui::PopID();
    }
    if (eggs == 0) {
        ImGui::TextDisabled("No Eggs in your active party.");
    }
}

void draw_companion_daycare_tab(const PokebwGearSnapshot *gear)
{
    if (is_pokedex_eidos_mode()) {
        eidos_section_header("DAY CARE & EGGS", "Route 3", nullptr, 0xFFBD29u, active_eidos_style());
    } else {
        ImGui::Spacing();
    }
    if (is_wide_companion_layout()) {
        if (ImGui::BeginTable("##daycare_split", 2,
                              ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Day Care", ImGuiTableColumnFlags_WidthStretch, 0.58f);
            ImGui::TableSetupColumn("Party Eggs", ImGuiTableColumnFlags_WidthStretch, 0.42f);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            draw_daycare_status_block(gear);
            ImGui::TableNextColumn();
            draw_party_eggs_block(gear);
            ImGui::EndTable();
        }
    } else {
        draw_daycare_status_block(gear);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        draw_party_eggs_block(gear);
    }
}

bool draw_dex_species_showcase(const PokebwDexDetail *det, const PokebwDexIndex *idx,
                               uint16_t sp, bool show_unova, bool is_entry_mode,
                               bool compact_narrow, float panel_w, float panel_h, float k,
                               uint64_t now_ms, bool s_shiny, uint8_t s_form,
                               int eidos_theme, bool &out_open_entry,
                               const char *bar1_lbl = nullptr, const char *bar1_val = nullptr,
                               const char *bar2_lbl = nullptr, const char *bar2_val = nullptr);
void draw_dex_detail_pane(const PokebwDexDetail *dex_det, const PokebwDexIndex *dex_idx,
                          uint16_t &s_selected_species, uint8_t &s_selected_form,
                          bool &s_dex_shiny, int &s_dex_entry_tab, int &s_dex_move_tab,
                          uint64_t &s_cry_anim_ms, uint8_t cur_season,
                          float panel_w, float panel_h, float k, uint64_t now_ms, int eidos_theme);

struct RadarFlatEntry {
    uint16_t species;
    uint8_t min_lv;
    uint8_t max_lv;
    uint8_t chance_pct;
    uint8_t dex_state;
    int hab_idx;
    char name[24];
};

static void draw_radar_enc_row(int row_idx, const RadarFlatEntry &en, const char *hab_short,
                               bool show_hab_tag, bool selected, float row_w, float row_h,
                               float k, bool &out_clicked)
{
    float w = std::max(120.0f, row_w);
    float font_lg = show_hab_tag ? (11.6f * k) : (12.6f * k);
    float font_sub = 9.0f * k;
    float font_pct = 10.2f * k;
    float font_lv = 9.4f * k;

    char bid[32];
    std::snprintf(bid, sizeof(bid), "##radrow_%d", row_idx);
    bool clicked = ImGui::InvisibleButton(bid, ImVec2(w, row_h));
    bool hovered = ImGui::IsItemHovered();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    uint32_t fill_rgb = selected ? 0x3C0812u : (hovered ? 0x241018u : 0x181818u);
    uint32_t edge_rgb = selected ? 0xE61E3Cu : (hovered ? 0x780E20u : 0x393939u);
    draw_dex_panel_frame(dl, p0, p1, 4.0f * k, fill_rgb, edge_rgb, k, true);

    float pad_x = 7.0f * k;
    float x = p0.x + pad_x;
    float cy = (p0.y + p1.y) * 0.5f;

    /* Caught Poké Ball / Seen hollow ring / blank unseen gutter */
    float mark_r = std::clamp(5.2f * k, 4.5f, row_h * 0.24f);
    draw_dex_caught_mark(dl, ImVec2(x + mark_r, cy), mark_r, en.dex_state);
    x += mark_r * 2.0f + 6.5f * k;

    /* 32x32 ROM sprite icon from atlas */
    float icon_sz = std::clamp(25.0f * k, 18.0f, row_h - 4.0f * k);
    if (g_dex_icon_atlas_tex != 0u && en.species >= 1u && en.species <= POKEBW_DEX_MAX_SPECIES) {
        constexpr float kCols = 26.0f;
        constexpr float kRows = 25.0f;
        float c = static_cast<float>(en.species % 26);
        float r = static_cast<float>(en.species / 26);
        ImVec2 uv0(c / kCols, r / kRows);
        ImVec2 uv1((c + 1.0f) / kCols, (r + 1.0f) / kRows);
        ImVec2 ip0(x, cy - icon_sz * 0.5f - 1.0f * k);
        ImVec2 ip1(ip0.x + icon_sz, ip0.y + icon_sz);
        dl->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(g_dex_icon_atlas_tex)),
                     ip0, ip1, uv0, uv1);
        x += icon_sz + 6.5f * k;
    }

    /* Right column: bright lime encounter % + level range */
    char pct_buf[16];
    char lv_buf[24];
    std::snprintf(pct_buf, sizeof(pct_buf), "%u%%", static_cast<unsigned>(en.chance_pct));
    if (en.min_lv == en.max_lv) {
        std::snprintf(lv_buf, sizeof(lv_buf), "Lv.%u", static_cast<unsigned>(en.min_lv));
    } else {
        std::snprintf(lv_buf, sizeof(lv_buf), "Lv.%u-%u",
                      static_cast<unsigned>(en.min_lv), static_cast<unsigned>(en.max_lv));
    }
    ImVec2 psz = dex_calc_text_sz(font_pct, pct_buf);
    ImVec2 lsz = dex_calc_text_sz(font_lv, lv_buf);
    float right_col_w = std::max(psz.x, lsz.x) + 4.0f * k;
    float right_edge = p1.x - pad_x;
    float right_tot_h = psz.y + lsz.y + 1.0f * k;
    float ry0 = cy - right_tot_h * 0.5f;
    dex_draw_text_sz(dl, ImVec2(right_edge - psz.x, ry0),
                     font_pct, 0x94EE18u, 0x393939, pct_buf);
    dex_draw_text_sz(dl, ImVec2(right_edge - lsz.x, ry0 + psz.y + 1.0f * k),
                     font_lv, 0xD5D5D5u, 0x393939, lv_buf);

    /* Middle: Crisp white species name + optional cyan habitat subtitle */
    float mid_max_x = std::max(x + 24.0f, right_edge - right_col_w - 4.0f * k);
    dl->PushClipRect(ImVec2(x, p0.y), ImVec2(mid_max_x, p1.y), true);
    if (show_hab_tag && hab_short != nullptr && hab_short[0] != '\0') {
        float mid_tot_h = font_lg + font_sub + 1.5f * k;
        float my0 = cy - mid_tot_h * 0.5f;
        dex_draw_text_sz(dl, ImVec2(x, my0), font_lg, 0xFFFFFFu, 0x393939, en.name);
        dex_draw_text_sz(dl, ImVec2(x, my0 + font_lg + 1.5f * k),
                         font_sub, 0x00D5C5u, 0x393939, hab_short);
    } else {
        dex_draw_text_sz(dl, ImVec2(x, cy - font_lg * 0.5f), font_lg, 0xFFFFFFu, 0x393939, en.name);
    }
    dl->PopClipRect();

    out_clicked = clicked;
}

void draw_companion_radar_tab(const PokebwGearSnapshot *gear)
{
    static const char *const k_season_upper[4] = { "SPRING", "SUMMER", "AUTUMN", "WINTER" };
    static const char *const k_hab_short[POKEBW_GEAR_HABITATS] = {
        "GRASS", "DARK GRASS", "PHENOMENA", "SURF", "RIPPLE", "FISHING", "RIPPLE ROD"
    };
    static const char *const k_hab_method[POKEBW_GEAR_HABITATS] = {
        "Tall Grass / Cave", "Dark Grass", "Phenomena",
        "Surfing", "Rippling Water", "Fishing", "Rippling Rod"
    };

    static int s_radar_view_mode = 0;     /* 0 = Route List, 1 = Species Entry */
    static int s_radar_hab_filter = 0;    /* 0 = All, 1..7 = habitat index + 1 */
    static bool s_radar_uncaught_only = false;
    static int s_radar_sel_flat = 0;
    static uint16_t s_radar_selected_sp = 0u;
    static uint8_t s_radar_selected_form = 0u;
    static bool s_radar_shiny = false;
    static int s_radar_entry_tab = 0;
    static int s_radar_move_tab = 0;
    static uint64_t s_radar_cry_anim_ms = 0ull;
    static uint16_t s_radar_last_auto_sp = 0u;
    static uint32_t s_radar_last_zone = 0xFFFFFFFFu;
    static TouchDragScrollState s_radar_list_scroll;

    int et = active_eidos_style();
    bool wide = is_wide_companion_layout();
    uint64_t now_ms = SDL_GetTicks();
    const PokebwDexIndex *dex_idx = host_dex_index_get();

    float outer_w = std::max(160.0f, ImGui::GetContentRegionAvail().x);
    float outer_h = std::max(260.0f, ImGui::GetContentRegionAvail().y - 2.0f);

    /* Exact Kosmos Double-Crimson Modal (#0C0C0E fill, #000 ink + #780E20 outer + #3C0812 inner) */
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    if (ImGui::BeginChild("##radar_kosmos_shell", ImVec2(outer_w, outer_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        float inset_est = std::clamp(ws.x / 548.0f, 0.85f, 4.20f) * 5.0f;
        float k = dex_unit_from_w(std::max(120.0f, ws.x - inset_est * 2.0f), wide);
        float inset = 5.0f * k;
        float inner_w = std::max(120.0f, ws.x - inset * 2.0f);
        float hdr_h = 22.0f * k;
        float footer_h = 18.0f * k;
        float footer_top_rel = ws.y - inset - footer_h;

        draw_dex_panel_frame(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                             9.0f * k, 0x0C0C0Eu, 0x780E20u, k, true);
        draw_chamfer_poly(dl, ImVec2(wp.x + 2.4f * k, wp.y + 2.4f * k),
                          ImVec2(wp.x + ws.x - 2.4f * k, wp.y + ws.y - 2.4f * k),
                          8.0f * k, 0, eidos_u32(0x3C0812u, 255), std::max(1.0f, 0.85f * k));

        /* Full-width Bottom Hint Bar inside modal (#181818 + 1px #780E20 top rule) */
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + ws.y - inset),
                          eidos_u32(0x181818u, 244));
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + footer_top_rel + std::max(1.2f, k)),
                          eidos_u32(0x780E20u, 255));

        if (gear->valid == 0u) {
            s_radar_last_auto_sp = 0u;
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "RADAR", "OFFLINE", nullptr, k);
            ImVec2 msg_p0(wp.x + inset, wp.y + inset + hdr_h + 6.0f * k);
            ImVec2 msg_p1(wp.x + ws.x - inset, wp.y + footer_top_rel - 4.0f * k);
            draw_dex_panel_frame(dl, msg_p0, msg_p1, 6.0f * k, 0x08080Au, 0x780E20u, k, true);
            const char *msg = "Enter the overworld to scan Unova habitats.";
            ImVec2 msz = dex_calc_text_sz(11.4f * k, msg);
            dex_draw_text_sz(dl,
                             ImVec2((msg_p0.x + msg_p1.x - msz.x) * 0.5f,
                                    (msg_p0.y + msg_p1.y - msz.y) * 0.5f),
                             11.4f * k, 0x9C9C9Cu, 0x393939, msg);
        } else {
            if (gear->zone_id != s_radar_last_zone) {
                s_radar_last_zone = gear->zone_id;
                s_radar_view_mode = 0;
                s_radar_sel_flat = 0;
                s_radar_selected_form = 0u;
                s_radar_last_auto_sp = 0u;
                touch_drag_scroll_reset(s_radar_list_scroll);
            }

            PokebwDexDetail dex_det_copy = {};
            bool have_det = false;
            sync_dex_textures(&dex_det_copy, &have_det);

            /* Build active habitat pill list & compute zone OWN X/Y */
            const char *tab_labels[POKEBW_GEAR_HABITATS + 1];
            int hab_map[POKEBW_GEAR_HABITATS + 1];
            int tab_count = 0;
            tab_labels[tab_count] = "ALL";
            hab_map[tab_count] = 0;
            tab_count++;

            uint8_t seen_sp[POKEBW_DEX_MAX_SPECIES + 1] = {};
            int zone_unique = 0;
            int zone_caught = 0;
            for (int h = 0; h < POKEBW_GEAR_HABITATS; h++) {
                const PokebwGearHabitat &hb = gear->habitats[h];
                if (hb.count > 0u) {
                    tab_labels[tab_count] = k_hab_short[h];
                    hab_map[tab_count] = h + 1;
                    tab_count++;
                }
                for (int e = 0; e < static_cast<int>(hb.count) && e < POKEBW_GEAR_MAX_ENC; e++) {
                    uint16_t sp = hb.entries[e].species;
                    if (sp >= 1u && sp <= POKEBW_DEX_MAX_SPECIES && seen_sp[sp] == 0u) {
                        seen_sp[sp] = 1u;
                        zone_unique++;
                        uint8_t ds = hb.entries[e].dex_state;
                        if (dex_idx->valid != 0u && dex_idx->dex_state[sp] > ds) {
                            ds = dex_idx->dex_state[sp];
                        }
                        if (ds >= 2u) {
                            zone_caught++;
                        }
                    }
                }
            }

            int active_tab_idx = 0;
            for (int t = 0; t < tab_count; t++) {
                if (hab_map[t] == s_radar_hab_filter) {
                    active_tab_idx = t;
                    break;
                }
            }
            if (active_tab_idx == 0) {
                s_radar_hab_filter = 0;
            }

            /* Flatten matching entries */
            RadarFlatEntry entries[POKEBW_GEAR_HABITATS * POKEBW_GEAR_MAX_ENC];
            int ecount = 0;
            for (int h = 0; h < POKEBW_GEAR_HABITATS; h++) {
                if (s_radar_hab_filter != 0 && s_radar_hab_filter != h + 1) {
                    continue;
                }
                const PokebwGearHabitat &hb = gear->habitats[h];
                for (int e = 0; e < static_cast<int>(hb.count) && e < POKEBW_GEAR_MAX_ENC; e++) {
                    const PokebwGearEncEntry &src = hb.entries[e];
                    if (src.species == 0u || src.species > POKEBW_DEX_MAX_SPECIES) {
                        continue;
                    }
                    uint8_t ds = src.dex_state;
                    if (dex_idx->valid != 0u && dex_idx->dex_state[src.species] > ds) {
                        ds = dex_idx->dex_state[src.species];
                    }
                    if (s_radar_uncaught_only && ds >= 2u) {
                        continue;
                    }
                    RadarFlatEntry &dst = entries[ecount++];
                    dst.species = src.species;
                    dst.min_lv = src.min_lv;
                    dst.max_lv = src.max_lv;
                    dst.chance_pct = src.chance_pct;
                    dst.dex_state = ds;
                    dst.hab_idx = h;
                    std::snprintf(dst.name, sizeof(dst.name), "%s",
                                  (src.name[0] != '\0')
                                      ? src.name
                                      : (dex_idx->valid ? dex_idx->names[src.species] : "..."));
                }
            }

            if (ecount > 0) {
                int match_i = -1;
                if (s_radar_sel_flat >= 0 && s_radar_sel_flat < ecount &&
                    entries[s_radar_sel_flat].species == s_radar_selected_sp) {
                    match_i = s_radar_sel_flat;
                } else {
                    for (int i = 0; i < ecount; i++) {
                        if (entries[i].species == s_radar_selected_sp) {
                            match_i = i;
                            break;
                        }
                    }
                }
                if (match_i < 0) {
                    match_i = 0;
                }
                s_radar_sel_flat = match_i;
                s_radar_selected_sp = entries[match_i].species;
            } else {
                s_radar_sel_flat = 0;
                if (s_radar_view_mode == 1) {
                    s_radar_view_mode = 0;
                }
            }

            if (s_radar_selected_sp != 0u &&
                (dex_idx->valid == 0u || !have_det || dex_det_copy.species != s_radar_selected_sp) &&
                s_radar_last_auto_sp != s_radar_selected_sp) {
                s_radar_last_auto_sp = s_radar_selected_sp;
                host_dex_request_submit_ex(dex_idx->valid == 0u ? 1 : 0, 0,
                                           s_radar_shiny ? 1 : 0,
                                           s_radar_selected_sp, s_radar_selected_form, now_ms);
            }

            float gap = 6.0f * k;
            if (s_radar_view_mode == 1 && ecount > 0) {
                /* -------------------- SCREEN 1: SPECIES ENTRY -------------------- */
                char right_no[32];
                uint16_t disp_no = (dex_idx->valid != 0u &&
                                    s_radar_selected_sp <= POKEBW_DEX_MAX_SPECIES &&
                                    dex_idx->unova_no[s_radar_selected_sp] != 0xFFFFu)
                                       ? dex_idx->unova_no[s_radar_selected_sp]
                                       : s_radar_selected_sp;
                std::snprintf(right_no, sizeof(right_no), "No. %03u", static_cast<unsigned>(disp_no));
                draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                      "RADAR", "ENTRY", right_no, k);

                ImGui::SetCursorPos(ImVec2(inset, inset + hdr_h + 4.0f * k));
                if (host_dex_status()[0] != '\0') {
                    ImGui::Dummy(ImVec2(inner_w, 12.0f * k));
                    dex_draw_text_sz(dl, ImGui::GetItemRectMin(), 10.2f * k,
                                     0xFFBD29u, 0x393939, host_dex_status());
                    ImGui::SetCursorPosX(inset);
                }

                bool show_unova = (dex_idx->valid != 0u &&
                                   s_radar_selected_sp <= POKEBW_DEX_MAX_SPECIES &&
                                   dex_idx->unova_no[s_radar_selected_sp] != 0xFFFFu);
                float pane_y = ImGui::GetCursorPosY();
                float pane_h = std::max(120.0f, footer_top_rel - pane_y - 4.0f * k);
                bool unused_open = false;

                if (wide) {
                    float left_w = std::floor((inner_w - gap) * 0.40f);
                    float right_w = inner_w - gap - left_w;
                    ImGui::SetCursorPos(ImVec2(inset, pane_y));
                    draw_dex_species_showcase(&dex_det_copy, dex_idx, s_radar_selected_sp,
                                              show_unova, true, false, left_w, pane_h,
                                              k, now_ms, s_radar_shiny, s_radar_selected_form,
                                              et, unused_open);
                    ImGui::SetCursorPos(ImVec2(inset + left_w + gap, pane_y));
                    draw_dex_detail_pane(&dex_det_copy, dex_idx, s_radar_selected_sp,
                                         s_radar_selected_form, s_radar_shiny, s_radar_entry_tab,
                                         s_radar_move_tab, s_radar_cry_anim_ms, gear->season,
                                         right_w, pane_h, k, now_ms, et);
                } else {
                    float show_h = 84.0f * k;
                    ImGui::SetCursorPos(ImVec2(inset, pane_y));
                    draw_dex_species_showcase(&dex_det_copy, dex_idx, s_radar_selected_sp,
                                              show_unova, true, true, inner_w, show_h,
                                              k, now_ms, s_radar_shiny, s_radar_selected_form,
                                              et, unused_open);
                    float ent_y = ImGui::GetCursorPosY() + 3.0f * k;
                    float ent_h = std::max(110.0f, footer_top_rel - ent_y - 4.0f * k);
                    ImGui::SetCursorPos(ImVec2(inset, ent_y));
                    draw_dex_detail_pane(&dex_det_copy, dex_idx, s_radar_selected_sp,
                                         s_radar_selected_form, s_radar_shiny, s_radar_entry_tab,
                                         s_radar_move_tab, s_radar_cry_anim_ms, gear->season,
                                         inner_w, ent_h, k, now_ms, et);
                }

                /* Entry Footer Hint Strip */
                ImGui::SetCursorPos(ImVec2(inset + 5.0f * k,
                                           footer_top_rel + (footer_h - 13.5f * k) * 0.5f));
                if (draw_dex_footer_btn("B", "Radar", false, true, k)) {
                    s_radar_view_mode = 0;
                }
                ImGui::SameLine(0.0f, 7.0f * k);
                if (draw_dex_footer_btn("^", "Previous", false, ecount > 1, k)) {
                    s_radar_sel_flat = (s_radar_sel_flat - 1 + ecount) % ecount;
                    s_radar_selected_sp = entries[s_radar_sel_flat].species;
                    s_radar_selected_form = 0u;
                    s_radar_last_auto_sp = s_radar_selected_sp;
                    host_dex_request_submit_ex(0, 0, s_radar_shiny ? 1 : 0,
                                               s_radar_selected_sp, 0u, now_ms);
                }
                ImGui::SameLine(0.0f, 7.0f * k);
                if (draw_dex_footer_btn("v", "Next", false, ecount > 1, k)) {
                    s_radar_sel_flat = (s_radar_sel_flat + 1) % ecount;
                    s_radar_selected_sp = entries[s_radar_sel_flat].species;
                    s_radar_selected_form = 0u;
                    s_radar_last_auto_sp = s_radar_selected_sp;
                    host_dex_request_submit_ex(0, 0, s_radar_shiny ? 1 : 0,
                                               s_radar_selected_sp, 0u, now_ms);
                }
                ImGui::SameLine(0.0f, 7.0f * k);
                if (draw_dex_footer_btn("<>", "Page", false, true, k)) {
                    s_radar_entry_tab = (s_radar_entry_tab + 1) % 6;
                    if (s_radar_entry_tab == 2) {
                        s_radar_cry_anim_ms = now_ms;
                        host_dex_request_submit_ex(0, 1, s_radar_shiny ? 1 : 0,
                                                   s_radar_selected_sp, s_radar_selected_form, now_ms);
                    }
                }
            } else {
                /* -------------------- SCREEN 0: ROUTE RADAR LIST -------------------- */
                char right_hdr[48];
                std::snprintf(right_hdr, sizeof(right_hdr), "%s  OWN %d/%d",
                              k_season_upper[gear->season & 3u], zone_caught, zone_unique);
                draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                      "RADAR", gear->zone_name, right_hdr, k);

                ImGui::SetCursorPos(ImVec2(inset, inset + hdr_h + 4.0f * k));
                if (gear->has_encounters == 0u) {
                    float box_y = ImGui::GetCursorPosY();
                    ImVec2 msg_p0(wp.x + inset, wp.y + box_y);
                    ImVec2 msg_p1(wp.x + ws.x - inset, wp.y + footer_top_rel - 4.0f * k);
                    draw_dex_panel_frame(dl, msg_p0, msg_p1, 6.0f * k, 0x08080Au, 0x780E20u, k, true);
                    const char *msg = "No wild encounters in this area.";
                    ImVec2 msz = dex_calc_text_sz(11.4f * k, msg);
                    dex_draw_text_sz(dl,
                                     ImVec2((msg_p0.x + msg_p1.x - msz.x) * 0.5f,
                                            (msg_p0.y + msg_p1.y - msz.y) * 0.5f),
                                     11.4f * k, 0x9C9C9Cu, 0x393939, msg);
                } else {
                    float font_badge = 9.0f * k;
                    float badge_w = 0.0f;
                    const char *badge_lbl = "CATCH 'EM ALL";
                    if (gear->catch_em_all_active != 0u) {
                        badge_w = dex_calc_text_sz(font_badge, badge_lbl).x + 12.0f * k;
                    }
                    ImVec2 tabs_origin = ImGui::GetCursorScreenPos();
                    float tabs_max_w = (badge_w > 0.0f) ? std::max(80.0f, inner_w - badge_w - 5.0f * k) : inner_w;
                    if (draw_dex_tab_bar("##radar_habs", tab_labels, tab_count, active_tab_idx,
                                         k, 0x780E20u, 0xE61E3Cu, tabs_max_w, true)) {
                        s_radar_hab_filter = hab_map[active_tab_idx];
                        touch_drag_scroll_reset(s_radar_list_scroll);
                    }
                    if (badge_w > 0.0f) {
                        float tab_h = 14.5f * k;
                        ImVec2 bp0(tabs_origin.x + inner_w - badge_w, tabs_origin.y);
                        ImVec2 bp1(bp0.x + badge_w, bp0.y + tab_h);
                        draw_dex_panel_frame(dl, bp0, bp1, 3.5f * k, 0x14381Au, 0x4CD654u, k, true);
                        ImVec2 bsz = dex_calc_text_sz(font_badge, badge_lbl);
                        dex_draw_text_sz(dl,
                                         ImVec2(bp0.x + (badge_w - bsz.x) * 0.5f,
                                                bp0.y + (tab_h - bsz.y) * 0.5f),
                                         font_badge, 0x94EE18u, 0x102814, badge_lbl);
                    }

                    if (host_dex_status()[0] != '\0') {
                        ImGui::SetCursorPosX(inset);
                        ImGui::Dummy(ImVec2(inner_w, 12.0f * k));
                        dex_draw_text_sz(dl, ImGui::GetItemRectMin(), 10.2f * k,
                                         0xFFBD29u, 0x393939, host_dex_status());
                    }

                    float pane_y = ImGui::GetCursorPosY() + 1.0f * k;
                    float pane_h = std::max(100.0f, footer_top_rel - pane_y - 4.0f * k);
                    float list_w = wide ? std::floor((inner_w - gap) * 0.55f) : inner_w;
                    float right_w = wide ? (inner_w - gap - list_w) : inner_w;

                    char method_buf[48] = "--";
                    char encount_buf[48] = "--";
                    if (ecount > 0) {
                        const RadarFlatEntry &cur = entries[s_radar_sel_flat];
                        std::snprintf(method_buf, sizeof(method_buf), "%s", k_hab_method[cur.hab_idx]);
                        if (cur.min_lv == cur.max_lv) {
                            std::snprintf(encount_buf, sizeof(encount_buf), "%u%%  Lv.%u",
                                          static_cast<unsigned>(cur.chance_pct),
                                          static_cast<unsigned>(cur.min_lv));
                        } else {
                            std::snprintf(encount_buf, sizeof(encount_buf), "%u%%  Lv.%u-%u",
                                          static_cast<unsigned>(cur.chance_pct),
                                          static_cast<unsigned>(cur.min_lv),
                                          static_cast<unsigned>(cur.max_lv));
                        }
                    }

                    float list_y = pane_y;
                    float list_h = pane_h;
                    if (!wide && ecount > 0) {
                        float show_h = 84.0f * k;
                        bool open_entry = false;
                        bool show_unova = (dex_idx->valid != 0u &&
                                           s_radar_selected_sp <= POKEBW_DEX_MAX_SPECIES &&
                                           dex_idx->unova_no[s_radar_selected_sp] != 0xFFFFu);
                        ImGui::SetCursorPos(ImVec2(inset, pane_y));
                        draw_dex_species_showcase(&dex_det_copy, dex_idx, s_radar_selected_sp,
                                                  show_unova, false, true, inner_w, show_h,
                                                  k, now_ms, s_radar_shiny, s_radar_selected_form,
                                                  et, open_entry,
                                                  "METHOD", method_buf, "ENCOUNT", encount_buf);
                        if (open_entry) {
                            s_radar_view_mode = 1;
                            host_dex_request_submit_ex(0, 1, s_radar_shiny ? 1 : 0,
                                                       s_radar_selected_sp, s_radar_selected_form, now_ms);
                        }
                        list_y = ImGui::GetCursorPosY() + 3.0f * k;
                        list_h = std::max(72.0f, footer_top_rel - list_y - 4.0f * k);
                    }

                    /* Left (or bottom in narrow): scrollable encounter rows */
                    ImGui::SetCursorPos(ImVec2(inset, list_y));
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 3.0f * k));
                    if (ImGui::BeginChild("##radar_list", ImVec2(list_w, list_h),
                                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
                        touch_drag_scroll_begin(s_radar_list_scroll, k);
                        if (ecount == 0) {
                            const char *empty_msg = s_radar_uncaught_only
                                                        ? "All species here are already caught!"
                                                        : "No encounters in selected habitat.";
                            dex_draw_text_sz(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(),
                                             11.2f * k, 0x9C9C9Cu, 0x393939, empty_msg);
                        } else {
                            float row_w = std::max(120.0f, ImGui::GetContentRegionAvail().x);
                            float row_h = 33.0f * k;
                            bool show_hab_tag = (s_radar_hab_filter == 0);
                            for (int i = 0; i < ecount; i++) {
                                bool row_click = false;
                                draw_radar_enc_row(i, entries[i], k_hab_short[entries[i].hab_idx],
                                                   show_hab_tag, i == s_radar_sel_flat,
                                                   row_w, row_h, k, row_click);
                                if (row_click && !s_radar_list_scroll.suppress_click) {
                                    if (s_radar_sel_flat == i) {
                                        s_radar_view_mode = 1;
                                        host_dex_request_submit_ex(0, 1, s_radar_shiny ? 1 : 0,
                                                                   entries[i].species, 0u, now_ms);
                                    } else {
                                        s_radar_sel_flat = i;
                                        s_radar_selected_sp = entries[i].species;
                                        s_radar_selected_form = 0u;
                                        s_radar_last_auto_sp = entries[i].species;
                                        host_dex_request_submit_ex(0, 0, s_radar_shiny ? 1 : 0,
                                                                   entries[i].species, 0u, now_ms);
                                    }
                                }
                            }
                        }
                        touch_drag_scroll_end(s_radar_list_scroll, k);
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleVar(2);

                    if (wide) {
                        ImGui::SetCursorPos(ImVec2(inset + list_w + gap, pane_y));
                        if (ecount > 0) {
                            bool open_entry = false;
                            bool show_unova = (dex_idx->valid != 0u &&
                                               s_radar_selected_sp <= POKEBW_DEX_MAX_SPECIES &&
                                               dex_idx->unova_no[s_radar_selected_sp] != 0xFFFFu);
                            draw_dex_species_showcase(&dex_det_copy, dex_idx, s_radar_selected_sp,
                                                      show_unova, false, false, right_w, pane_h,
                                                      k, now_ms, s_radar_shiny, s_radar_selected_form,
                                                      et, open_entry,
                                                      "METHOD", method_buf, "ENCOUNT", encount_buf);
                            if (open_entry) {
                                s_radar_view_mode = 1;
                                host_dex_request_submit_ex(0, 1, s_radar_shiny ? 1 : 0,
                                                           s_radar_selected_sp, s_radar_selected_form, now_ms);
                            }
                        } else {
                            ImVec2 ep0(wp.x + inset + list_w + gap, wp.y + pane_y);
                            ImVec2 ep1(ep0.x + right_w, ep0.y + pane_h);
                            draw_dex_panel_frame(dl, ep0, ep1, 5.5f * k, 0x08080Au, 0x780E20u, k, true);
                        }
                    }
                }

                /* List Footer Hint Strip */
                ImGui::SetCursorPos(ImVec2(inset + 5.0f * k,
                                           footer_top_rel + (footer_h - 13.5f * k) * 0.5f));
                if (draw_dex_footer_btn("A", "Entry", false, ecount > 0, k)) {
                    s_radar_view_mode = 1;
                    host_dex_request_submit_ex(0, 1, s_radar_shiny ? 1 : 0,
                                               s_radar_selected_sp, s_radar_selected_form, now_ms);
                }
                ImGui::SameLine(0.0f, 7.0f * k);
                if (draw_dex_footer_btn("X", "Uncaught", s_radar_uncaught_only, true, k)) {
                    s_radar_uncaught_only = !s_radar_uncaught_only;
                    touch_drag_scroll_reset(s_radar_list_scroll);
                }
                ImGui::SameLine(0.0f, 7.0f * k);
                if (draw_dex_footer_btn("Y", "Habitat", tab_count > 1 && s_radar_hab_filter != 0,
                                        tab_count > 1, k)) {
                    int next_t = (active_tab_idx + 1) % tab_count;
                    s_radar_hab_filter = hab_map[next_t];
                    touch_drag_scroll_reset(s_radar_list_scroll);
                }
                ImGui::SameLine(0.0f, 7.0f * k);
                if (draw_dex_footer_btn("L", "Sync", false, true, k)) {
                    uint16_t sp_sync = s_radar_selected_sp ? s_radar_selected_sp : 495u;
                    s_radar_last_auto_sp = sp_sync;
                    host_dex_request_submit_ex(1, 0, s_radar_shiny ? 1 : 0,
                                               sp_sync, s_radar_selected_form, now_ms);
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}

static bool draw_map_chip_toggle(const char *id, const char *label, uint32_t accent,
                                 bool active, float k, float max_h = 0.0f)
{
    float font_sm = 9.4f * k;
    ImVec2 tsz = dex_calc_text_sz(font_sm, label);
    float pad_x = 6.0f * k;
    float w = tsz.x + pad_x * 2.0f;
    float h = (max_h > 0.0f) ? max_h : (14.5f * k);

    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    uint32_t fill = active ? eidos_mix(0x181818u, accent, 0.34f)
                           : (hovered ? 0x22242Au : 0x121216u);
    uint32_t edge = active ? accent : (hovered ? 0x6C727Eu : 0x393939u);
    draw_dex_panel_frame(dl, p0, p1, 2.5f * k, fill, edge, k * 0.85f, true);
    dex_draw_text_sz(dl, ImVec2(p0.x + pad_x, p0.y + (h - tsz.y) * 0.5f),
                     font_sm, active ? 0xFFFFFFu : 0x8A909Cu, 0x393939, label);
    return clicked;
}

static void draw_map_waypoint_panel(const PokebwMapSnapshot *amap, bool show_collected,
                                    int &wp_tab, float k, float list_w, float total_h)
{
    static TouchDragScrollState s_map_wp_scroll;
    float gap = 4.0f * k;
    float tab_h = 15.0f * k;
    float detail_h = 34.0f * k;
    float body_h = std::max(60.0f, total_h - tab_h - gap - detail_h - gap);

    char t_items[24], t_exits[24], t_nearby[24];
    int rem_items = static_cast<int>(amap->uncollected_balls) + static_cast<int>(amap->uncollected_hidden);
    std::snprintf(t_items, sizeof(t_items), "ITEMS (%d)", show_collected ? (int)amap->item_count : rem_items);
    std::snprintf(t_exits, sizeof(t_exits), "EXITS (%u)", (unsigned)amap->warp_count);
    std::snprintf(t_nearby, sizeof(t_nearby), "NEARBY (%u)", (unsigned)amap->entity_count);
    const char *tab_lbls[3] = { t_items, t_exits, t_nearby };
    const uint32_t tab_cols[3] = { 0x39FFBDu, 0x31B4FFu, 0xEE527Bu };
    if (draw_dex_tab_bar("##map_wp_tabs", tab_lbls, 3, wp_tab, k,
                         eidos_mix(0x181818u, tab_cols[wp_tab], 0.35f),
                         tab_cols[wp_tab], list_w, false)) {
        touch_drag_scroll_reset(s_map_wp_scroll);
    }

    ImGui::Dummy(ImVec2(1.0f, 1.5f * k));
    if (ImGui::BeginChild("##map_wp_scroll", ImVec2(list_w, body_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        touch_drag_scroll_begin(s_map_wp_scroll, k);
        ImDrawList *dl = ImGui::GetWindowDrawList();
        float cw = std::max(80.0f, ImGui::GetContentRegionAvail().x);
        float row_h = 26.0f * k;
        float font_md = 10.6f * k;
        float font_sm = 8.8f * k;
        char off_buf[24];

        if (wp_tab == 0) {
            int order[POKEBW_MAP_MAX_ITEMS];
            int ord_n = 0;
            for (int i = 0; i < static_cast<int>(amap->item_count) && i < POKEBW_MAP_MAX_ITEMS; i++) {
                if (amap->items[i].collected != 0u && !show_collected) continue;
                order[ord_n++] = i;
            }
            std::sort(order, order + ord_n, [amap](int a, int b) {
                const PokebwMapItem &ia = amap->items[a];
                const PokebwMapItem &ib = amap->items[b];
                if (ia.collected != ib.collected) return ia.collected < ib.collected;
                int dax = (int)ia.gx - (int)amap->player_gx;
                int daz = (int)ia.gz - (int)amap->player_gz;
                int dbx = (int)ib.gx - (int)amap->player_gx;
                int dbz = (int)ib.gz - (int)amap->player_gz;
                int da = dax * dax + daz * daz;
                int db = dbx * dbx + dbz * dbz;
                return da != db ? (da < db) : (a < b);
            });
            if (ord_n == 0) {
                ImGui::Dummy(ImVec2(cw, 24.0f * k));
                dex_draw_text_sz(dl, ImGui::GetItemRectMin(), font_md, 0x9C9C9Cu, -1,
                                 amap->item_count == 0u ? "No items in this area." : "All items collected! Toggle GOT.");
            }
            for (int r = 0; r < ord_n; r++) {
                int idx = order[r];
                const PokebwMapItem &it = amap->items[idx];
                bool sel = (g_map_track.kind == MAP_TARGET_ITEM && g_map_track.idx == idx);
                char bid[32];
                std::snprintf(bid, sizeof(bid), "##mwi_%d", idx);
                if (ImGui::InvisibleButton(bid, ImVec2(cw, row_h)) && !s_map_wp_scroll.suppress_click) {
                    g_map_track.zone_id = amap->zone_id;
                    if (sel) {
                        g_map_track.kind = MAP_TARGET_NONE;
                        g_map_track.idx = -1;
                    } else {
                        g_map_track.kind = MAP_TARGET_ITEM;
                        g_map_track.idx = idx;
                    }
                }
                ImVec2 rp0 = ImGui::GetItemRectMin();
                ImVec2 rp1 = ImGui::GetItemRectMax();
                draw_dex_panel_frame(dl, rp0, rp1, 3.5f * k,
                                     sel ? 0x3C0812u : 0x181818u,
                                     sel ? 0xE61E3Cu : 0x393939u, k * 0.9f, true);
                ImVec2 ic(rp0.x + 11.0f * k, (rp0.y + rp1.y) * 0.5f);
                if (it.collected != 0u) {
                    dl->AddCircleFilled(ic, 4.0f * k, IM_COL32(130, 136, 148, 180), 12);
                } else if (it.kind == POKEBW_ITEM_BALL) {
                    draw_map_pokeball_icon(dl, ic, 4.4f * k, false);
                } else {
                    draw_map_diamond_icon(dl, ic, 4.5f * k, IM_COL32(255, 212, 48, 255),
                                          IM_COL32(34, 24, 8, 255),
                                          it.kind == POKEBW_ITEM_HIDDEN_DAILY ? IM_COL32(206, 120, 255, 220) : 0);
                }

                format_grid_offset((int)it.gx - (int)amap->player_gx,
                                   (int)it.gz - (int)amap->player_gz, off_buf, sizeof(off_buf));
                const char *st_txt = sel ? "TRACK" : (it.collected != 0u ? "GOT" : "LEFT");
                uint32_t st_col = sel ? 0x39FFBDu : (it.collected != 0u ? 0x9C9C9Cu : 0x62FF62u);
                float ow = dex_calc_text_sz(font_md, off_buf).x;
                float sw_t = dex_calc_text_sz(font_sm, st_txt).x;
                float rcol_w = std::max(ow, sw_t) + 10.0f * k;
                dex_draw_text_sz(dl, ImVec2(rp1.x - ow - 7.0f * k, rp0.y + 3.5f * k),
                                 font_md, sel ? 0x94EE18u : 0xD5D5D5u, 0x393939, off_buf);
                dex_draw_text_sz(dl, ImVec2(rp1.x - sw_t - 7.0f * k, rp0.y + 14.5f * k),
                                 font_sm, st_col, 0x393939, st_txt);

                char name_buf[40];
                if (it.qty > 1u) {
                    std::snprintf(name_buf, sizeof(name_buf), "%s x%u", it.name, (unsigned)it.qty);
                } else {
                    std::snprintf(name_buf, sizeof(name_buf), "%s", it.name);
                }
                const char *kind_s = (it.kind == POKEBW_ITEM_BALL)
                                         ? "Item Ball"
                                         : (it.kind == POKEBW_ITEM_HIDDEN_DAILY ? "Daily Hidden" : "Hidden Dowsing");
                dl->PushClipRect(ImVec2(rp0.x + 20.0f * k, rp0.y),
                                 ImVec2(rp1.x - rcol_w, rp1.y), true);
                dex_draw_text_sz(dl, ImVec2(rp0.x + 21.0f * k, rp0.y + 3.5f * k),
                                 font_md, 0xFFFFFFu, 0x393939, name_buf);
                dex_draw_text_sz(dl, ImVec2(rp0.x + 21.0f * k, rp0.y + 14.5f * k),
                                 font_sm, sel ? 0x00D5C5u : 0x9C9C9Cu, 0x393939, kind_s);
                dl->PopClipRect();
                ImGui::Dummy(ImVec2(1.0f, 1.5f * k));
            }
        } else if (wp_tab == 1) {
            if (amap->warp_count == 0u) {
                ImGui::Dummy(ImVec2(cw, 24.0f * k));
                dex_draw_text_sz(dl, ImGui::GetItemRectMin(), font_md, 0x9C9C9Cu, -1,
                                 "No zone connections detected.");
            }
            for (int w = 0; w < static_cast<int>(amap->warp_count) && w < POKEBW_MAP_MAX_WARPS; w++) {
                const PokebwMapWarp &wp = amap->warps[w];
                bool sel = (g_map_track.kind == MAP_TARGET_WARP && g_map_track.idx == w);
                char bid[32];
                std::snprintf(bid, sizeof(bid), "##mww_%d", w);
                if (ImGui::InvisibleButton(bid, ImVec2(cw, row_h)) && !s_map_wp_scroll.suppress_click) {
                    g_map_track.zone_id = amap->zone_id;
                    if (sel) {
                        g_map_track.kind = MAP_TARGET_NONE;
                        g_map_track.idx = -1;
                    } else {
                        g_map_track.kind = MAP_TARGET_WARP;
                        g_map_track.idx = w;
                    }
                }
                ImVec2 rp0 = ImGui::GetItemRectMin();
                ImVec2 rp1 = ImGui::GetItemRectMax();
                uint32_t wcol = map_warp_rgb(wp.kind);
                draw_dex_panel_frame(dl, rp0, rp1, 3.5f * k,
                                     sel ? 0x3C0812u : 0x181818u,
                                     sel ? wcol : 0x393939u, k * 0.9f, true);
                dl->AddRectFilled(ImVec2(rp0.x + 7.0f * k, rp0.y + 7.0f * k),
                                  ImVec2(rp0.x + 15.0f * k, rp1.y - 7.0f * k),
                                  eidos_u32(wcol, 240), 1.5f);
                format_grid_offset((int)wp.gx - (int)amap->player_gx,
                                   (int)wp.gz - (int)amap->player_gz, off_buf, sizeof(off_buf));
                float ow = dex_calc_text_sz(font_md, off_buf).x;
                dex_draw_text_sz(dl, ImVec2(rp1.x - ow - 7.0f * k, rp0.y + 3.5f * k),
                                 font_md, sel ? 0x94EE18u : 0xD5D5D5u, 0x393939, off_buf);
                const char *ktag = (wp.kind == POKEBW_WARP_CENTER) ? "Center"
                                 : (wp.kind == POKEBW_WARP_CAVE ? "Cave/Dungeon"
                                 : (wp.kind == POKEBW_WARP_DOOR ? "Doorway" : "Route/Exit"));
                dl->PushClipRect(ImVec2(rp0.x + 19.0f * k, rp0.y),
                                 ImVec2(rp1.x - ow - 12.0f * k, rp1.y), true);
                dex_draw_text_sz(dl, ImVec2(rp0.x + 20.0f * k, rp0.y + 3.5f * k),
                                 font_md, 0xFFFFFFu, 0x393939,
                                 wp.dest_name[0] ? wp.dest_name : "Exit");
                dex_draw_text_sz(dl, ImVec2(rp0.x + 20.0f * k, rp0.y + 14.5f * k),
                                 font_sm, wcol, 0x393939, ktag);
                dl->PopClipRect();
                ImGui::Dummy(ImVec2(1.0f, 1.5f * k));
            }
        } else {
            if (amap->entity_count == 0u) {
                ImGui::Dummy(ImVec2(cw, 24.0f * k));
                dex_draw_text_sz(dl, ImGui::GetItemRectMin(), font_md, 0x9C9C9Cu, -1,
                                 "No nearby trainers, wilds, or NPCs.");
            }
            for (int e = 0; e < static_cast<int>(amap->entity_count) && e < POKEBW_MAP_MAX_ENTITIES; e++) {
                const PokebwMapEntity &ent = amap->entities[e];
                bool sel = (g_map_track.kind == MAP_TARGET_ENT && g_map_track.idx == e);
                char bid[32];
                std::snprintf(bid, sizeof(bid), "##mwe_%d", e);
                if (ImGui::InvisibleButton(bid, ImVec2(cw, row_h)) && !s_map_wp_scroll.suppress_click) {
                    g_map_track.zone_id = amap->zone_id;
                    if (sel) {
                        g_map_track.kind = MAP_TARGET_NONE;
                        g_map_track.idx = -1;
                    } else {
                        g_map_track.kind = MAP_TARGET_ENT;
                        g_map_track.idx = e;
                    }
                }
                ImVec2 rp0 = ImGui::GetItemRectMin();
                ImVec2 rp1 = ImGui::GetItemRectMax();
                uint32_t ecol = (ent.kind == POKEBW_ENT_TRAINER_ACTIVE) ? 0xDE184Au
                              : (ent.kind == POKEBW_ENT_WILD_SHINY ? 0xFFD938u
                              : (ent.kind == POKEBW_ENT_WILD ? 0x5EEB82u
                              : (ent.kind == POKEBW_ENT_FOLLOWER ? 0x39FFBDu
                              : (ent.kind == POKEBW_ENT_CUT_TREE ? 0x64E85Au
                              : (ent.kind == POKEBW_ENT_BOULDER ? 0xD8A868u
                              : (ent.kind == POKEBW_ENT_NPC ? 0x00D5C5u : 0x8C929Eu))))));
                draw_dex_panel_frame(dl, rp0, rp1, 3.5f * k,
                                     sel ? 0x3C0812u : 0x181818u,
                                     sel ? ecol : 0x393939u, k * 0.9f, true);
                ImVec2 ic(rp0.x + 11.0f * k, (rp0.y + rp1.y) * 0.5f);
                if (ent.kind == POKEBW_ENT_WILD_SHINY) {
                    draw_map_star4(dl, ic, 4.8f * k, IM_COL32(255, 218, 56, 255), IM_COL32(255, 165, 24, 90));
                } else if (ent.kind == POKEBW_ENT_CUT_TREE) {
                    dl->AddCircleFilled(ic, 4.4f * k, IM_COL32(72, 212, 74, 255), 10);
                    dl->AddLine(ImVec2(ic.x - 2.6f * k, ic.y + 2.6f * k),
                                ImVec2(ic.x + 2.6f * k, ic.y - 2.6f * k),
                                IM_COL32(255, 255, 255, 245), std::max(1.2f, 1.3f * k));
                } else {
                    dl->AddCircleFilled(ic, 4.0f * k, eidos_u32(ecol, 255), 12);
                }
                format_grid_offset((int)ent.gx - (int)amap->player_gx,
                                   (int)ent.gz - (int)amap->player_gz, off_buf, sizeof(off_buf));
                float ow = dex_calc_text_sz(font_md, off_buf).x;
                dex_draw_text_sz(dl, ImVec2(rp1.x - ow - 7.0f * k, rp0.y + 3.5f * k),
                                 font_md, sel ? 0x94EE18u : 0xD5D5D5u, 0x393939, off_buf);
                const char *sub_s = (ent.kind == POKEBW_ENT_TRAINER_ACTIVE) ? "Active Trainer"
                                  : (ent.kind == POKEBW_ENT_TRAINER_DEFEATED ? "Defeated Trainer"
                                  : (ent.kind == POKEBW_ENT_WILD_SHINY ? "SHINY Wild Pokemon"
                                  : (ent.kind == POKEBW_ENT_WILD ? "Overworld Wild"
                                  : (ent.kind == POKEBW_ENT_FOLLOWER ? "Following Partner"
                                  : (ent.kind == POKEBW_ENT_CUT_TREE ? "HM01 Cut Tree"
                                  : (ent.kind == POKEBW_ENT_BOULDER ? "HM04 Strength Boulder" : "Overworld NPC"))))));
                dl->PushClipRect(ImVec2(rp0.x + 20.0f * k, rp0.y),
                                 ImVec2(rp1.x - ow - 12.0f * k, rp1.y), true);
                dex_draw_text_sz(dl, ImVec2(rp0.x + 21.0f * k, rp0.y + 3.5f * k),
                                 font_md, 0xFFFFFFu, 0x393939, ent.label);
                dex_draw_text_sz(dl, ImVec2(rp0.x + 21.0f * k, rp0.y + 14.5f * k),
                                 font_sm, ecol, 0x393939, sub_s);
                dl->PopClipRect();
                ImGui::Dummy(ImVec2(1.0f, 1.5f * k));
            }
        }
        touch_drag_scroll_end(s_map_wp_scroll, k, tab_cols[wp_tab]);
    }
    ImGui::EndChild();

    /* Bottom Tracking Detail Strip */
    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
    ImGui::Dummy(ImVec2(list_w, detail_h));
    ImVec2 dp0 = ImGui::GetItemRectMin();
    ImVec2 dp1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool has_track = (g_map_track.kind != MAP_TARGET_NONE && g_map_track.idx >= 0);
    draw_dex_panel_frame(dl, dp0, dp1, 4.5f * k, 0x08080Au,
                         has_track ? 0x39FFBDu : 0x393939u, k, true);
    float fmd = 10.0f * k;
    float fsm = 8.8f * k;
    char trk_l1[64] = "No Waypoint Selected";
    char trk_l2[64] = "Tap any pin on map or row above to track";
    if (g_map_track.kind == MAP_TARGET_ITEM && g_map_track.idx < static_cast<int>(amap->item_count)) {
        const PokebwMapItem &it = amap->items[g_map_track.idx];
        char ob[24];
        format_grid_offset((int)it.gx - (int)amap->player_gx,
                           (int)it.gz - (int)amap->player_gz, ob, sizeof(ob));
        std::snprintf(trk_l1, sizeof(trk_l1), "TRACKING: %s", it.name);
        std::snprintf(trk_l2, sizeof(trk_l2), "(%d, %d)  |  %s  |  %s",
                      (int)it.gx, (int)it.gz, ob, it.collected ? "Collected" : "Remaining");
    } else if (g_map_track.kind == MAP_TARGET_WARP && g_map_track.idx < static_cast<int>(amap->warp_count)) {
        const PokebwMapWarp &wp = amap->warps[g_map_track.idx];
        char ob[24];
        format_grid_offset((int)wp.gx - (int)amap->player_gx,
                           (int)wp.gz - (int)amap->player_gz, ob, sizeof(ob));
        std::snprintf(trk_l1, sizeof(trk_l1), "EXIT: %s", wp.dest_name);
        std::snprintf(trk_l2, sizeof(trk_l2), "Grid (%d, %d)  |  Offset %s",
                      (int)wp.gx, (int)wp.gz, ob);
    } else if (g_map_track.kind == MAP_TARGET_ENT && g_map_track.idx < static_cast<int>(amap->entity_count)) {
        const PokebwMapEntity &ent = amap->entities[g_map_track.idx];
        char ob[24];
        format_grid_offset((int)ent.gx - (int)amap->player_gx,
                           (int)ent.gz - (int)amap->player_gz, ob, sizeof(ob));
        std::snprintf(trk_l1, sizeof(trk_l1), "TRACKING: %s", ent.label);
        std::snprintf(trk_l2, sizeof(trk_l2), "Grid (%d, %d)  |  Offset %s",
                      (int)ent.gx, (int)ent.gz, ob);
    }
    dl->PushClipRect(ImVec2(dp0.x + 6.0f * k, dp0.y), ImVec2(dp1.x - 6.0f * k, dp1.y), true);
    dex_draw_text_sz(dl, ImVec2(dp0.x + 8.0f * k, dp0.y + 4.5f * k),
                     fmd, has_track ? 0x39FFBDu : 0xD5D5D5u, 0x393939, trk_l1);
    dex_draw_text_sz(dl, ImVec2(dp0.x + 8.0f * k, dp0.y + 17.0f * k),
                     fsm, 0x9C9C9Cu, 0x393939, trk_l2);
    dl->PopClipRect();
}

void draw_companion_map_tab(const PokebwGearSnapshot *gear)
{
    static uint64_t s_last_map_poll_ms = 0ull;
    static uint16_t s_last_map_zone = 0xFFFFu;
    static bool s_show_exits = true;
    static bool s_show_items = true;
    static bool s_show_trainers = true;
    static bool s_show_wilds = true;
    static bool s_show_collected = false;
    static float s_map_zoom = 1.4f;
    static int s_wp_tab = 0;
    static bool s_manual_pan = false;
    static float s_pan_gx = 0.0f;
    static float s_pan_gz = 0.0f;

    bool wide = is_wide_companion_layout();
    uint64_t now_ms = SDL_GetTicks();
    const PokebwMapSnapshot *amap = host_map_get();

    if (gear->valid != 0u) {
        if (amap->valid == 0u || amap->zone_id != gear->zone_id ||
            s_last_map_zone != gear->zone_id) {
            s_last_map_zone = static_cast<uint16_t>(gear->zone_id);
            s_last_map_poll_ms = now_ms;
            s_manual_pan = false;
            g_map_track.zone_id = static_cast<uint16_t>(gear->zone_id);
            g_map_track.kind = MAP_TARGET_NONE;
            g_map_track.idx = -1;
            host_map_request_submit(1, now_ms);
        } else if (now_ms - s_last_map_poll_ms >= 220ull) {
            s_last_map_poll_ms = now_ms;
            host_map_request_submit(0, now_ms);
        }
    }

    float outer_w = std::max(160.0f, ImGui::GetContentRegionAvail().x);
    float outer_h = std::max(260.0f, ImGui::GetContentRegionAvail().y - 2.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    if (ImGui::BeginChild("##map_kosmos_shell", ImVec2(outer_w, outer_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        float inset_est = std::clamp(ws.x / 548.0f, 0.85f, 4.20f) * 5.0f;
        float k = dex_unit_from_w(std::max(120.0f, ws.x - inset_est * 2.0f), wide);
        float inset = 5.0f * k;
        float inner_w = std::max(120.0f, ws.x - inset * 2.0f);
        float hdr_h = 22.0f * k;
        float footer_h = 18.0f * k;
        float footer_top_rel = ws.y - inset - footer_h;

        draw_dex_panel_frame(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                             9.0f * k, 0x0C0C0Eu, 0x780E20u, k, true);
        draw_chamfer_poly(dl, ImVec2(wp.x + 2.4f * k, wp.y + 2.4f * k),
                          ImVec2(wp.x + ws.x - 2.4f * k, wp.y + ws.y - 2.4f * k),
                          8.0f * k, 0, eidos_u32(0x3C0812u, 255), std::max(1.0f, 0.85f * k));

        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + ws.y - inset),
                          eidos_u32(0x181818u, 244));
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + footer_top_rel + std::max(1.2f, k)),
                          eidos_u32(0x780E20u, 255));

        if (gear->valid == 0u || amap->valid == 0u) {
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "AREA MAP", gear->valid ? gear->zone_name : "OFFLINE", nullptr, k);
            ImVec2 msg_p0(wp.x + inset, wp.y + inset + hdr_h + 6.0f * k);
            ImVec2 msg_p1(wp.x + ws.x - inset, wp.y + footer_top_rel - 4.0f * k);
            draw_dex_panel_frame(dl, msg_p0, msg_p1, 6.0f * k, 0x08080Au, 0x780E20u, k, true);
            const char *msg = gear->valid ? "Scanning area terrain, exits & entities..."
                                          : "Enter the overworld to scan area items & terrain.";
            ImVec2 msz = dex_calc_text_sz(11.4f * k, msg);
            dex_draw_text_sz(dl,
                             ImVec2((msg_p0.x + msg_p1.x - msz.x) * 0.5f,
                                    (msg_p0.y + msg_p1.y - msz.y) * 0.5f),
                             11.4f * k, 0x9C9C9Cu, 0x393939, msg);
        } else {
            if (g_map_track.zone_id != amap->zone_id) {
                g_map_track.zone_id = amap->zone_id;
                g_map_track.kind = MAP_TARGET_NONE;
                g_map_track.idx = -1;
            }
            char hdr_right[64];
            if (amap->uncollected_balls == 0u && amap->uncollected_hidden == 0u) {
                std::snprintf(hdr_right, sizeof(hdr_right), "(%d, %d)  ALL CLEAR",
                              (int)amap->player_gx, (int)amap->player_gz);
            } else {
                std::snprintf(hdr_right, sizeof(hdr_right), "(%d, %d)  %u BALL%s  %u HID",
                              (int)amap->player_gx, (int)amap->player_gz,
                              (unsigned)amap->uncollected_balls,
                              amap->uncollected_balls == 1u ? "" : "S",
                              (unsigned)amap->uncollected_hidden);
            }
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "AREA MAP", amap->zone_name, hdr_right, k);

            float chip_y = inset + hdr_h + 3.5f * k;
            float chip_h = 14.5f * k;
            ImGui::SetCursorPos(ImVec2(inset, chip_y));
            if (draw_map_chip_toggle("##mc_exits", "EXITS", 0x00D5C5u, s_show_exits, k, chip_h)) {
                s_show_exits = !s_show_exits;
            }
            ImGui::SameLine(0.0f, 3.5f * k);
            if (draw_map_chip_toggle("##mc_items", "ITEMS", 0xFFBD29u, s_show_items, k, chip_h)) {
                s_show_items = !s_show_items;
            }
            ImGui::SameLine(0.0f, 3.5f * k);
            if (draw_map_chip_toggle("##mc_trainers", "TRAINERS", 0xDE184Au, s_show_trainers, k, chip_h)) {
                s_show_trainers = !s_show_trainers;
            }
            ImGui::SameLine(0.0f, 3.5f * k);
            if (draw_map_chip_toggle("##mc_wilds", "WILDS", 0x94EE18u, s_show_wilds, k, chip_h)) {
                s_show_wilds = !s_show_wilds;
            }
            ImGui::SameLine(0.0f, 3.5f * k);
            if (draw_map_chip_toggle("##mc_got", "GOT", 0x9C9C9Cu, s_show_collected, k, chip_h)) {
                s_show_collected = !s_show_collected;
            }
            if (PokebwSettings *mcfg = host_settings_get()) {
                ImGui::SameLine(0.0f, 3.5f * k);
                bool real_3d = (mcfg->map_visual_style == 0);
                if (draw_map_chip_toggle("##mc_3dmap", "3D MAP", 0x39FFBDu, real_3d, k, chip_h)) {
                    mcfg->map_visual_style = real_3d ? 1 : 0;
                    host_settings_save();
                    if (mcfg->map_visual_style == 0) {
                        host_map_request_submit(1, now_ms);
                    }
                }
            }

            if (wide) {
                char zbuf[16];
                std::snprintf(zbuf, sizeof(zbuf), "%.1fx", s_map_zoom);
                float zm_w = 18.0f * k;
                float zp_w = 18.0f * k;
                float zv_w = 34.0f * k;
                float ct_w = 46.0f * k;
                float gap_z = 3.0f * k;
                float right_x = ws.x - inset - (zm_w + zv_w + zp_w + ct_w + gap_z * 3.0f);
                ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 6.0f * k, right_x));
                if (draw_map_chip_toggle("##mz_out", "-", 0xD5D5D5u, false, k, chip_h)) {
                    s_map_zoom = std::max(0.7f, s_map_zoom - 0.2f);
                }
                ImGui::SameLine(0.0f, gap_z);
                draw_map_chip_toggle("##mz_val", zbuf, 0x39FFBDu, true, k, chip_h);
                ImGui::SameLine(0.0f, gap_z);
                if (draw_map_chip_toggle("##mz_in", "+", 0xD5D5D5u, false, k, chip_h)) {
                    s_map_zoom = std::min(2.6f, s_map_zoom + 0.2f);
                }
                ImGui::SameLine(0.0f, gap_z);
                if (draw_map_chip_toggle("##mz_ctr", "CENTER", 0x00D5C5u, s_manual_pan, k, chip_h)) {
                    s_manual_pan = false;
                }
            }

            float body_top = chip_y + chip_h + 4.0f * k;
            float body_h = std::max(140.0f, footer_top_rel - body_top - 4.0f * k);
            float p_wx = static_cast<float>(amap->player_gx) + static_cast<float>(amap->player_sub_x) / 256.0f;
            float p_wz = static_cast<float>(amap->player_gz) + static_cast<float>(amap->player_sub_z) / 256.0f;
            if (!s_manual_pan) {
                s_pan_gx = p_wx;
                s_pan_gz = p_wz;
            }

            MapRenderOpts ropts = {};
            ropts.zoom = s_map_zoom;
            ropts.cam_gx = s_pan_gx;
            ropts.cam_gz = s_pan_gz;
            ropts.show_exits = s_show_exits;
            ropts.show_items = s_show_items;
            ropts.show_collected = s_show_collected;
            ropts.show_trainers = s_show_trainers;
            ropts.show_wilds = s_show_wilds;
            ropts.pip_mode = false;
            ropts.exit_labels = true;
            ropts.allow_pan_tap = true;
            ropts.track_kind = g_map_track.kind;
            ropts.track_idx = g_map_track.idx;

            MapCanvasInteraction mact = {};
            if (wide) {
                float gap_col = 6.0f * k;
                float map_w = std::floor((inner_w - gap_col) * 0.58f);
                float list_w = inner_w - gap_col - map_w;

                ImGui::SetCursorPos(ImVec2(inset, body_top));
                draw_map_canvas("##area_map_canvas", amap, map_w, body_h, ropts, &mact);

                ImGui::SetCursorPos(ImVec2(inset + map_w + gap_col, body_top));
                ImGui::BeginGroup();
                draw_map_waypoint_panel(amap, s_show_collected, s_wp_tab, k, list_w, body_h);
                ImGui::EndGroup();
            } else {
                float map_h = std::clamp(body_h * 0.52f, 150.0f, body_h - 120.0f);
                float wp_h = std::max(100.0f, body_h - map_h - 5.0f * k);
                ImGui::SetCursorPos(ImVec2(inset, body_top));
                draw_map_canvas("##area_map_canvas", amap, inner_w, map_h, ropts, &mact);

                ImGui::SetCursorPos(ImVec2(inset, body_top + map_h + 5.0f * k));
                ImGui::BeginGroup();
                draw_map_waypoint_panel(amap, s_show_collected, s_wp_tab, k, inner_w, wp_h);
                ImGui::EndGroup();
            }

            if (mact.panned) {
                s_manual_pan = true;
                s_pan_gx = std::clamp(s_pan_gx + mact.pan_dgx,
                                      static_cast<float>(amap->origin_x),
                                      static_cast<float>(amap->origin_x + amap->grid_w));
                s_pan_gz = std::clamp(s_pan_gz + mact.pan_dgz,
                                      static_cast<float>(amap->origin_z),
                                      static_cast<float>(amap->origin_z + amap->grid_h));
            } else if (mact.tapped) {
                g_map_track.zone_id = amap->zone_id;
                if (g_map_track.kind == mact.tap_kind && g_map_track.idx == mact.tap_idx) {
                    g_map_track.kind = MAP_TARGET_NONE;
                    g_map_track.idx = -1;
                } else {
                    g_map_track.kind = mact.tap_kind;
                    g_map_track.idx = mact.tap_idx;
                    s_wp_tab = (mact.tap_kind == MAP_TARGET_ITEM) ? 0
                             : (mact.tap_kind == MAP_TARGET_WARP ? 1 : 2);
                }
            }

            /* Full-Width Kosmos Keycap Footer Bar */
            ImGui::SetCursorPos(ImVec2(inset + 4.0f * k, footer_top_rel + 2.5f * k));
            if (draw_dex_footer_btn("A", g_map_track.kind != MAP_TARGET_NONE ? "Clear Track" : "Track Nearest",
                                    g_map_track.kind != MAP_TARGET_NONE, true, k)) {
                if (g_map_track.kind != MAP_TARGET_NONE) {
                    g_map_track.kind = MAP_TARGET_NONE;
                    g_map_track.idx = -1;
                } else {
                    int best_i = -1, best_d2 = 0x7FFFFFFF;
                    for (int i = 0; i < static_cast<int>(amap->item_count); i++) {
                        if (amap->items[i].collected != 0u) continue;
                        int dx = (int)amap->items[i].gx - (int)amap->player_gx;
                        int dz = (int)amap->items[i].gz - (int)amap->player_gz;
                        if (dx * dx + dz * dz < best_d2) {
                            best_d2 = dx * dx + dz * dz;
                            best_i = i;
                        }
                    }
                    if (best_i >= 0) {
                        g_map_track.zone_id = amap->zone_id;
                        g_map_track.kind = MAP_TARGET_ITEM;
                        g_map_track.idx = best_i;
                        s_wp_tab = 0;
                    }
                }
            }
            ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("X", "Collected", s_show_collected, true, k)) {
                s_show_collected = !s_show_collected;
            }
            ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("L", "Center", s_manual_pan, true, k)) {
                s_manual_pan = false;
            }
            ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("R", "Rescan", false, true, k)) {
                s_last_map_poll_ms = now_ms;
                s_manual_pan = false;
                host_map_request_submit(1, now_ms);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}

void draw_sort_pc_column(const PokebwGearSnapshot *gear)
{
    static int s_pc_sel = -1;
    static int s_pc_mode = POKEBW_SORT_PC_DEX;
    static const char *const k_pc_mode_names[] = {
        "Dex # (National)",
        "Name (A-Z)",
        "Level (High -> Low)",
        "Type",
        "Shiny First"
    };

    int usable_boxes = static_cast<int>(gear->box_usable_count);
    if (usable_boxes > POKEBW_GEAR_MAX_BOXES) {
        usable_boxes = POKEBW_GEAR_MAX_BOXES;
    }
    if (s_pc_sel < 0) {
        s_pc_sel = (usable_boxes > 0 && gear->box_current < static_cast<uint8_t>(usable_boxes))
                       ? static_cast<int>(gear->box_current) + 1
                       : 0;
    }
    if (s_pc_sel > usable_boxes) {
        s_pc_sel = 0;
    }

    int total_box_mons = 0;
    for (int b = 0; b < usable_boxes; b++) {
        total_box_mons += static_cast<int>(gear->box_counts[b]);
    }

    ImGui::TextColored(ImVec4(0.56f, 0.80f, 1.00f, 1.0f),
                       "PC Storage (%d Pokemon / %d Boxes)", total_box_mons, usable_boxes);
    if (usable_boxes > 0) {
        char pc_preview[64];
        if (s_pc_sel == 0) {
            std::snprintf(pc_preview, sizeof(pc_preview),
                          "All Usable Boxes (%d Pokemon)", total_box_mons);
        } else {
            int bi = s_pc_sel - 1;
            const char *bname = gear->box_names[bi][0] != '\0' ? gear->box_names[bi] : "Box";
            std::snprintf(pc_preview, sizeof(pc_preview), "%s (%u/30)%s",
                          bname, static_cast<unsigned>(gear->box_counts[bi]),
                          (bi == static_cast<int>(gear->box_current)) ? " *" : "");
        }

        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##target_box", pc_preview)) {
            char item_lbl[64];
            std::snprintf(item_lbl, sizeof(item_lbl),
                          "All Usable Boxes (%d Pokemon)", total_box_mons);
            if (ImGui::Selectable(item_lbl, s_pc_sel == 0)) {
                s_pc_sel = 0;
            }
            for (int b = 0; b < usable_boxes; b++) {
                const char *bname = gear->box_names[b][0] != '\0' ? gear->box_names[b] : "Box";
                std::snprintf(item_lbl, sizeof(item_lbl), "%s (%u/30)%s",
                              bname, static_cast<unsigned>(gear->box_counts[b]),
                              (b == static_cast<int>(gear->box_current)) ? " [Current]" : "");
                ImGui::PushID(b);
                if (ImGui::Selectable(item_lbl, s_pc_sel == b + 1)) {
                    s_pc_sel = b + 1;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }

        s_pc_mode = std::clamp(s_pc_mode, 0, 4);
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::Combo("##box_order", &s_pc_mode, k_pc_mode_names, 5);

        const char *pc_btn = (s_pc_sel == 0) ? "Sort All PC Boxes" : "Sort Selected Box";
        bool pc_clicked = false;
        if (is_pokedex_eidos_mode()) {
            pc_clicked = eidos_button_ex(pc_btn, ImVec2(-1.0f, 0.0f), 0x08B4FFu,
                                         true, true, false, active_eidos_style());
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.44f, 0.72f, 0.92f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.54f, 0.84f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.14f, 0.34f, 0.58f, 1.0f));
            pc_clicked = ImGui::Button(pc_btn, ImVec2(-1.0f, 0.0f));
            ImGui::PopStyleColor(3);
        }
        if (pc_clicked) {
            int kind = (s_pc_sel == 0) ? POKEBW_SORT_KIND_PC_ALL : POKEBW_SORT_KIND_PC_BOX;
            int target = (s_pc_sel == 0) ? 0 : (s_pc_sel - 1);
            host_sort_request_submit(kind, s_pc_mode, target,
                                     static_cast<unsigned long long>(SDL_GetTicks()));
        }
    } else {
        ImGui::TextDisabled("PC Box data unavailable yet.");
    }
}

void draw_sort_bag_column(const PokebwGearSnapshot *gear)
{
    static int s_bag_sel = 0;
    static int s_bag_mode = POKEBW_SORT_BAG_GAME;
    static const char *const k_bag_mode_names[] = {
        "Game Order (Category)",
        "Name (A-Z)",
        "Quantity (High -> Low)",
        "Item ID"
    };
    static const char *const k_bag_pocket_names[POKEBW_GEAR_BAG_POCKETS] = {
        "Items", "Medicine", "TM & HM", "Berries", "Key Items"
    };

    int total_bag = 0;
    for (int pk = 0; pk < POKEBW_GEAR_BAG_POCKETS; pk++) {
        total_bag += static_cast<int>(gear->bag_pocket_counts[pk]);
    }
    ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.65f, 1.0f),
                       "Bag Pockets (%d total stacks)", total_bag);

    s_bag_sel = std::clamp(s_bag_sel, 0, POKEBW_GEAR_BAG_POCKETS);
    char bag_preview[64];
    if (s_bag_sel == 0) {
        std::snprintf(bag_preview, sizeof(bag_preview), "All Pockets (%d stacks)", total_bag);
    } else {
        int pk = s_bag_sel - 1;
        std::snprintf(bag_preview, sizeof(bag_preview), "%s (%u stacks)",
                      k_bag_pocket_names[pk],
                      static_cast<unsigned>(gear->bag_pocket_counts[pk]));
    }

    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##target_pocket", bag_preview)) {
        char pk_lbl[64];
        std::snprintf(pk_lbl, sizeof(pk_lbl), "All Pockets (%d stacks)", total_bag);
        if (ImGui::Selectable(pk_lbl, s_bag_sel == 0)) {
            s_bag_sel = 0;
        }
        for (int pk = 0; pk < POKEBW_GEAR_BAG_POCKETS; pk++) {
            std::snprintf(pk_lbl, sizeof(pk_lbl), "%s (%u stacks)",
                          k_bag_pocket_names[pk],
                          static_cast<unsigned>(gear->bag_pocket_counts[pk]));
            if (ImGui::Selectable(pk_lbl, s_bag_sel == pk + 1)) {
                s_bag_sel = pk + 1;
            }
        }
        ImGui::EndCombo();
    }

    s_bag_mode = std::clamp(s_bag_mode, 0, 3);
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::Combo("##bag_order", &s_bag_mode, k_bag_mode_names, 4);

    const char *bag_btn = (s_bag_sel == 0) ? "Sort All Bag Pockets" : "Sort Selected Pocket";
    bool bag_clicked = false;
    if (is_pokedex_eidos_mode()) {
        bag_clicked = eidos_button_ex(bag_btn, ImVec2(-1.0f, 0.0f), 0xEE527Bu,
                                      true, true, false, active_eidos_style());
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.56f, 0.42f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.68f, 0.50f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.14f, 0.44f, 0.32f, 1.0f));
        bag_clicked = ImGui::Button(bag_btn, ImVec2(-1.0f, 0.0f));
        ImGui::PopStyleColor(3);
    }
    if (bag_clicked) {
        int kind = (s_bag_sel == 0) ? POKEBW_SORT_KIND_BAG_ALL : POKEBW_SORT_KIND_BAG_POCKET;
        int target = (s_bag_sel == 0) ? 0 : (s_bag_sel - 1);
        host_sort_request_submit(kind, s_bag_mode, target,
                                 static_cast<unsigned long long>(SDL_GetTicks()));
    }
}

void draw_companion_sort_tab(const PokebwGearSnapshot *gear)
{
    if (is_pokedex_eidos_mode()) {
        eidos_section_header("AUTO-SORTER", "PC & Bag", nullptr, 0xEE527Bu, active_eidos_style());
    } else {
        ImGui::Spacing();
    }
    if (gear->valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to sort PC Boxes or Bag pockets.");
        return;
    }
    if (is_wide_companion_layout()) {
        if (ImGui::BeginTable("##sort_split", 2,
                              ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableNextColumn();
            draw_sort_pc_column(gear);
            ImGui::TableNextColumn();
            draw_sort_bag_column(gear);
            ImGui::EndTable();
        }
    } else {
        draw_sort_pc_column(gear);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        draw_sort_bag_column(gear);
    }
    if (host_sort_status()[0] != '\0') {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", host_sort_status());
    }
}

void draw_dex_list_row(const PokebwDexIndex *dex_idx, uint16_t sp, bool show_unova,
                       bool selected, float row_w, float row_h, float k, bool &out_clicked)
{
    float w = std::max(120.0f, row_w);
    float font_lg = 12.8f * k;

    char bid[32];
    std::snprintf(bid, sizeof(bid), "##dexrow_%u", (unsigned)sp);
    bool clicked = ImGui::InvisibleButton(bid, ImVec2(w, row_h));
    bool hovered = ImGui::IsItemHovered();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();

    uint32_t fill_rgb = selected ? 0x3C0812u : (hovered ? 0x241018u : 0x181818u);
    uint32_t edge_rgb = selected ? 0xE61E3Cu : (hovered ? 0x780E20u : 0x393939u);
    draw_dex_panel_frame(dl, p0, p1, 4.0f * k, fill_rgb, edge_rgb, k, true);

    uint32_t num_col = selected ? 0xEE527Bu : 0xD5D5D5u;
    float x = p0.x + 7.5f * k;
    float cy = (p0.y + p1.y) * 0.5f;

    /* 1. Caught Ball / Seen Ring / blank unseen gutter */
    float mark_r = std::clamp(5.2f * k, 4.5f, row_h * 0.24f);
    draw_dex_caught_mark(dl, ImVec2(x + mark_r, cy), mark_r, dex_idx->dex_state[sp]);
    x += mark_r * 2.0f + 7.0f * k;

    /* 2. 3-digit Unova / National Dex number (no '#' prefix) */
    char num_buf[8];
    uint16_t disp_no = show_unova ? dex_idx->unova_no[sp] : sp;
    if (show_unova && disp_no == 0xFFFFu) {
        std::snprintf(num_buf, sizeof(num_buf), "---");
    } else {
        std::snprintf(num_buf, sizeof(num_buf), "%03u", (unsigned)disp_no);
    }
    dex_draw_text_sz(dl, ImVec2(x, cy - font_lg * 0.5f), font_lg, num_col, 0x393939, num_buf);
    x += dex_calc_text_sz(font_lg, "000").x + 7.0f * k;

    /* 3. 32x32 ROM sprite icon from atlas */
    float icon_sz = std::clamp(26.0f * k, 20.0f, row_h - 4.0f * k);
    if (g_dex_icon_atlas_tex != 0u && sp >= 1u && sp <= POKEBW_DEX_MAX_SPECIES) {
        constexpr float kCols = 26.0f;
        constexpr float kRows = 25.0f;
        float c = static_cast<float>(sp % 26);
        float r = static_cast<float>(sp / 26);
        ImVec2 uv0(c / kCols, r / kRows);
        ImVec2 uv1((c + 1.0f) / kCols, (r + 1.0f) / kRows);
        ImVec2 ip0(x, cy - icon_sz * 0.5f - 1.0f * k);
        ImVec2 ip1(ip0.x + icon_sz, ip0.y + icon_sz);
        dl->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(g_dex_icon_atlas_tex)),
                     ip0, ip1, uv0, uv1);
        x += icon_sz + 6.5f * k;
    }

    /* 4. Crisp white Species Name */
    dl->PushClipRect(ImVec2(x, p0.y), ImVec2(p1.x - 6.0f * k, p1.y), true);
    dex_draw_text_sz(dl, ImVec2(x, cy - font_lg * 0.5f), font_lg, 0xFFFFFFu, 0x393939,
                     dex_idx->names[sp]);
    dl->PopClipRect();

    out_clicked = clicked;
}

bool draw_dex_species_showcase(const PokebwDexDetail *det, const PokebwDexIndex *idx,
                               uint16_t sp, bool show_unova, bool is_entry_mode,
                               bool compact_narrow, float panel_w, float panel_h, float k,
                               uint64_t now_ms, bool s_shiny, uint8_t s_form,
                               int eidos_theme, bool &out_open_entry,
                               const char *bar1_lbl, const char *bar1_val,
                               const char *bar2_lbl, const char *bar2_val)
{
    out_open_entry = false;
    if (sp == 0u || sp > POKEBW_DEX_MAX_SPECIES) {
        return false;
    }
    bool have_det = (det != nullptr && det->valid != 0u && det->species == sp);
    float font_lg = 13.0f * k;
    float font_md = 11.2f * k;
    float font_sm = 9.6f * k;
    float avail_w = std::max(100.0f, panel_w);

    uint8_t t1 = have_det ? det->type1 : (idx && idx->valid ? idx->type1[sp] : 17u);
    uint8_t t2 = have_det ? det->type2 : (idx && idx->valid ? idx->type2[sp] : t1);
    const char *name = (have_det && det->name[0] != '\0')
                           ? det->name
                           : ((idx && idx->valid && idx->names[sp][0] != '\0') ? idx->names[sp] : "...");
    uint16_t disp_no = show_unova
                           ? (have_det ? det->unova_no : (idx && idx->valid ? idx->unova_no[sp] : 0xFFFFu))
                           : sp;

    float box_h = compact_narrow
                      ? (font_lg + font_md + std::clamp(avail_w * 0.25f, 76.0f * k, 112.0f * k) + 18.0f * k)
                      : std::max(panel_h, font_lg + font_md + 120.0f * k);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.5f * k, 3.0f * k));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    if (ImGui::BeginChild("##dex_showcase", ImVec2(panel_w, box_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        draw_dex_panel_frame(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                             5.5f * k, 0x08080Au, 0x780E20u, k, true);

        float pad = 6.5f * k;
        float inner_w = std::max(60.0f, ws.x - pad * 2.0f);
        char no_buf[16];
        if (show_unova && disp_no == 0xFFFFu) {
            std::snprintf(no_buf, sizeof(no_buf), "---");
        } else {
            std::snprintf(no_buf, sizeof(no_buf), "%03u", (unsigned)disp_no);
        }

        /* Top-right flat chamfered Type tag(s) */
        float tag_h = 13.0f * k;
        float tag_w = std::max(dex_calc_text_sz(font_sm, "GRASS").x + 12.0f * k, 48.0f * k);
        float tx = wp.x + ws.x - pad - tag_w;
        float ty = wp.y + pad;
        draw_dex_type_tag_upper(dl, ImVec2(tx, ty), tag_w, tag_h, t1, k);
        if (t2 != t1) {
            tx -= tag_w + 3.5f * k;
            draw_dex_type_tag_upper(dl, ImVec2(tx, ty), tag_w, tag_h, t2, k);
        }

        /* Top-left: pink 001 + white Name + muted white Category */
        dl->PushClipRect(ImVec2(wp.x + pad, wp.y + pad),
                         ImVec2(std::max(wp.x + pad + 40.0f, tx - 4.0f * k), wp.y + pad + font_lg + 2.0f * k),
                         true);
        dex_draw_text_sz(dl, ImVec2(wp.x + pad, wp.y + pad), font_lg, 0xEE527Bu, 0x393939, no_buf);
        float nw = dex_calc_text_sz(font_lg, no_buf).x;
        dex_draw_text_sz(dl, ImVec2(wp.x + pad + nw + 6.5f * k, wp.y + pad),
                         font_lg, 0xFFFFFFu, 0x393939, name);
        dl->PopClipRect();

        char cat_buf[48];
        if (have_det && det->category[0] != '\0') {
            if (std::strstr(det->category, "Pok") != nullptr) {
                std::snprintf(cat_buf, sizeof(cat_buf), "%s", det->category);
            } else {
                std::snprintf(cat_buf, sizeof(cat_buf), "%s Pokemon", det->category);
            }
        } else {
            std::snprintf(cat_buf, sizeof(cat_buf), "Pokedex Entry");
        }
        dl->PushClipRect(ImVec2(wp.x + pad, wp.y + pad + font_lg + 1.0f * k),
                         ImVec2(wp.x + ws.x - pad, wp.y + pad + font_lg + font_md + 5.0f * k), true);
        dex_draw_text_sz(dl, ImVec2(wp.x + pad, wp.y + pad + font_lg + 2.5f * k),
                         font_md, 0xD5D5D5u, 0x393939, cat_buf);
        dl->PopClipRect();

        const char *ht = (have_det && det->height_str[0] != '\0') ? det->height_str : "--'--\"";
        const char *wt = (have_det && det->weight_str[0] != '\0') ? det->weight_str : "---.- lbs.";
        const char *l1 = (bar1_lbl != nullptr) ? bar1_lbl : "HT";
        const char *v1 = (bar1_val != nullptr) ? bar1_val : ht;
        const char *l2 = (bar2_lbl != nullptr) ? bar2_lbl : "WT";
        const char *v2 = (bar2_val != nullptr) ? bar2_val : wt;

        if (!compact_narrow) {
            float bar_h = 15.5f * k;
            float bars_tot = bar_h * 2.0f + 3.0f * k;
            float bars_top = ws.y - pad - bars_tot;
            float stage_top = pad + font_lg + font_md + 6.0f * k;
            float stage_h_avail = std::max(40.0f, bars_top - stage_top - 4.0f * k);

            ImGui::SetCursorPos(ImVec2(pad, stage_top));
            ImGui::InvisibleButton("##dex_pic_hit", ImVec2(inner_w, stage_h_avail));
            bool pic_click = ImGui::IsItemClicked();
            ImVec2 sp0 = ImGui::GetItemRectMin();
            ImVec2 sp1 = ImGui::GetItemRectMax();
            float sw = sp1.x - sp0.x;
            float sh = sp1.y - sp0.y;

            ImVec2 ped_c((sp0.x + sp1.x) * 0.5f, sp1.y - 8.5f * k);
            dl->AddEllipseFilled(ped_c, ImVec2(sw * 0.37f, 7.0f * k), IM_COL32(120, 14, 32, 250));
            dl->AddEllipseFilled(ImVec2(ped_c.x, ped_c.y + 1.0f * k),
                                 ImVec2(sw * 0.29f, 4.0f * k), IM_COL32(60, 8, 18, 255));

            if (have_det && g_dex_sprite_tex != 0u && g_dex_sprite_w > 0 && g_dex_sprite_h > 0) {
                float fit_w = sw - 6.0f * k;
                float fit_h = sh - 8.0f * k;
                float scale = std::min(fit_w / static_cast<float>(g_dex_sprite_w),
                                       fit_h / static_cast<float>(g_dex_sprite_h));
                if (scale >= 1.0f) {
                    scale = std::floor(scale);
                }
                float dw = static_cast<float>(g_dex_sprite_w) * scale;
                float dh = static_cast<float>(g_dex_sprite_h) * scale;
                ImVec2 dp0(ped_c.x - dw * 0.5f, ped_c.y - dh + 2.5f * k);
                dl->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(g_dex_sprite_tex)),
                             dp0, ImVec2(dp0.x + dw, dp0.y + dh));
            }
            if (pic_click) {
                if (is_entry_mode) {
                    host_dex_request_submit_ex(0, 1, s_shiny ? 1 : 0, sp, s_form, now_ms);
                } else {
                    out_open_entry = true;
                }
            }

            ImGui::SetCursorPos(ImVec2(pad, bars_top));
            ImGui::BeginGroup();
            draw_dex_info_bar(l1, v1, k, eidos_theme, inner_w);
            ImGui::Dummy(ImVec2(1.0f, 3.0f * k));
            draw_dex_info_bar(l2, v2, k, eidos_theme, inner_w);
            ImGui::EndGroup();
        } else {
            /* Narrow Entry compact showcase */
            float spr_box = std::max(56.0f, ws.y - (pad + font_lg + font_md + 9.0f * k));
            ImGui::SetCursorPos(ImVec2(pad, pad + font_lg + font_md + 5.5f * k));
            if (ImGui::BeginTable("##dex_narrow_hdr", 2, ImGuiTableFlags_SizingStretchProp,
                                  ImVec2(inner_w, spr_box))) {
                ImGui::TableSetupColumn("Pic", ImGuiTableColumnFlags_WidthFixed, spr_box + 6.0f * k);
                ImGui::TableSetupColumn("Meta", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::InvisibleButton("##dex_npic_hit", ImVec2(spr_box, spr_box));
                if (ImGui::IsItemClicked() && is_entry_mode) {
                    host_dex_request_submit_ex(0, 1, s_shiny ? 1 : 0, sp, s_form, now_ms);
                }
                ImVec2 sp0 = ImGui::GetItemRectMin();
                ImVec2 sp1 = ImGui::GetItemRectMax();
                ImVec2 ped_c((sp0.x + sp1.x) * 0.5f, sp1.y - 6.0f * k);
                dl->AddEllipseFilled(ped_c, ImVec2(spr_box * 0.38f, 5.5f * k), IM_COL32(120, 14, 32, 250));
                if (have_det && g_dex_sprite_tex != 0u && g_dex_sprite_w > 0 && g_dex_sprite_h > 0) {
                    float scale = std::min((spr_box - 4.0f * k) / static_cast<float>(g_dex_sprite_w),
                                           (spr_box - 7.0f * k) / static_cast<float>(g_dex_sprite_h));
                    float dw = static_cast<float>(g_dex_sprite_w) * scale;
                    float dh = static_cast<float>(g_dex_sprite_h) * scale;
                    ImVec2 dp0(ped_c.x - dw * 0.5f, ped_c.y - dh + 2.0f * k);
                    dl->AddImage(static_cast<ImTextureID>(static_cast<uintptr_t>(g_dex_sprite_tex)),
                                 dp0, ImVec2(dp0.x + dw, dp0.y + dh));
                }
                ImGui::TableNextColumn();
                float cw = std::max(60.0f, ImGui::GetContentRegionAvail().x);
                draw_dex_info_bar(l1, v1, k, eidos_theme, cw);
                ImGui::Dummy(ImVec2(1.0f, 3.0f * k));
                draw_dex_info_bar(l2, v2, k, eidos_theme, cw);
                ImGui::EndTable();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    return have_det;
}

static bool draw_dex_chip_btn(const char *id, const char *label, float font_sz,
                              uint32_t accent_rgb, bool selected, float k, float width = 0.0f)
{
    ImVec2 tsz = dex_calc_text_sz(font_sz, label);
    float w = (width > 0.0f) ? width : (tsz.x + 12.0f * k);
    float h = font_sz + 6.5f * k;
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered();
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    uint32_t fill = selected ? eidos_mix(0x181818u, accent_rgb, 0.35f) : (hovered ? 0x241018u : 0x181818u);
    uint32_t edge = selected ? accent_rgb : (hovered ? accent_rgb : 0x393939u);
    draw_dex_panel_frame(dl, p0, p1, 3.5f * k, fill, edge, k, true);
    dex_draw_text_sz(dl, ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f),
                     font_sz, selected ? 0xFFFFFFu : 0xD5D5D5u, 0x393939, label);
    return clicked;
}

void draw_dex_detail_pane(const PokebwDexDetail *dex_det, const PokebwDexIndex *dex_idx,
                          uint16_t &s_selected_species, uint8_t &s_selected_form,
                          bool &s_dex_shiny, int &s_dex_entry_tab, int &s_dex_move_tab,
                          uint64_t &s_cry_anim_ms, uint8_t cur_season,
                          float panel_w, float panel_h, float k, uint64_t now_ms, int eidos_theme)
{
    static int s_area_season = 0; /* 0 = All, 1 = Spring, 2 = Summer, 3 = Autumn, 4 = Winter */
    static TouchDragScrollState s_dex_entry_scroll;
    static uint16_t s_entry_last_sp = 0u;
    float font_md = 11.4f * k;
    float font_sm = 9.8f * k;
    (void)eidos_theme;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    if (ImGui::BeginChild("##dex_entry_panel", ImVec2(panel_w, panel_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        draw_dex_panel_frame(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                             6.0f * k, 0x08080Au, 0x780E20u, k, true);

        float pad = 7.5f * k;
        float inner_w = std::max(80.0f, ws.x - pad * 2.0f);
        ImGui::SetCursorPos(ImVec2(pad, pad));

        if (dex_det == nullptr || dex_det->valid == 0u) {
            dex_draw_text_sz(dl, ImGui::GetCursorScreenPos(), font_md, 0x9C9C9Cu, 0x393939,
                             "Loading ROM Pokedex entry...");
        } else {
            static const char *const k_entry_tabs[6] = {
                "INFO", "AREA", "CRY", "FORM", "STATS", "MOVES"
            };
            int prev_tab = s_dex_entry_tab;
            draw_dex_tab_bar("##dex_entry_tabs", k_entry_tabs, 6, s_dex_entry_tab,
                             k, 0x780E20u, 0xE61E3Cu, inner_w, true);
            if (s_dex_entry_tab == 2 && prev_tab != 2) {
                s_cry_anim_ms = now_ms;
                host_dex_request_submit_ex(0, 1, s_dex_shiny ? 1 : 0,
                                           dex_det->species, dex_det->form, now_ms);
            }

            if (dex_det->species != s_entry_last_sp) {
                s_entry_last_sp = dex_det->species;
                touch_drag_scroll_reset(s_dex_entry_scroll);
            }
            if (prev_tab != s_dex_entry_tab) {
                touch_drag_scroll_reset(s_dex_entry_scroll);
            }
            float scroll_top = ImGui::GetCursorPosY();
            float scroll_h = std::max(72.0f, ws.y - scroll_top - pad);
            ImGui::SetCursorPos(ImVec2(pad, scroll_top));
            if (ImGui::BeginChild("##dex_entry_scroll", ImVec2(inner_w, scroll_h),
                                  ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
                touch_drag_scroll_begin(s_dex_entry_scroll, k);
                ImDrawList *bdl = ImGui::GetWindowDrawList();
                ImFont *fnt = ImGui::GetFont();
                float sh_off = std::max(1.0f, font_md * 0.075f);
                float body_w = std::max(60.0f, ImGui::GetContentRegionAvail().x);

                if (s_dex_entry_tab == 0) {
                    /* INFO: Wrapped ROM flavor text + divider + Abilities + Breeding bars */
                    const char *ftxt = (dex_det->flavor_text[0] != '\0') ? dex_det->flavor_text : "No data yet.";
                    uint32_t fcol = (dex_det->flavor_text[0] != '\0') ? 0xFFFFFFu : 0x9C9C9Cu;
                    ImVec2 fsz = fnt->CalcTextSizeA(font_md, FLT_MAX, body_w, ftxt);
                    ImGui::Dummy(ImVec2(body_w, fsz.y + 2.0f * k));
                    ImVec2 fp = ImGui::GetItemRectMin();
                    bdl->AddText(fnt, font_md, ImVec2(fp.x + sh_off, fp.y + sh_off),
                                 eidos_u32(0x393939u, 225), ftxt, nullptr, body_w);
                    bdl->AddText(fnt, font_md, fp, eidos_u32(fcol, 255), ftxt, nullptr, body_w);

                    ImGui::Dummy(ImVec2(1.0f, 3.0f * k));
                    ImVec2 rp = ImGui::GetCursorScreenPos();
                    bdl->AddRectFilled(rp, ImVec2(rp.x + body_w, rp.y + std::max(1.0f, 0.9f * k)),
                                       eidos_u32(0x3C0812u, 255));
                    ImGui::Dummy(ImVec2(1.0f, 4.0f * k));

                    /* ABILITIES row drawn at exact font_md */
                    ImGui::Dummy(ImVec2(body_w, font_md + 3.0f * k));
                    ImVec2 abp = ImGui::GetItemRectMin();
                    float ax = abp.x;
                    dex_draw_text_sz(bdl, ImVec2(ax, abp.y), font_md, 0xEE527Bu, 0x393939, "ABILITIES");
                    ax += dex_calc_text_sz(font_md, "ABILITIES").x + 8.0f * k;
                    bool any_ab = false;
                    bdl->PushClipRect(abp, ImVec2(abp.x + body_w, abp.y + font_md + 4.0f * k), true);
                    for (int a = 0; a < 3; a++) {
                        if (dex_det->ability_ids[a] == 0u || dex_det->abilities[a][0] == '\0') {
                            continue;
                        }
                        if (a > 0 && dex_det->ability_ids[a] == dex_det->ability_ids[0]) {
                            continue;
                        }
                        if (any_ab) {
                            dex_draw_text_sz(bdl, ImVec2(ax, abp.y), font_md, 0x9C9C9Cu, 0x393939, "|");
                            ax += dex_calc_text_sz(font_md, "|").x + 5.0f * k;
                        }
                        char ab_buf[40];
                        uint32_t ab_col = 0xFFFFFFu;
                        if (a == 2) {
                            std::snprintf(ab_buf, sizeof(ab_buf), "%s [HA]", dex_det->abilities[a]);
                            ab_col = 0xFFBD29u;
                        } else {
                            std::snprintf(ab_buf, sizeof(ab_buf), "%s", dex_det->abilities[a]);
                        }
                        dex_draw_text_sz(bdl, ImVec2(ax, abp.y), font_md, ab_col, 0x393939, ab_buf);
                        ax += dex_calc_text_sz(font_md, ab_buf).x + 5.0f * k;
                        any_ab = true;
                    }
                    if (!any_ab) {
                        dex_draw_text_sz(bdl, ImVec2(ax, abp.y), font_md, 0x9C9C9Cu, 0x393939, "Unknown");
                    }
                    bdl->PopClipRect();

                    ImGui::Dummy(ImVec2(1.0f, 3.5f * k));
                    char gbuf[40], egbuf[48], cycbuf[28], crbuf[24];
                    format_gender_ratio(dex_det->gender_ratio, gbuf, sizeof(gbuf));
                    int eg1 = dex_det->egg_group1 < 16u ? (int)dex_det->egg_group1 : 0;
                    int eg2 = dex_det->egg_group2 < 16u ? (int)dex_det->egg_group2 : 0;
                    if (eg2 != 0 && eg2 != eg1) {
                        std::snprintf(egbuf, sizeof(egbuf), "%s / %s", k_egg_group_names[eg1], k_egg_group_names[eg2]);
                    } else {
                        std::snprintf(egbuf, sizeof(egbuf), "%s", k_egg_group_names[eg1]);
                    }
                    std::snprintf(cycbuf, sizeof(cycbuf), "%u cycles (%u steps)",
                                  (unsigned)dex_det->egg_cycles, (unsigned)dex_det->egg_cycles * 256u);
                    std::snprintf(crbuf, sizeof(crbuf), "%u / 255", (unsigned)dex_det->catch_rate);
                    draw_dex_info_bar("EGG", egbuf, k, eidos_theme, body_w);
                    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                    draw_dex_info_bar("HATCH", cycbuf, k, eidos_theme, body_w);
                    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                    draw_dex_info_bar("CATCH", crbuf, k, eidos_theme, body_w);
                    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                    draw_dex_info_bar("GENDER", gbuf, k, eidos_theme, body_w);
                } else if (s_dex_entry_tab == 1) {
                    /* AREA: Season pills + Catch 'Em All tag + Kosmos chamfered location cards */
                    static const char *const k_season_pills[5] = {
                        "ALL", "SPR", "SUM", "AUT", "WIN"
                    };
                    draw_dex_tab_bar("##dex_area_seasons", k_season_pills, 5, s_area_season,
                                     k, 0x780E20u, 0xE61E3Cu, 0.0f, false);
                    if (dex_det->loc_catch_em_all_active != 0u) {
                        ImGui::SameLine(0.0f, 6.0f * k);
                        const char *cea = "CATCH 'EM ALL";
                        ImVec2 csz = dex_calc_text_sz(font_sm, cea);
                        float cw = csz.x + 10.0f * k;
                        float ch = 14.5f * k;
                        ImGui::Dummy(ImVec2(cw, ch));
                        ImVec2 cp0 = ImGui::GetItemRectMin();
                        ImVec2 cp1 = ImGui::GetItemRectMax();
                        draw_dex_panel_frame(bdl, cp0, cp1, 3.0f * k, 0x163414u, 0x94EE18u, k, true);
                        dex_draw_text_sz(bdl, ImVec2(cp0.x + (cw - csz.x) * 0.5f, cp0.y + (ch - csz.y) * 0.5f),
                                         font_sm, 0x94EE18u, 0x393939, cea);
                    } else {
                        static const char *const k_cur_snames[4] = { "Spring", "Summer", "Autumn", "Winter" };
                        ImGui::SameLine(0.0f, 6.0f * k);
                        ImGui::Dummy(ImVec2(50.0f * k, 14.5f * k));
                        ImVec2 sp = ImGui::GetItemRectMin();
                        char sb[20];
                        std::snprintf(sb, sizeof(sb), "(%s)", k_cur_snames[cur_season & 3u]);
                        dex_draw_text_sz(bdl, ImVec2(sp.x, sp.y + (14.5f * k - font_sm) * 0.5f),
                                         font_sm, 0x9C9C9Cu, 0x393939, sb);
                    }
                    ImGui::Dummy(ImVec2(1.0f, 3.0f * k));

                    static const char *const k_short_hab[POKEBW_DEX_HABITATS] = {
                        "Grass / Cave", "Dark Grass", "Phenomena",
                        "Surf", "Ripple Surf", "Fish", "Ripple Fish"
                    };
                    uint8_t s_mask = (s_area_season == 0) ? 0x0Fu : static_cast<uint8_t>(1u << (s_area_season - 1));
                    int shown_locs = 0;
                    for (int l = 0; l < (int)dex_det->loc_count; l++) {
                        const PokebwDexLocation &loc = dex_det->locations[l];
                        if ((loc.seasons_mask & s_mask) == 0u) {
                            continue;
                        }
                        int hi = loc.habitat < POKEBW_DEX_HABITATS ? (int)loc.habitat : 0;
                        float card_h = font_md + font_sm + 10.5f * k;
                        ImGui::Dummy(ImVec2(body_w, card_h));
                        ImVec2 cp0 = ImGui::GetItemRectMin();
                        ImVec2 cp1 = ImGui::GetItemRectMax();
                        draw_dex_panel_frame(bdl, cp0, cp1, 4.0f * k, 0x181818u, 0x393939u, k, true);

                        float px = 6.5f * k;
                        float py1 = cp0.y + 3.5f * k;
                        float py2 = py1 + font_md + 2.0f * k;

                        char rate_buf[16], lv_buf[24], hab_buf[48];
                        std::snprintf(rate_buf, sizeof(rate_buf), "%u%%", (unsigned)loc.chance_pct);
                        if (loc.min_lv == loc.max_lv) {
                            std::snprintf(lv_buf, sizeof(lv_buf), "Lv. %u", (unsigned)loc.min_lv);
                        } else {
                            std::snprintf(lv_buf, sizeof(lv_buf), "Lv. %u-%u",
                                          (unsigned)loc.min_lv, (unsigned)loc.max_lv);
                        }
                        if ((loc.seasons_mask & 0x0Fu) == 0x0Fu || s_area_season != 0) {
                            std::snprintf(hab_buf, sizeof(hab_buf), "%s", k_short_hab[hi]);
                        } else {
                            char sb[16];
                            int at = 0;
                            if (loc.seasons_mask & 1u) { sb[at++] = 'S'; sb[at++] = 'p'; }
                            if (loc.seasons_mask & 2u) { if (at) sb[at++] = '/'; sb[at++] = 'S'; sb[at++] = 'u'; }
                            if (loc.seasons_mask & 4u) { if (at) sb[at++] = '/'; sb[at++] = 'A'; sb[at++] = 'u'; }
                            if (loc.seasons_mask & 8u) { if (at) sb[at++] = '/'; sb[at++] = 'W'; sb[at++] = 'i'; }
                            sb[at] = '\0';
                            std::snprintf(hab_buf, sizeof(hab_buf), "%s  (%s)", k_short_hab[hi], sb);
                        }

                        float rw = dex_calc_text_sz(font_sm, rate_buf).x;
                        float lvw = dex_calc_text_sz(font_sm, lv_buf).x;
                        dex_draw_text_sz(bdl, ImVec2(cp1.x - px - rw, py1), font_sm, 0x94EE18u, 0x393939, rate_buf);
                        dex_draw_text_sz(bdl, ImVec2(cp1.x - px - lvw, py2), font_sm, 0xD5D5D5u, 0x393939, lv_buf);

                        bdl->PushClipRect(ImVec2(cp0.x + px, cp0.y),
                                          ImVec2(cp1.x - px - std::max(rw, lvw) - 6.0f * k, cp1.y), true);
                        dex_draw_text_sz(bdl, ImVec2(cp0.x + px, py1), font_md, 0xFFFFFFu, 0x393939, loc.place_name);
                        dex_draw_text_sz(bdl, ImVec2(cp0.x + px, py2), font_sm, 0x00D5C5u, 0x393939, hab_buf);
                        bdl->PopClipRect();
                        ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                        shown_locs++;
                    }
                    if (shown_locs == 0) {
                        const char *empty_msg = (dex_det->loc_count == 0u)
                                                    ? "No wild Unova encounters. (Evolution, Starter/Gift, Static, or Breeding)"
                                                    : "No spawns in selected season.";
                        ImVec2 esz = fnt->CalcTextSizeA(font_md, FLT_MAX, body_w, empty_msg);
                        ImGui::Dummy(ImVec2(body_w, esz.y + 4.0f * k));
                        bdl->AddText(fnt, font_md, ImGui::GetItemRectMin(), eidos_u32(0x9C9C9Cu, 255),
                                     empty_msg, nullptr, body_w);
                    } else if (dex_det->loc_truncated != 0u) {
                        char tb[48];
                        std::snprintf(tb, sizeof(tb), "(Showing first %u locations)",
                                      (unsigned)POKEBW_DEX_MAX_LOCATIONS);
                        ImGui::Dummy(ImVec2(body_w, font_sm + 2.0f * k));
                        dex_draw_text_sz(bdl, ImGui::GetItemRectMin(), font_sm, 0x9C9C9Cu, -1, tb);
                    }
                } else if (s_dex_entry_tab == 2) {
                    /* CRY */
                    float wave_h = std::clamp(scroll_h * 0.56f, 52.0f, 96.0f * k);
                    ImGui::Dummy(ImVec2(body_w, wave_h));
                    ImVec2 wp0 = ImGui::GetItemRectMin();
                    ImVec2 wp1 = ImGui::GetItemRectMax();
                    draw_dex_panel_frame(bdl, wp0, wp1, 5.0f * k, 0x0E0E12u, 0x780E20u, k, true);

                    bool playing = (s_cry_anim_ms != 0u && now_ms >= s_cry_anim_ms &&
                                    (now_ms - s_cry_anim_ms) < 1100ull);
                    int bars = 18;
                    float bw = (body_w - 18.0f * k) / static_cast<float>(bars);
                    float cy = (wp0.y + wp1.y) * 0.5f;
                    for (int b = 0; b < bars; b++) {
                        float phase = static_cast<float>(b) * 0.65f +
                                      (playing ? static_cast<float>(now_ms - s_cry_anim_ms) * 0.025f : 0.0f);
                        float amp = playing ? (0.25f + 0.70f * std::fabs(std::sin(phase))) : 0.14f;
                        float bh = (wave_h - 16.0f * k) * amp;
                        float x0 = wp0.x + 9.0f * k + static_cast<float>(b) * bw + 1.5f * k;
                        float x1 = x0 + std::max(2.5f, bw - 3.0f * k);
                        bdl->AddRectFilled(ImVec2(x0, cy - bh * 0.5f), ImVec2(x1, cy + bh * 0.5f),
                                           playing ? eidos_u32(0xE61E3Cu, 240) : eidos_u32(0x780E20u, 170),
                                           1.5f);
                    }
                    ImGui::Dummy(ImVec2(1.0f, 4.0f * k));
                    if (draw_dex_chip_btn("PLAY CRY##dex_cry_btn", "PLAY CRY", font_md,
                                          0xE61E3Cu, playing, k, body_w) &&
                        !s_dex_entry_scroll.suppress_click) {
                        s_cry_anim_ms = now_ms;
                        host_dex_request_submit_ex(0, 1, s_dex_shiny ? 1 : 0,
                                                   dex_det->species, dex_det->form, now_ms);
                    }
                } else if (s_dex_entry_tab == 3) {
                    /* FORM & SHINY */
                    ImGui::Dummy(ImVec2(body_w, font_md + 2.0f * k));
                    dex_draw_text_sz(bdl, ImGui::GetItemRectMin(), font_md, 0xFFFFFFu, 0x393939, "SPRITE VARIANT");
                    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                    if (draw_dex_chip_btn("NORMAL##dex_nrm", "NORMAL", font_md, 0xE61E3Cu, !s_dex_shiny, k) &&
                        !s_dex_entry_scroll.suppress_click) {
                        s_dex_shiny = false;
                        host_dex_request_submit_ex(0, 0, 0, dex_det->species, dex_det->form, now_ms);
                    }
                    ImGui::SameLine(0.0f, 6.0f * k);
                    if (draw_dex_chip_btn("SHINY##dex_sh2", "SHINY *", font_md, 0xFFBD29u, s_dex_shiny, k) &&
                        !s_dex_entry_scroll.suppress_click) {
                        s_dex_shiny = true;
                        host_dex_request_submit_ex(0, 0, 1, dex_det->species, dex_det->form, now_ms);
                    }

                    ImGui::Dummy(ImVec2(1.0f, 5.0f * k));
                    char fhdr[32];
                    std::snprintf(fhdr, sizeof(fhdr), "FORMS (%u)", (unsigned)dex_det->form_count);
                    ImGui::Dummy(ImVec2(body_w, font_md + 2.0f * k));
                    dex_draw_text_sz(bdl, ImGui::GetItemRectMin(), font_md, 0xEE527Bu, 0x393939, fhdr);
                    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                    if (dex_det->form_count <= 1u) {
                        ImGui::Dummy(ImVec2(body_w, font_md + 2.0f * k));
                        dex_draw_text_sz(bdl, ImGui::GetItemRectMin(), font_md, 0x9C9C9Cu, 0x393939,
                                         "Only one form for this species.");
                    } else {
                        for (uint8_t f = 0u; f < dex_det->form_count; f++) {
                            if (f > 0u && (f % 3u) != 0u) {
                                ImGui::SameLine(0.0f, 5.0f * k);
                            }
                            char fid[24], fl[24];
                            std::snprintf(fid, sizeof(fid), "##df_%u", (unsigned)f);
                            std::snprintf(fl, sizeof(fl), "Form %u", (unsigned)f + 1u);
                            if (draw_dex_chip_btn(fid, fl, font_md, 0x94EE18u, dex_det->form == f, k) &&
                                !s_dex_entry_scroll.suppress_click) {
                                s_selected_form = f;
                                host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0,
                                                           dex_det->species, f, now_ms);
                            }
                        }
                    }
                } else if (s_dex_entry_tab == 4) {
                    /* STATS & EVOLUTION */
                    static const char *const k_stat_names[6] = {
                        "HP", "Atk", "Def", "SpA", "SpD", "Spe"
                    };
                    char bst_buf[24];
                    std::snprintf(bst_buf, sizeof(bst_buf), "BST %u", (unsigned)dex_det->bst);
                    ImGui::Dummy(ImVec2(body_w, font_md + 3.0f * k));
                    ImVec2 hdr_p0 = ImGui::GetItemRectMin();
                    ImVec2 hdr_p1 = ImGui::GetItemRectMax();
                    dex_draw_text_sz(bdl, hdr_p0, font_md, 0xFFFFFFu, 0x393939, "BASE STATS");
                    float bst_w = dex_calc_text_sz(font_md, bst_buf).x;
                    dex_draw_text_sz(bdl, ImVec2(hdr_p1.x - bst_w, hdr_p0.y), font_md, 0x00D5C5u, 0x393939, bst_buf);

                    float lbl_w = dex_calc_text_sz(font_md, "SpA  255").x + 10.0f * k;
                    float bar_w = std::max(60.0f, body_w - lbl_w);
                    float bar_h = 10.5f * k;
                    for (int s = 0; s < 6; s++) {
                        uint8_t val = dex_det->base_stats[s];
                        float frac = std::clamp(static_cast<float>(val) / 180.0f, 0.0f, 1.0f);
                        char sbuf[16];
                        std::snprintf(sbuf, sizeof(sbuf), "%-3s %3u", k_stat_names[s], (unsigned)val);
                        ImGui::Dummy(ImVec2(lbl_w, bar_h));
                        ImVec2 lp0 = ImGui::GetItemRectMin();
                        dex_draw_text_sz(bdl, ImVec2(lp0.x, lp0.y + (bar_h - font_md) * 0.5f),
                                         font_md, 0xD5D5D5u, 0x393939, sbuf);
                        ImGui::SameLine(0.0f, 0.0f);
                        uint32_t col_rgb = val >= 110u
                                               ? 0x62FF62u
                                               : (val >= 75u
                                                      ? 0x00D5C5u
                                                      : (val >= 50u ? 0xFFDE31u : 0xFF5231u));
                        eidos_bar(frac, bar_w, bar_h, col_rgb, "");
                    }

                    ImGui::Dummy(ImVec2(1.0f, 3.5f * k));
                    ImVec2 sep_p = ImGui::GetCursorScreenPos();
                    bdl->AddRectFilled(sep_p, ImVec2(sep_p.x + body_w, sep_p.y + std::max(1.0f, 0.9f * k)),
                                       eidos_u32(0x3C0812u, 255));
                    ImGui::Dummy(ImVec2(1.0f, 3.5f * k));

                    ImGui::Dummy(ImVec2(body_w, font_md + 2.0f * k));
                    dex_draw_text_sz(bdl, ImGui::GetItemRectMin(), font_md, 0xEE527Bu, 0x393939, "EVOLUTION");
                    ImGui::Dummy(ImVec2(1.0f, 2.0f * k));
                    if (dex_det->pre_evo_count == 0u && dex_det->evo_count == 0u) {
                        ImGui::Dummy(ImVec2(body_w, font_md + 2.0f * k));
                        dex_draw_text_sz(bdl, ImGui::GetItemRectMin(), font_md, 0x9C9C9Cu, 0x393939, "Does not evolve.");
                    } else {
                        bool tfix = dex_det->trade_evo_fix_active != 0u;
                        for (int i = 0; i < (int)dex_det->pre_evo_count; i++) {
                            const PokebwDexEvo &e = dex_det->pre_evos[i];
                            char desc[64], lbl_e[80], bid[32];
                            format_dex_evo_desc(e, tfix, desc, sizeof(desc));
                            std::snprintf(lbl_e, sizeof(lbl_e), "From (%s):", desc);
                            float lw_e = dex_calc_text_sz(font_sm, lbl_e).x + 6.0f * k;
                            ImGui::Dummy(ImVec2(lw_e, font_md + 6.5f * k));
                            ImVec2 ep0 = ImGui::GetItemRectMin();
                            dex_draw_text_sz(bdl, ImVec2(ep0.x, ep0.y + 3.0f * k), font_sm, 0x9C9C9Cu, 0x393939, lbl_e);
                            ImGui::SameLine(0.0f, 2.0f * k);
                            std::snprintf(bid, sizeof(bid), "##pre_%d", i);
                            if (draw_dex_chip_btn(bid, e.target_name, font_md, 0xE61E3Cu, false, k) &&
                                !s_dex_entry_scroll.suppress_click) {
                                s_selected_species = e.target_species;
                                s_selected_form = 0u;
                                host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0, e.target_species, 0u, now_ms);
                            }
                        }
                        for (int i = 0; i < (int)dex_det->evo_count; i++) {
                            const PokebwDexEvo &e = dex_det->evos[i];
                            char desc[64], lbl_e[80], bid[32];
                            format_dex_evo_desc(e, tfix, desc, sizeof(desc));
                            std::snprintf(lbl_e, sizeof(lbl_e), "%s ->", desc);
                            float lw_e = dex_calc_text_sz(font_sm, lbl_e).x + 6.0f * k;
                            ImGui::Dummy(ImVec2(lw_e, font_md + 6.5f * k));
                            ImVec2 ep0 = ImGui::GetItemRectMin();
                            dex_draw_text_sz(bdl, ImVec2(ep0.x, ep0.y + 3.0f * k), font_sm, 0x9C9C9Cu, 0x393939, lbl_e);
                            ImGui::SameLine(0.0f, 2.0f * k);
                            std::snprintf(bid, sizeof(bid), "##evo_%d", i);
                            if (draw_dex_chip_btn(bid, e.target_name, font_md, 0xE61E3Cu, false, k) &&
                                !s_dex_entry_scroll.suppress_click) {
                                s_selected_species = e.target_species;
                                s_selected_form = 0u;
                                host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0, e.target_species, 0u, now_ms);
                            }
                        }
                    }
                } else {
                    /* MOVES */
                    char l0[24], l1[24], l2[24], l3[24];
                    std::snprintf(l0, sizeof(l0), "LVL (%u)", (unsigned)dex_det->lvl_count);
                    std::snprintf(l1, sizeof(l1), "TM/HM (%u)", (unsigned)dex_det->tm_count);
                    std::snprintf(l2, sizeof(l2), "EGG (%u)", (unsigned)dex_det->egg_count);
                    std::snprintf(l3, sizeof(l3), "TUTOR (%u)", (unsigned)dex_det->tutor_count);
                    const char *const m_labels[4] = { l0, l1, l2, l3 };
                    draw_dex_tab_bar("##dex_move_tabs", m_labels, 4, s_dex_move_tab,
                                     k, 0x203414u, 0x94EE18u, body_w, false);
                    ImGui::Dummy(ImVec2(1.0f, 3.0f * k));
                    if (s_dex_move_tab == 0) {
                        draw_dex_move_table("##tbl_lvl", dex_det->lvl_moves, (int)dex_det->lvl_count, 0, body_w, k);
                    } else if (s_dex_move_tab == 1) {
                        draw_dex_move_table("##tbl_tm", dex_det->tm_moves, (int)dex_det->tm_count, 1, body_w, k);
                    } else if (s_dex_move_tab == 2) {
                        draw_dex_move_table("##tbl_egg", dex_det->egg_moves, (int)dex_det->egg_count, 2, body_w, k);
                    } else {
                        draw_dex_move_table("##tbl_tut", dex_det->tutor_moves, (int)dex_det->tutor_count, 2, body_w, k);
                    }
                }
                touch_drag_scroll_end(s_dex_entry_scroll, k);
            }
            ImGui::EndChild();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    (void)dex_idx;
}

int build_filtered_dex_list(const PokebwDexIndex *dex_idx, const char *s_dex_search,
                            int s_dex_region_mode, int s_dex_sort_az, int s_dex_letter,
                            int s_dex_owned_filter, uint16_t out_filtered[POKEBW_DEX_MAX_SPECIES])
{
    if (dex_idx == nullptr || dex_idx->valid == 0u) {
        return 0;
    }

    int fcount = 0;
    int num_query = 0;
    bool is_num_query = true;
    for (const char *p = s_dex_search; *p != '\0'; p++) {
        if (*p == '#') {
            continue;
        }
        if (!std::isdigit(static_cast<unsigned char>(*p))) {
            is_num_query = false;
            break;
        }
        num_query = num_query * 10 + (*p - '0');
    }
    if (s_dex_search[0] == '\0' || num_query <= 0) {
        is_num_query = false;
    }

    for (int sp = 1; sp <= (int)dex_idx->count && sp <= POKEBW_DEX_MAX_SPECIES; sp++) {
        if (s_dex_region_mode == 1 && dex_idx->unova_no[sp] == 0xFFFFu) {
            continue;
        }
        const char *nm = dex_idx->names[sp];
        uint8_t ds = dex_idx->dex_state[sp];
        if (s_dex_owned_filter == 1 && ds < 1u) {
            continue;
        }
        if (s_dex_owned_filter == 2 && ds < 2u) {
            continue;
        }
        if (s_dex_letter > 0 && nm[0] != '\0') {
            char want = static_cast<char>('A' + (s_dex_letter - 1));
            char got = static_cast<char>(std::toupper(static_cast<unsigned char>(nm[0])));
            if (got != want) {
                continue;
            }
        }
        if (s_dex_search[0] != '\0') {
            if (is_num_query) {
                uint16_t cmp_no = (s_dex_region_mode == 1) ? dex_idx->unova_no[sp] : static_cast<uint16_t>(sp);
                if (cmp_no != static_cast<uint16_t>(num_query)) {
                    continue;
                }
            } else if (!dex_icontains(nm, s_dex_search)) {
                continue;
            }
        }
        out_filtered[fcount++] = static_cast<uint16_t>(sp);
    }

    if (fcount > 1) {
        if (s_dex_sort_az != 0) {
            std::sort(out_filtered, out_filtered + fcount, [dex_idx](uint16_t a, uint16_t b) {
                int c = dex_icmp(dex_idx->names[a], dex_idx->names[b]);
                return c != 0 ? (c < 0) : (a < b);
            });
        } else if (s_dex_region_mode == 1) {
            std::sort(out_filtered, out_filtered + fcount, [dex_idx](uint16_t a, uint16_t b) {
                uint16_t ua = dex_idx->unova_no[a];
                uint16_t ub = dex_idx->unova_no[b];
                return ua != ub ? (ua < ub) : (a < b);
            });
        }
    }
    return fcount;
}

void draw_companion_dex_tab(const PokebwGearSnapshot *gear)
{
    static bool s_dex_auto_req = false;
    static char s_dex_search[40] = "";
    static int s_dex_region_mode = 1; /* 1 = Unova, 0 = National */
    static int s_dex_sort_az = 0;     /* 0 = Dex #, 1 = A-Z */
    static int s_dex_letter = 0;      /* 0 = All, 1..26 = A..Z */
    static int s_dex_owned_filter = 0;/* 0 = All, 1 = Seen+, 2 = Owned */
    static uint16_t s_selected_species = 0u;
    static uint8_t s_selected_form = 0u;
    static bool s_dex_shiny = false;
    static int s_dex_view_mode = 0;   /* 0 = List Screen, 1 = Entry Screen */
    static int s_dex_entry_tab = 0;   /* 0=INFO, 1=AREA, 2=CRY, 3=FORM, 4=STATS, 5=MOVES */
    static int s_dex_move_tab = 0;
    static bool s_dex_show_search = false;
    static bool s_dex_show_party = false;
    static uint64_t s_cry_anim_ms = 0ull;
    static uint16_t s_filtered[POKEBW_DEX_MAX_SPECIES];
    static TouchDragScrollState s_dex_list_scroll;

    const PokebwDexIndex *dex_idx = host_dex_index_get();
    if (gear->valid == 0u) {
        s_dex_auto_req = false;
        eidos_section_header("POKEDEX", "OFFLINE", nullptr, 0xE61E3Cu, active_eidos_style());
        ImGui::TextDisabled("Enter the overworld to open Pokedex Lookup.");
        return;
    }

    int et = active_eidos_style();
    bool wide = is_wide_companion_layout();
    uint64_t now_ms = SDL_GetTicks();
    uint16_t default_sp = (gear->party_count > 0u && gear->party[0].species >= 1u &&
                           gear->party[0].species <= POKEBW_DEX_MAX_SPECIES)
                              ? gear->party[0].species
                              : 495u;
    if (s_selected_species == 0u) {
        s_selected_species = default_sp;
        if (dex_idx->valid != 0u && s_dex_region_mode == 1 &&
            dex_idx->unova_no[s_selected_species] == 0xFFFFu) {
            s_dex_region_mode = 0;
        }
    }

    PokebwDexDetail dex_det_copy = {};
    bool have_det = false;
    sync_dex_textures(&dex_det_copy, &have_det);

    if ((dex_idx->valid == 0u || !have_det) && !s_dex_auto_req) {
        s_dex_auto_req = true;
        host_dex_request_submit_ex(1, 0, s_dex_shiny ? 1 : 0, s_selected_species, s_selected_form, now_ms);
    }

    int fcount = build_filtered_dex_list(dex_idx, s_dex_search, s_dex_region_mode, s_dex_sort_az,
                                         s_dex_letter, s_dex_owned_filter, s_filtered);
    float outer_w = std::max(160.0f, ImGui::GetContentRegionAvail().x);
    float outer_h = std::max(260.0f, ImGui::GetContentRegionAvail().y - 2.0f);

    /* Exact Kosmos Double-Crimson Modal (#0C0C0E fill, #000 ink + #780E20 outer + #3C0812 inner) */
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    if (ImGui::BeginChild("##dex_kosmos_shell", ImVec2(outer_w, outer_h),
                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        float inset_est = std::clamp(ws.x / 548.0f, 0.85f, 4.20f) * 5.0f;
        float k = dex_unit_from_w(std::max(120.0f, ws.x - inset_est * 2.0f), wide);
        float inset = 5.0f * k;
        float inner_w = std::max(120.0f, ws.x - inset * 2.0f);
        float hdr_h = 22.0f * k;
        float footer_h = 18.0f * k;
        float footer_top_rel = ws.y - inset - footer_h;

        draw_dex_panel_frame(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                             9.0f * k, 0x0C0C0Eu, 0x780E20u, k, true);
        draw_chamfer_poly(dl, ImVec2(wp.x + 2.4f * k, wp.y + 2.4f * k),
                          ImVec2(wp.x + ws.x - 2.4f * k, wp.y + ws.y - 2.4f * k),
                          8.0f * k, 0, eidos_u32(0x3C0812u, 255), std::max(1.0f, 0.85f * k));

        /* Full-width Bottom Hint Bar inside modal (#181818 + 1px #780E20 top rule) */
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + ws.y - inset),
                          eidos_u32(0x181818u, 244));
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + footer_top_rel + std::max(1.2f, k)),
                          eidos_u32(0x780E20u, 255));

        if (s_dex_view_mode == 1) {
            /* -------------------- SCREEN 1: INDIVIDUAL ENTRY -------------------- */
            char right_no[32];
            uint16_t disp_no = (s_dex_region_mode == 1 && dex_idx->valid &&
                                s_selected_species <= POKEBW_DEX_MAX_SPECIES &&
                                dex_idx->unova_no[s_selected_species] != 0xFFFFu)
                                   ? dex_idx->unova_no[s_selected_species]
                                   : s_selected_species;
            std::snprintf(right_no, sizeof(right_no), "No. %03u", (unsigned)disp_no);
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "POKEDEX", "ENTRY", right_no, k);

            ImGui::SetCursorPos(ImVec2(inset, inset + hdr_h + 4.0f * k));
            if (host_dex_status()[0] != '\0') {
                ImGui::Dummy(ImVec2(inner_w, 12.0f * k));
                dex_draw_text_sz(dl, ImGui::GetItemRectMin(), 10.2f * k, 0xFFBD29u, 0x393939, host_dex_status());
                ImGui::SetCursorPosX(inset);
            }

            float pane_y = ImGui::GetCursorPosY();
            float pane_h = std::max(120.0f, footer_top_rel - pane_y - 4.0f * k);
            float gap = 6.0f * k;
            bool unused_open = false;

            if (wide) {
                float left_w = std::floor((inner_w - gap) * 0.40f);
                float right_w = inner_w - gap - left_w;
                ImGui::SetCursorPos(ImVec2(inset, pane_y));
                draw_dex_species_showcase(&dex_det_copy, dex_idx, s_selected_species,
                                          s_dex_region_mode == 1, true, false, left_w, pane_h,
                                          k, now_ms, s_dex_shiny, s_selected_form, et, unused_open);
                ImGui::SetCursorPos(ImVec2(inset + left_w + gap, pane_y));
                draw_dex_detail_pane(&dex_det_copy, dex_idx, s_selected_species, s_selected_form,
                                     s_dex_shiny, s_dex_entry_tab, s_dex_move_tab,
                                     s_cry_anim_ms, gear->season, right_w, pane_h, k, now_ms, et);
            } else {
                float show_h = 84.0f * k;
                ImGui::SetCursorPos(ImVec2(inset, pane_y));
                draw_dex_species_showcase(&dex_det_copy, dex_idx, s_selected_species,
                                          s_dex_region_mode == 1, true, true, inner_w, show_h,
                                          k, now_ms, s_dex_shiny, s_selected_form, et, unused_open);
                float ent_y = ImGui::GetCursorPosY() + 3.0f * k;
                float ent_h = std::max(110.0f, footer_top_rel - ent_y - 4.0f * k);
                ImGui::SetCursorPos(ImVec2(inset, ent_y));
                draw_dex_detail_pane(&dex_det_copy, dex_idx, s_selected_species, s_selected_form,
                                     s_dex_shiny, s_dex_entry_tab, s_dex_move_tab,
                                     s_cry_anim_ms, gear->season, inner_w, ent_h, k, now_ms, et);
            }

            /* Entry Footer Hint Strip */
            ImGui::SetCursorPos(ImVec2(inset + 5.0f * k, footer_top_rel + (footer_h - 13.5f * k) * 0.5f));
            if (draw_dex_footer_btn("B", "List", false, true, k)) {
                s_dex_view_mode = 0;
            }
            int cur_idx = -1;
            for (int i = 0; i < fcount; i++) {
                if (s_filtered[i] == s_selected_species) {
                    cur_idx = i;
                    break;
                }
            }
            ImGui::SameLine(0.0f, 7.0f * k);
            if (draw_dex_footer_btn("^", "Previous", false, fcount > 1, k)) {
                int next_i = (cur_idx >= 0) ? ((cur_idx - 1 + fcount) % fcount) : 0;
                s_selected_species = s_filtered[next_i];
                s_selected_form = 0u;
                host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0, s_selected_species, 0u, now_ms);
            }
            ImGui::SameLine(0.0f, 7.0f * k);
            if (draw_dex_footer_btn("v", "Next", false, fcount > 1, k)) {
                int next_i = (cur_idx >= 0) ? ((cur_idx + 1) % fcount) : 0;
                s_selected_species = s_filtered[next_i];
                s_selected_form = 0u;
                host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0, s_selected_species, 0u, now_ms);
            }
            ImGui::SameLine(0.0f, 7.0f * k);
            if (draw_dex_footer_btn("<>", "Page", false, true, k)) {
                s_dex_entry_tab = (s_dex_entry_tab + 1) % 6;
                if (s_dex_entry_tab == 2) {
                    s_cry_anim_ms = now_ms;
                    host_dex_request_submit_ex(0, 1, s_dex_shiny ? 1 : 0,
                                               s_selected_species, s_selected_form, now_ms);
                }
            }
            ImGui::SameLine(0.0f, 7.0f * k);
            if (draw_dex_footer_btn("SEL", s_dex_region_mode == 1 ? "National" : "Unova",
                                    false, true, k)) {
                s_dex_region_mode = 1 - s_dex_region_mode;
            }
        } else {
            /* -------------------- SCREEN 0: POKEDEX LIST -------------------- */
            char counts_hdr[40];
            if (dex_idx->valid != 0u) {
                unsigned sn = s_dex_region_mode == 1 ? (unsigned)dex_idx->unova_seen_count : (unsigned)dex_idx->seen_count;
                unsigned ow = s_dex_region_mode == 1 ? (unsigned)dex_idx->unova_caught_count : (unsigned)dex_idx->caught_count;
                std::snprintf(counts_hdr, sizeof(counts_hdr), "SEEN %u  OWN %u", sn, ow);
            } else {
                std::snprintf(counts_hdr, sizeof(counts_hdr), "LOADING...");
            }
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "POKEDEX", s_dex_region_mode == 1 ? "UNOVA" : "NATIONAL",
                                  counts_hdr, k);

            ImGui::SetCursorPos(ImVec2(inset, inset + hdr_h + 4.0f * k));

            if (s_dex_show_party && gear->party_count > 0u) {
                float p_fsz = 10.2f * k;
                bool first_p = true;
                for (int p = 0; p < (int)gear->party_count && p < POKEBW_GEAR_MAX_PARTY; p++) {
                    const PokebwGearMon &pm = gear->party[p];
                    if (pm.is_egg || pm.species == 0u || pm.species > POKEBW_DEX_MAX_SPECIES) {
                        continue;
                    }
                    if (!first_p) {
                        ImGui::SameLine(0.0f, 4.0f * k);
                    }
                    first_p = false;
                    char pid[24];
                    std::snprintf(pid, sizeof(pid), "##dp_%d", p);
                    const char *pnm = pm.species_name[0] != '\0' ? pm.species_name : pm.name;
                    if (draw_dex_chip_btn(pid, pnm, p_fsz, 0xE61E3Cu,
                                          s_selected_species == pm.species, k)) {
                        s_selected_species = pm.species;
                        s_selected_form = 0u;
                        if (dex_idx->valid != 0u && s_dex_region_mode == 1 &&
                            dex_idx->unova_no[pm.species] == 0xFFFFu) {
                            s_dex_region_mode = 0;
                        }
                        s_dex_view_mode = 1;
                        host_dex_request_submit_ex(dex_idx->valid == 0u ? 1 : 0, 0,
                                                   s_dex_shiny ? 1 : 0, s_selected_species, 0u, now_ms);
                    }
                }
                ImGui::SetCursorPosX(inset);
            }

            if (s_dex_show_search) {
                static const char *const k_letter_items =
                    "All\0A\0B\0C\0D\0E\0F\0G\0H\0I\0J\0K\0L\0M\0N\0O\0P\0Q\0R\0S\0T\0U\0V\0W\0X\0Y\0Z\0";
                static const char *const k_owned_items = "All\0Seen+\0Owned\0";
                ImGui::SetNextItemWidth(std::min(220.0f, inner_w * 0.45f));
                if (ImGui::InputTextWithHint("##dex_search", "Name or # (e.g. Snivy, 495)",
                                             s_dex_search, sizeof(s_dex_search))) {
                    if (s_dex_region_mode == 1 && dex_idx->valid != 0u && s_dex_search[0] != '\0') {
                        int nq = 0;
                        bool is_n = true;
                        for (const char *p = s_dex_search; *p != '\0'; p++) {
                            if (*p == '#') continue;
                            if (!std::isdigit(static_cast<unsigned char>(*p))) { is_n = false; break; }
                            nq = nq * 10 + (*p - '0');
                        }
                        if (is_n && nq >= 1 && nq <= POKEBW_DEX_MAX_SPECIES &&
                            dex_idx->unova_no[nq] == 0xFFFFu) {
                            s_dex_region_mode = 0;
                        }
                    }
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(60.0f * k);
                ImGui::Combo("##let", &s_dex_letter, k_letter_items);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(76.0f * k);
                ImGui::Combo("##own", &s_dex_owned_filter, k_owned_items);
                fcount = build_filtered_dex_list(dex_idx, s_dex_search, s_dex_region_mode, s_dex_sort_az,
                                                 s_dex_letter, s_dex_owned_filter, s_filtered);
                ImGui::SetCursorPosX(inset);
            }

            if (host_dex_status()[0] != '\0') {
                ImGui::Dummy(ImVec2(inner_w, 12.0f * k));
                dex_draw_text_sz(dl, ImGui::GetItemRectMin(), 10.2f * k, 0xFFBD29u, 0x393939, host_dex_status());
                ImGui::SetCursorPosX(inset);
            }

            float pane_y = ImGui::GetCursorPosY();
            float pane_h = std::max(120.0f, footer_top_rel - pane_y - 4.0f * k);
            float gap = 6.0f * k;
            float row_h = 33.0f * k;

            if (wide) {
                /* 55% Left Species List + Crimson Scrollbar | 45% Right Showcase */
                float left_w = std::floor((inner_w - gap) * 0.55f);
                float right_w = inner_w - gap - left_w;

                ImGui::SetCursorPos(ImVec2(inset, pane_y));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * k, 2.0f * k));
                if (ImGui::BeginChild("##dex_list", ImVec2(left_w, pane_h),
                                      ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
                    touch_drag_scroll_begin(s_dex_list_scroll, k);
                    if (dex_idx->valid != 0u && fcount > 0) {
                        float row_w = std::max(100.0f, ImGui::GetContentRegionAvail().x);
                        ImGuiListClipper clipper;
                        clipper.Begin(fcount, row_h + ImGui::GetStyle().ItemSpacing.y);
                        while (clipper.Step()) {
                            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                                uint16_t sp = s_filtered[i];
                                bool clicked = false;
                                draw_dex_list_row(dex_idx, sp, s_dex_region_mode == 1,
                                                  sp == s_selected_species, row_w, row_h, k, clicked);
                                if (clicked && !s_dex_list_scroll.suppress_click) {
                                    if (sp == s_selected_species) {
                                        s_dex_view_mode = 1;
                                    } else {
                                        s_selected_species = sp;
                                        s_selected_form = 0u;
                                        host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0, sp, 0u, now_ms);
                                    }
                                }
                            }
                        }
                    } else {
                        ImGui::Dummy(ImVec2(left_w - 8.0f * k, 14.0f * k));
                        dex_draw_text_sz(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), 11.4f * k,
                                         0x9C9C9Cu, 0x393939,
                                         dex_idx->valid == 0u ? "Loading ROM Pokedex..." : "No matching species.");
                    }
                    touch_drag_scroll_end(s_dex_list_scroll, k);
                }
                ImGui::EndChild();
                ImGui::PopStyleVar(2);

                ImGui::SetCursorPos(ImVec2(inset + left_w + gap, pane_y));
                bool open_entry = false;
                draw_dex_species_showcase(&dex_det_copy, dex_idx, s_selected_species,
                                          s_dex_region_mode == 1, false, false, right_w, pane_h,
                                          k, now_ms, s_dex_shiny, s_selected_form, et, open_entry);
                if (open_entry) {
                    s_dex_view_mode = 1;
                }
            } else {
                ImGui::SetCursorPos(ImVec2(inset, pane_y));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * k, 2.0f * k));
                if (ImGui::BeginChild("##dex_list", ImVec2(inner_w, pane_h),
                                      ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
                    touch_drag_scroll_begin(s_dex_list_scroll, k);
                    if (dex_idx->valid != 0u && fcount > 0) {
                        float row_w = std::max(100.0f, ImGui::GetContentRegionAvail().x);
                        ImGuiListClipper clipper;
                        clipper.Begin(fcount, row_h + ImGui::GetStyle().ItemSpacing.y);
                        while (clipper.Step()) {
                            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                                uint16_t sp = s_filtered[i];
                                bool clicked = false;
                                draw_dex_list_row(dex_idx, sp, s_dex_region_mode == 1,
                                                  sp == s_selected_species, row_w, row_h, k, clicked);
                                if (clicked && !s_dex_list_scroll.suppress_click) {
                                    s_selected_species = sp;
                                    s_selected_form = 0u;
                                    s_dex_view_mode = 1;
                                    host_dex_request_submit_ex(0, 0, s_dex_shiny ? 1 : 0, sp, 0u, now_ms);
                                }
                            }
                        }
                    } else {
                        ImGui::Dummy(ImVec2(inner_w - 8.0f * k, 14.0f * k));
                        dex_draw_text_sz(ImGui::GetWindowDrawList(), ImGui::GetItemRectMin(), 11.4f * k,
                                         0x9C9C9Cu, 0x393939,
                                         dex_idx->valid == 0u ? "Loading ROM Pokedex..." : "No matching species.");
                    }
                    touch_drag_scroll_end(s_dex_list_scroll, k);
                }
                ImGui::EndChild();
                ImGui::PopStyleVar(2);
            }

            /* List Footer Hint Strip */
            ImGui::SetCursorPos(ImVec2(inset + 5.0f * k, footer_top_rel + (footer_h - 13.5f * k) * 0.5f));
            bool first_btn = true;
            if (wide) {
                if (draw_dex_footer_btn("A", "Info", false, true, k)) {
                    s_dex_view_mode = 1;
                }
                first_btn = false;
            }
            if (!first_btn) ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("ST", "Search", s_dex_show_search, true, k)) {
                s_dex_show_search = !s_dex_show_search;
            }
            ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("SEL", s_dex_region_mode == 1 ? "National" : "Unova",
                                    false, true, k)) {
                s_dex_region_mode = 1 - s_dex_region_mode;
            }
            ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("X", s_dex_sort_az ? "#No" : "A-Z", s_dex_sort_az != 0, true, k)) {
                s_dex_sort_az = 1 - s_dex_sort_az;
            }
            if (gear->party_count > 0u) {
                ImGui::SameLine(0.0f, 6.0f * k);
                if (draw_dex_footer_btn("Y", "Party", s_dex_show_party, true, k)) {
                    s_dex_show_party = !s_dex_show_party;
                }
            }
            ImGui::SameLine(0.0f, 6.0f * k);
            if (draw_dex_footer_btn("L", "Sync", false, true, k)) {
                host_dex_request_submit_ex(1, 0, s_dex_shiny ? 1 : 0, s_selected_species, s_selected_form, now_ms);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
}

void draw_companion_backups_tab(const PokebwGearSnapshot *gear)
{
    static int g_confirm_restore_slot = 0;
    int active_slot = host_gear_active_save_slot();
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();

    if (pokedex) {
        char slot_s[24];
        std::snprintf(slot_s, sizeof(slot_s), "Slot %d/8", active_slot);
        eidos_section_header("SAVE BACKUPS", nullptr, slot_s, 0x31B4FFu, et);
    } else {
        ImGui::Spacing();
        ImGui::Text("Active eidos Save: Slot %d / 8", active_slot);
    }
    ImGui::TextDisabled("Use Title Screen Continue (< Left / Right >) to switch slots 1-8.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    for (int s = 1; s <= 3; s++) {
        PokebwBackupSlotInfo info;
        host_backup_slot_info(s, &info);
        ImGui::PushID(100 + s);
        if (info.exists) {
            ImGui::Text("Backup %d: %s (%.0f KiB)", s, info.timestamp,
                        static_cast<double>(info.size_bytes) / 1024.0);
        } else {
            ImGui::TextDisabled("Backup %d: Empty", s);
        }
        if (pokedex
                ? eidos_button_ex("Backup", ImVec2(0, 0), 0x31B4FFu, false, true, false, et)
                : ImGui::Button("Backup")) {
            host_backup_slot_save(s);
            g_confirm_restore_slot = 0;
        }
        ImGui::SameLine();
        if (g_confirm_restore_slot == s) {
            bool conf = false;
            if (pokedex) {
                conf = eidos_button_ex("Confirm Restore?", ImVec2(0, 0), 0xDE184Au,
                                       true, info.exists != 0, false, et);
            } else {
                if (!info.exists) ImGui::BeginDisabled();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.20f, 0.20f, 1.0f));
                conf = ImGui::Button("Confirm Restore?");
                ImGui::PopStyleColor();
                if (!info.exists) ImGui::EndDisabled();
            }
            if (conf) {
                host_backup_slot_restore(s);
                g_confirm_restore_slot = 0;
            }
        } else {
            bool rest = false;
            if (pokedex) {
                rest = eidos_button_ex("Restore", ImVec2(0, 0), 0xFFBD29u,
                                       false, info.exists != 0, false, et);
            } else {
                if (!info.exists) ImGui::BeginDisabled();
                rest = ImGui::Button("Restore");
                if (!info.exists) ImGui::EndDisabled();
            }
            if (rest) {
                g_confirm_restore_slot = s;
            }
        }
        ImGui::PopID();
        if (s < 3) {
            ImGui::Spacing();
        }
    }
    if (host_backup_status()[0] != '\0') {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", host_backup_status());
    }

    if (gear->valid != 0u && gear->ow_sprites_total > 0u) {
        unsigned synth = (gear->ow_sprites_total >= gear->ow_sprites_custom)
                             ? (unsigned)(gear->ow_sprites_total - gear->ow_sprites_custom)
                             : 0u;
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextDisabled("Overworld Sprite Archive: %u ready (%u custom .bwsp, %u ROM synth)",
                            (unsigned)gear->ow_sprites_total,
                            (unsigned)gear->ow_sprites_custom,
                            synth);
    }
}

void draw_companion_tabs(const PokebwGearSnapshot *gear)
{
    if (is_pokedex_eidos_mode()) {
        static int s_comp_tab = 0;
        static const char *const k_labels[8] = {
            "Party", "HM/TM", "Radar", "Map", "Dex", "Day Care", "Sort", "Backups"
        };
        static const uint32_t k_accents[8] = {
            0x08B4FFu, 0x00D5C5u, 0x94EE18u, 0x39FFBDu,
            0x94EE18u, 0xFFBD29u, 0xEE527Bu, 0x31B4FFu
        };
        eidos_tab_strip("##pokebw_companion_strip", k_labels, k_accents, 8, s_comp_tab,
                        active_eidos_style());
        switch (s_comp_tab) {
        case 0: draw_companion_party_tab(gear); break;
        case 1: draw_companion_hmtm_tab(gear); break;
        case 2: draw_companion_radar_tab(gear); break;
        case 3: draw_companion_map_tab(gear); break;
        case 4: draw_companion_dex_tab(gear); break;
        case 5: draw_companion_daycare_tab(gear); break;
        case 6: draw_companion_sort_tab(gear); break;
        case 7: draw_companion_backups_tab(gear); break;
        default: break;
        }
        return;
    }

    if (ImGui::BeginTabBar("##pokebw_companion_tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        if (ImGui::BeginTabItem("Party")) {
            draw_companion_party_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("HM/TM")) {
            draw_companion_hmtm_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Radar")) {
            draw_companion_radar_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Map")) {
            draw_companion_map_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Dex")) {
            draw_companion_dex_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Day Care")) {
            draw_companion_daycare_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Sort")) {
            draw_companion_sort_tab(gear);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Backups")) {
            draw_companion_backups_tab(gear);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

void draw_settings_controls_tab(PokebwSettings *cfg)
{
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();
    if (pokedex) {
        eidos_section_header("TOUCH & HUD CONTROLS", nullptr, nullptr, 0x00D5C5u, et);
    } else {
        ImGui::Spacing();
    }
    {
        int prev_touch_vis = cfg->touch_visible;
        setting_checkbox("Show On-Screen Controls", nullptr, &cfg->touch_visible);
        if (cfg->touch_visible != prev_touch_vis) {
            host_touch_sync_visible(cfg->touch_visible);
        }
    }
    if (ImGui::SliderInt("Opacity (%)", &cfg->touch_opacity, 15, 100)) {
        host_settings_save();
    }
    if (ImGui::SliderInt("Button Scale (%)", &cfg->touch_scale, 70, 140)) {
        host_settings_save();
    }
    ImGui::Separator();
    setting_checkbox("Show FPS Counter", nullptr, &cfg->show_fps);
    setting_checkbox("Show Top-Left PiP HUD",
                     "Hideable top-left PiP window cycling Route Tracker, Live Mini-Map, and Day Care Tracker.",
                     &cfg->pip_enabled);
    ImGui::Indent();
    if (cfg->pip_enabled == 0) {
        ImGui::BeginDisabled();
    }
    if (ImGui::SliderInt("PiP Window Size (%)", &cfg->pip_scale, 60, 180)) {
        host_settings_save();
    }
    help_marker("Scale the expanded top-left PiP HUD between 60% and 180%.");
    if (cfg->pip_enabled == 0) {
        ImGui::EndDisabled();
    }
    ImGui::Unindent();
    ImGui::Spacing();
    if (pokedex
            ? eidos_button_ex("Reset Controls", ImVec2(0, 0), 0xFFBD29u, false, true, false, et)
            : ImGui::Button("Reset Controls")) {
        host_settings_reset_controls();
        host_touch_sync_visible(cfg->touch_visible);
    }
}

void draw_settings_display_tab(PokebwSettings *cfg)
{
    static const char *const k_ui_themes[] = { "Gen 1 Pokedex", "Classic Slate" };
    static const char *const k_map_styles[] = { "In-Game 3D Map", "Classic Tactical" };
    static const char *const k_layouts[] = { "Stacked", "Side-by-Side", "One Screen" };
    static const char *const k_themes[] = { "Kosmos", "Plasma", "Harmonia" };
    static const char *const k_resolutions[] = { "Auto", "1x", "2x", "3x", "4x", "5x", "6x" };
    static const char *const k_backdrops[] = { "Real Map", "Original" };
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();

    if (pokedex) {
        eidos_section_header("DISPLAY & AUDIO", nullptr, nullptr, 0x08B4FFu, et);
    } else {
        ImGui::Spacing();
    }
    if (ImGui::Combo("Overlay UI Theme", &cfg->ui_theme, k_ui_themes, 2)) {
        host_settings_save();
    }
    help_marker("Switch between the Gen 1 Kanto Pokedex theme (red chassis, Eidos LCD UI, symbol controls) and Classic Slate.");
    if (ImGui::Combo("Mini-Map Style", &cfg->map_visual_style, k_map_styles, 2)) {
        host_settings_save();
        if (cfg->map_visual_style == 0) {
            host_map_request_submit(1, SDL_GetTicks());
        }
    }
    help_marker("In-Game 3D Map renders actual overhead ground, roads, buildings, and trees from your loaded ROM. Classic Tactical uses simplified vector tiles.");
    eidos_combo("Screen Layout",
                "One Screen uses eidos widescreen 3D + redesigned UI; Stacked/Side-by-Side show both DS screens.",
                POKEBW_EIDOS_OPT_LAYOUT, k_layouts, 3);
    int layout = host_eidos_opt_get(POKEBW_EIDOS_OPT_LAYOUT);
    if (layout != 2) {
        eidos_checkbox("Swap Screens", nullptr, POKEBW_EIDOS_OPT_SWAP);
        eidos_slider("Screen Gap (px)", nullptr, POKEBW_EIDOS_OPT_GAP, 0, 64);
    } else {
        eidos_combo("Interface Style",
                    "One-screen interface theme (Kosmos, Plasma, Harmonia).",
                    POKEBW_EIDOS_OPT_UI_THEME, k_themes, 3);
    }
    ImGui::Separator();
    eidos_combo("3D Resolution", nullptr, POKEBW_EIDOS_OPT_RESOLUTION, k_resolutions, 7);
    eidos_checkbox("3D Outlines", "Thin crisp edge outlines on 3D models.", POKEBW_EIDOS_OPT_OUTLINES);
    eidos_combo("Battle Backdrop",
                "Real Map renders battles in the 3D overworld when using One Screen mode.",
                POKEBW_EIDOS_OPT_BATTLE_BACKDROP, k_backdrops, 2);
    eidos_checkbox("Battle Platforms", nullptr, POKEBW_EIDOS_OPT_BATTLE_PLATFORMS);
    eidos_checkbox("Weather Haze", "Apply overworld fog/weather haze to Pokemon and trainers in battle.", POKEBW_EIDOS_OPT_WEATHER_HAZE);
    eidos_checkbox("VSync", nullptr, POKEBW_EIDOS_OPT_VSYNC);
    ImGui::Separator();
    eidos_slider("Master Volume (%)", nullptr, POKEBW_EIDOS_OPT_VOLUME, 0, 100);
}

void draw_settings_gameplay_tab(PokebwSettings *cfg)
{
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();
    if (pokedex) {
        eidos_section_header("GAMEPLAY & SPRITES", nullptr, nullptr, 0x94EE18u, et);
    } else {
        ImGui::Spacing();
        ImGui::TextDisabled("Phase 1 hooks (saved automatically):");
        ImGui::Spacing();
    }
    setting_checkbox("Trade Evolution Fixes",
                     "Evolve trade species at Lv. 36+/37+ or via level-up with held item.",
                     &cfg->trade_evo_fix);
    setting_checkbox("Modern EXP Share (Party-Wide)",
                     "100% EXP to battle participants, 50% EXP to bench.",
                     &cfg->modern_exp_share);
    setting_checkbox("HM Without Teaching",
                     "Use field moves from any compatible party member.",
                     &cfg->hm_freedom);
    ImGui::Indent();
    setting_checkbox("HM Badge Bypass",
                     "Allow field HMs even before obtaining the HM/TM item in your Bag.",
                     &cfg->hm_no_badges, cfg->hm_freedom == 0);
    ImGui::Unindent();
    setting_checkbox("Gotta Catch 'Em All! Mode",
                     "Gen 5 Only: merges Black/White Unova exclusives & fossils, enables Castelia Zorua & Lostlorn Zoroark events, and unlocks Eastern Unova starters + Dragonspiral opposite dragon post-Elite Four.",
                     &cfg->catch_em_all);
    if (ImGui::CollapsingHeader("Unova Events & Mystery Gifts")) {
        const PokebwGearSnapshot *eg = host_gear_get();
        uint32_t st = (eg != nullptr && eg->valid != 0u) ? eg->event_status_mask : 0u;
        bool in_world = (eg != nullptr && eg->valid != 0u);
        bool postgame = (st & POKEBW_EVT_ST_POSTGAME) != 0u;
        bool is_white = (st & POKEBW_EVT_ST_IS_WHITE) != 0u;
        uint64_t now_ms = SDL_GetTicks();

        if (!in_world) {
            ImGui::TextDisabled("Load into the overworld to inject Wonder Cards or unleash roamers.");
        } else if (postgame) {
            ImGui::TextColored(ImVec4(0.35f, 0.92f, 0.48f, 1.0f),
                               "Post-Game Status: Elite Four Cleared (All Events Unlocked)");
        } else {
            ImGui::TextColored(ImVec4(0.98f, 0.78f, 0.28f, 1.0f),
                               "Post-Game Status: Pre-Elite Four (Post-Game Events Locked)");
        }
        ImGui::TextWrapped("Native in-game events (Zorua in Castelia Studio & Zoroark in Lostlorn Forest) activate automatically when Gotta Catch 'Em All! Mode is enabled.");
        ImGui::Spacing();

        bool lib_sent = (st & POKEBW_EVT_ST_LIBERTY_SENT) != 0u;
        const char *lib_lbl = lib_sent ? "Liberty Pass Sent (Victini)" : "Send Liberty Pass (Victini)";
        if (pokedex
                ? eidos_button_ex(lib_lbl, ImVec2(0, 0), 0xF65231u, false, in_world && !lib_sent, false, et)
                : (!in_world || lib_sent ? (ImGui::BeginDisabled(), ImGui::Button(lib_lbl), ImGui::EndDisabled(), false)
                                         : ImGui::Button(lib_lbl))) {
            host_event_request_submit(POKEBW_EVT_LIBERTY_PASS, now_ms);
        }
        help_marker("Available anytime. Pick up from any Pokemon Center Deliveryman, then take the boat from Castelia Liberty Pier to Liberty Garden (Lv. 15 Victini).");

        bool gen_done = (st & (POKEBW_EVT_ST_OPP_GENIE_ACTIVE | POKEBW_EVT_ST_OPP_GENIE_CAUGHT)) != 0u;
        const char *gen_lbl = (st & POKEBW_EVT_ST_OPP_GENIE_CAUGHT)
                                  ? (is_white ? "Tornadus Caught" : "Thundurus Caught")
                                  : ((st & POKEBW_EVT_ST_OPP_GENIE_ACTIVE)
                                         ? (is_white ? "Tornadus Roaming" : "Thundurus Roaming")
                                         : (is_white ? "Unleash Tornadus (Lv. 40 Roamer)"
                                                     : "Unleash Thundurus (Lv. 40 Roamer)"));
        if (pokedex
                ? eidos_button_ex(gen_lbl, ImVec2(0, 0), 0xA890F0u, false, in_world && postgame && !gen_done, false, et)
                : (!in_world || !postgame || gen_done
                       ? (ImGui::BeginDisabled(), ImGui::Button(gen_lbl), ImGui::EndDisabled(), false)
                       : ImGui::Button(gen_lbl))) {
            host_event_request_submit(POKEBW_EVT_OPP_GENIE, now_ms);
        }
        help_marker("Post-Game only. Unleash the opposite version's Lv. 40 storm roamer natively. Catching both unlocks Lv. 70 Landorus at Abundant Shrine.");

        bool kel_sent = (st & POKEBW_EVT_ST_KELDEO_SENT) != 0u;
        bool kel_active = (st & POKEBW_EVT_ST_KELDEO_ACTIVE) != 0u;
        bool kel_caught = (st & POKEBW_EVT_ST_KELDEO_CAUGHT) != 0u;
        bool kel_busy = kel_sent || kel_active || kel_caught;
        const char *kel_lbl = kel_caught
                                  ? "Keldeo (Caught!)"
                                  : (kel_active
                                         ? "Keldeo (Quest Active)"
                                         : (kel_sent ? "Keldeo Wonder Card Sent"
                                                     : "Send Keldeo Wonder Card (Lv. 15)"));
        if (pokedex
                ? eidos_button_ex(kel_lbl, ImVec2(0, 0), 0x6890F0u, false, in_world && postgame && !kel_busy, false, et)
                : (!in_world || !postgame || kel_busy
                       ? (ImGui::BeginDisabled(), ImGui::Button(kel_lbl), ImGui::EndDisabled(), false)
                       : ImGui::Button(kel_lbl))) {
            host_event_request_submit(POKEBW_EVT_KELDEO, now_ms);
        }
        help_marker("Post-Game only. Talk to any Deliveryman for a clue, then bring Cobalion, Terrakion & Virizion to Moor of Icirrus to battle Lv. 15 Keldeo (auto-triggers Secret Sword & stamps SMR2012 legality).");

        bool mel_sent = (st & POKEBW_EVT_ST_MELOETTA_SENT) != 0u;
        bool mel_active = (st & POKEBW_EVT_ST_MELOETTA_ACTIVE) != 0u;
        bool mel_caught = (st & POKEBW_EVT_ST_MELOETTA_CAUGHT) != 0u;
        bool mel_busy = mel_sent || mel_active || mel_caught;
        const char *mel_lbl = mel_caught
                                  ? "Meloetta (Caught!)"
                                  : (mel_active
                                         ? "Meloetta (Quest Active)"
                                         : (mel_sent ? "Meloetta Wonder Card Sent"
                                                     : "Send Meloetta Wonder Card (Lv. 50)"));
        if (pokedex
                ? eidos_button_ex(mel_lbl, ImVec2(0, 0), 0x78C850u, false, in_world && postgame && !mel_busy, false, et)
                : (!in_world || !postgame || mel_busy
                       ? (ImGui::BeginDisabled(), ImGui::Button(mel_lbl), ImGui::EndDisabled(), false)
                       : ImGui::Button(mel_lbl))) {
            host_event_request_submit(POKEBW_EVT_MELOETTA, now_ms);
        }
        help_marker("Post-Game only. Talk to any Deliveryman for a clue, then visit Castelia City Cafe Sonata to battle Lv. 50 Meloetta (auto-triggers Relic Song & stamps SPR2013 legality).");

        bool gen_sent = (st & POKEBW_EVT_ST_GENESECT_SENT) != 0u;
        bool gen_active = (st & POKEBW_EVT_ST_GENESECT_ACTIVE) != 0u;
        bool gen_caught = (st & POKEBW_EVT_ST_GENESECT_CAUGHT) != 0u;
        bool gen_busy = gen_sent || gen_active || gen_caught;
        const char *ge_lbl = gen_caught
                                 ? "Genesect (Caught!)"
                                 : (gen_active
                                        ? "Genesect (Quest Active)"
                                        : (gen_sent ? "Genesect Wonder Card Sent"
                                                    : "Send Genesect Wonder Card (Lv. 15)"));
        if (pokedex
                ? eidos_button_ex(ge_lbl, ImVec2(0, 0), 0xB8B8D0u, false, in_world && postgame && !gen_busy, false, et)
                : (!in_world || !postgame || gen_busy
                       ? (ImGui::BeginDisabled(), ImGui::Button(ge_lbl), ImGui::EndDisabled(), false)
                       : ImGui::Button(ge_lbl))) {
            host_event_request_submit(POKEBW_EVT_GENESECT, now_ms);
        }
        help_marker("Post-Game only. Talk to any Deliveryman for a clue, then visit P2 Laboratory to battle Plasma Scientist Dudley (with Genesect on his team) and claim the dropped Poke Ball (Lv. 15 Plasma Genesect) + all 4 Drives.");

        if (host_event_status()[0] != '\0') {
            ImGui::Spacing();
            ImGui::TextWrapped("%s", host_event_status());
        }
        ImGui::Spacing();
    }
    setting_checkbox("Following Pokemon",
                     "Your first conscious party Pokemon walks behind you on the overworld. Press A facing it to hear its cry.",
                     &cfg->following_pokemon);
    setting_checkbox("Overworld Wild Pokemon",
                     "Visible wild Pokemon roam tall grass, caves, and water using live Unova season tables. Touch or press A to battle.",
                     &cfg->overworld_wilds);
    ImGui::Indent();
    if (cfg->overworld_wilds == 0) {
        ImGui::BeginDisabled();
    }
    if (ImGui::SliderInt("Overworld Wild Density", &cfg->overworld_wild_density, 1, 6)) {
        host_settings_save();
    }
    help_marker("Maximum simultaneous roaming wild Pokemon on the current map (1-6).");
    if (cfg->overworld_wilds == 0) {
        ImGui::EndDisabled();
    }
    ImGui::Unindent();
    ImGui::Spacing();
    {
        const char *ow_labels[40];
        const char *ow_values[40];
        int ow_count = 0;
        int ow_cur = 0;
        int ow_ucnt = host_ow_packs_count();

        ow_labels[ow_count] = "HGSS / DS Overworld (Default)";
        ow_values[ow_count] = "hgss";
        if (cfg->ow_sprite_pack[0] == '\0' || std::strcmp(cfg->ow_sprite_pack, "hgss") == 0) {
            ow_cur = ow_count;
        }
        ow_count++;

        ow_labels[ow_count] = "Mystery Dungeon (PMD)";
        ow_values[ow_count] = "pmd";
        if (std::strcmp(cfg->ow_sprite_pack, "pmd") == 0) {
            ow_cur = ow_count;
        }
        ow_count++;

        ow_labels[ow_count] = "Modern Gen 8 Box (PokeSprite)";
        ow_values[ow_count] = "gen8";
        if (std::strcmp(cfg->ow_sprite_pack, "gen8") == 0) {
            ow_cur = ow_count;
        }
        ow_count++;

        ow_labels[ow_count] = "Gen 5 DS Mini Icons (ROM)";
        ow_values[ow_count] = "rom_icons";
        if (std::strcmp(cfg->ow_sprite_pack, "rom_icons") == 0) {
            ow_cur = ow_count;
        }
        ow_count++;

        for (int i = 0; i < ow_ucnt && ow_count < 39; i++) {
            const char *nm = host_ow_packs_name(i);
            if (nm[0] == '\0') {
                continue;
            }
            ow_labels[ow_count] = nm;
            ow_values[ow_count] = nm;
            if (std::strcmp(cfg->ow_sprite_pack, nm) == 0) {
                ow_cur = ow_count;
            }
            ow_count++;
        }
        if (cfg->ow_sprite_pack[0] != '\0' &&
            std::strcmp(cfg->ow_sprite_pack, "hgss") != 0 &&
            std::strcmp(cfg->ow_sprite_pack, "pmd") != 0 &&
            std::strcmp(cfg->ow_sprite_pack, "gen8") != 0 &&
            std::strcmp(cfg->ow_sprite_pack, "rom_icons") != 0 &&
            ow_cur == 0 && ow_count < 40) {
            ow_labels[ow_count] = cfg->ow_sprite_pack;
            ow_values[ow_count] = cfg->ow_sprite_pack;
            ow_cur = ow_count;
            ow_count++;
        }

        if (ImGui::Combo("Pokemon Overworld Sprite Pack", &ow_cur, ow_labels, ow_count)) {
            host_ow_pack_set(ow_values[ow_cur]);
        }
        help_marker("Swap live between HGSS/DS Overworld, Mystery Dungeon (PMD), Modern Gen 8 Box (PokeSprite), Gen 5 DS Mini Icons, or directly import PokeMMO Gen 5 Follower Sprites (.mod/.zip) and Pokemon Essentials follower packs (.zip). Use Swap Up/Down if an older imported pack faces opposite vertically.");
        {
            int imp_busy = host_ow_pack_import_busy();
            bool is_user_ow = (cfg->ow_sprite_pack[0] != '\0' &&
                               std::strcmp(cfg->ow_sprite_pack, "hgss") != 0 &&
                               std::strcmp(cfg->ow_sprite_pack, "pmd") != 0 &&
                               std::strcmp(cfg->ow_sprite_pack, "gen8") != 0 &&
                               std::strcmp(cfg->ow_sprite_pack, "rom_icons") != 0);
            if (pokedex
                    ? eidos_button_ex("Import .mod / .zip / .bwsp...", ImVec2(0, 0), 0x00D5C5u, false, imp_busy == 0, true, et)
                    : (imp_busy ? (ImGui::BeginDisabled(), ImGui::SmallButton("Import .mod / .zip / .bwsp..."), ImGui::EndDisabled(), false)
                                : ImGui::SmallButton("Import .mod / .zip / .bwsp..."))) {
                host_ow_pack_import_begin();
            }
            ImGui::SameLine();
            if (pokedex
                    ? eidos_button_ex("Rescan OW Packs", ImVec2(0, 0), 0x31B4FFu, false, true, true, et)
                    : ImGui::SmallButton("Rescan OW Packs")) {
                host_ow_packs_refresh();
                host_ow_pack_bump_gen();
            }
            if (is_user_ow) {
                ImGui::SameLine();
                if (pokedex
                        ? eidos_button_ex("Swap Up/Down", ImVec2(0, 0), 0xFFBD29u, false, imp_busy == 0, true, et)
                        : (imp_busy ? (ImGui::BeginDisabled(), ImGui::SmallButton("Swap Up/Down"), ImGui::EndDisabled(), false)
                                    : ImGui::SmallButton("Swap Up/Down"))) {
                    host_ow_pack_flip_ud_active();
                }
            }
            const char *imp_st = host_ow_pack_import_status();
            if (imp_st != NULL && imp_st[0] != '\0') {
                ImVec4 st_col = ImVec4(0.45f, 0.92f, 0.55f, 1.0f);
                const char *disp = imp_st;
                if (std::strncmp(imp_st, "ERR:", 4) == 0) {
                    st_col = ImVec4(1.0f, 0.45f, 0.42f, 1.0f);
                    disp = imp_st + 4;
                } else if (imp_busy) {
                    st_col = ImVec4(1.0f, 0.82f, 0.38f, 1.0f);
                }
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(st_col, "%s", disp);
                ImGui::PopTextWrapPos();
            }
        }
        ImGui::TextDisabled("User folder: %s", host_ow_packs_dir());
    }
    ImGui::Separator();
    ImGui::TextDisabled("Player Appearance & Vehicle:");
    ImGui::Spacing();
    {
        const char *labels[36];
        const char *values[36];
        int count = 0;
        int cur_idx = 0;
        int ucnt = host_player_packs_count();

        labels[count] = "Vanilla (Default)";
        values[count] = "vanilla";
        count++;
        labels[count] = "Custom Boy (v2 Classic)";
        values[count] = "custom_v2";
        if (std::strcmp(cfg->player_sprite_pack, "custom_v2") == 0) {
            cur_idx = count;
        }
        count++;
        labels[count] = "Custom Boy (Gen 5 Head)";
        values[count] = "custom";
        if (std::strcmp(cfg->player_sprite_pack, "custom") == 0) {
            cur_idx = count;
        }
        count++;

        for (int i = 0; i < ucnt && count < 35; i++) {
            const char *nm = host_player_packs_name(i);
            if (nm[0] == '\0') {
                continue;
            }
            labels[count] = nm;
            values[count] = nm;
            if (std::strcmp(cfg->player_sprite_pack, nm) == 0) {
                cur_idx = count;
            }
            count++;
        }
        if (cfg->player_sprite_pack[0] != '\0' &&
            std::strcmp(cfg->player_sprite_pack, "vanilla") != 0 &&
            std::strcmp(cfg->player_sprite_pack, "custom") != 0 &&
            std::strcmp(cfg->player_sprite_pack, "custom_v2") != 0 &&
            cur_idx == 0 && count < 36) {
            labels[count] = cfg->player_sprite_pack;
            values[count] = cfg->player_sprite_pack;
            cur_idx = count;
            count++;
        }

        if (ImGui::Combo("Player Sprite Pack", &cur_idx, labels, count)) {
            host_player_pack_set(values[cur_idx]);
        }
        help_marker("Swap between Vanilla, Custom Boy (v2 Classic), and Custom Boy (Gen 5 Head), or import a 1024x704 custom player template PNG, .bwpp pack, or .zip archive directly.");
        {
            int pl_busy = host_player_pack_import_busy();
            if (pokedex
                    ? eidos_button_ex("Import .png / .bwpp / .zip...", ImVec2(0, 0), 0x00D5C5u, false, pl_busy == 0, true, et)
                    : (pl_busy ? (ImGui::BeginDisabled(), ImGui::SmallButton("Import .png / .bwpp / .zip..."), ImGui::EndDisabled(), false)
                               : ImGui::SmallButton("Import .png / .bwpp / .zip..."))) {
                host_player_pack_import_begin();
            }
            ImGui::SameLine();
            if (pokedex
                    ? eidos_button_ex("Rescan Player Packs", ImVec2(0, 0), 0x31B4FFu, false, true, true, et)
                    : ImGui::SmallButton("Rescan Player Packs")) {
                host_player_packs_refresh();
                host_player_pack_bump_gen();
            }
            ImGui::SameLine();
            if (pokedex
                    ? eidos_button_ex("Export Templates", ImVec2(0, 0), 0xFFBD29u, false, pl_busy == 0, true, et)
                    : (pl_busy ? (ImGui::BeginDisabled(), ImGui::SmallButton("Export Templates"), ImGui::EndDisabled(), false)
                               : ImGui::SmallButton("Export Templates"))) {
                host_player_pack_export_templates();
            }
            const char *pl_st = host_player_pack_import_status();
            if (pl_st != NULL && pl_st[0] != '\0') {
                ImVec4 st_col = ImVec4(0.45f, 0.92f, 0.55f, 1.0f);
                const char *disp = pl_st;
                if (std::strncmp(pl_st, "ERR:", 4) == 0) {
                    st_col = ImVec4(1.0f, 0.45f, 0.42f, 1.0f);
                    disp = pl_st + 4;
                } else if (pl_busy) {
                    st_col = ImVec4(1.0f, 0.82f, 0.38f, 1.0f);
                }
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextColored(st_col, "%s", disp);
                ImGui::PopTextWrapPos();
            }
        }
        ImGui::TextDisabled("User folder: %s", host_player_packs_dir());
    }
    setting_checkbox("Skateboard Mode (Replaces Bicycle)",
                     "Replaces Bicycle overworld sprites, Bag icon, and in-game 'Bicycle'/'Bike' text with Skateboard (takes effect live on the overworld).",
                     &cfg->skateboard_mode);
    ImGui::Separator();
    setting_checkbox("Portable PC Box Access",
                     "Open Unova PC Boxes anywhere on the overworld (blocked during battles, cutscenes, or restricted areas).",
                     &cfg->portable_pc);
    if (cfg->portable_pc != 0) {
        if (pokedex
                ? eidos_button_ex("Open PC Box (Organize)", ImVec2(0, 0), 0x63DE31u, false, true, false, et)
                : ImGui::Button("Open PC Box (Organize)")) {
            host_pc_request_open(2, static_cast<unsigned long long>(SDL_GetTicks()));
            g_mode = OVERLAY_CLOSED;
        }
        ImGui::SameLine();
        if (pokedex
                ? eidos_button_ex("Move Items", ImVec2(0, 0), 0xFFBD29u, false, true, false, et)
                : ImGui::Button("Move Items")) {
            host_pc_request_open(3, static_cast<unsigned long long>(SDL_GetTicks()));
            g_mode = OVERLAY_CLOSED;
        }
        if (host_pc_last_status() < 0) {
            ImGui::TextDisabled("Last PC request was blocked (only available while free-roaming on the overworld).");
        }
    }
}

void draw_settings_qol_tab(PokebwSettings *cfg)
{
    static const char *const k_transitions[] = { "Original", "Fast", "Seamless" };
    static const char *const k_ff_speeds[]   = { "2x", "3x", "4x", "Max (Uncapped)" };
    static const char *const k_shiny_odds[]  = {
        "1/8192 (Vanilla)",
        "1/1024 (8x)",
        "1/256 (32x)",
        "1/64 (128x)",
        "100% (Always Shiny)"
    };
    bool pokedex = is_pokedex_eidos_mode();
    int et = active_eidos_style();

    if (pokedex) {
        eidos_section_header("QOL & SAVE DATA", nullptr, nullptr, 0xFFBD29u, et);
    } else {
        ImGui::Spacing();
        ImGui::TextDisabled("Fast-Forward & Shiny Odds:");
        ImGui::Spacing();
    }
    setting_checkbox("Fast-Forward Active",
                     "Run overworld and battles at boosted speed. You can also tap the FF symbol anytime.",
                     &cfg->fast_forward);
    {
        int ff_sp = std::clamp(cfg->fast_forward_speed, 0, 3);
        if (ImGui::Combo("Fast-Forward Speed", &ff_sp, k_ff_speeds, 4)) {
            cfg->fast_forward_speed = ff_sp;
            host_settings_save();
        }
        int sh = std::clamp(cfg->shiny_odds, 0, 4);
        if (ImGui::Combo("Shiny Odds", &sh, k_shiny_odds, 5)) {
            cfg->shiny_odds = sh;
            host_settings_save();
        }
        help_marker("Applies to wild Pokemon, overworld wilds, static legendaries, starters/gifts, and hatched eggs while preserving nature, gender, and ability.");
    }
    ImGui::Separator();
    setting_checkbox("\"Use Another Repel?\" Prompt",
                     "When Repel wears off, prompts to immediately apply another Repel from your Bag (Black 2 / White 2 style).",
                     &cfg->repel_prompt);
    eidos_checkbox("Instant Text",
                   "Print each dialogue page at once while keeping page-turn pauses.",
                   POKEBW_EIDOS_OPT_INSTANT_TEXT);
    eidos_combo("Map Transitions",
                "Controls fade speed between doors and maps.",
                POKEBW_EIDOS_OPT_TRANSITIONS, k_transitions, 3);
    eidos_checkbox("Type-Colored Move Names",
                   "Color move names by type inside battle messages.",
                   POKEBW_EIDOS_OPT_MOVE_COLOURS);
    ImGui::Separator();
    ImGui::TextDisabled("Phase 2 QoL toggles:");
    ImGui::Spacing();
    setting_checkbox("Hard Level Cap",
                     "Caps battle EXP at the next Unova Gym/League ace level (14/20/23/27/31/35/39/43/54). Turn off post-game for Lv. 100.",
                     &cfg->hard_level_cap);
    setting_checkbox("No Random Encounters",
                     "Disables wild grass/cave/water step encounters (Sweet Scent and shaking-grass phenomena still work).",
                     &cfg->no_random_encounters);
    setting_checkbox("Always Bite When Fishing",
                     "Guarantees a bite whenever fishing in valid water.",
                     &cfg->always_bite_fishing);
    setting_checkbox("Battle Effectiveness Pills",
                     "Show 4x/2x/1/2/1/4/0x badges on move cards (Teravolt, Turboblaze, Mold Breaker, and ability-aware).",
                     &cfg->type_effectiveness);
    setting_checkbox("Poke Ball Quick-Throw Carousel",
                     "Show a < [Poke Ball xQty] > quick-throw bar directly on the wild battle command screen for one-tap catching.",
                     &cfg->ball_carousel);
    {
        static const char *const k_seasons[] = { "Auto", "Spring", "Summer", "Autumn", "Winter" };
        static const char *const k_clocks[] = { "Auto", "Morning (07:00)", "Day (13:00)", "Evening (18:00)", "Night (22:00)" };
        int season = std::clamp(cfg->season_override, 0, 4);
        if (ImGui::Combo("Season Override", &season, k_seasons, 5)) {
            cfg->season_override = season;
            host_settings_save();
        }
        help_marker("Overrides Unova's season (takes full visual effect on next map/door transition).");
        int clock_ov = std::clamp(cfg->clock_override, 0, 4);
        if (ImGui::Combo("Time of Day Override", &clock_ov, k_clocks, 5)) {
            cfg->clock_override = clock_ov;
            host_settings_save();
        }
        help_marker("Overrides lighting, battle sky, and time-of-day evolutions without changing your save's calendar date.");
    }
    ImGui::Separator();
    ImGui::TextDisabled("Save Data (Standard 512 KiB DS .sav):");
    ImGui::Spacing();
    ImGui::TextWrapped("Save Folder: %s", host_settings_effective_save_dir());
    if (pokedex
            ? eidos_button_ex("Choose Save Folder...", ImVec2(0, 0), 0x00D5C5u, false, true, false, et)
            : ImGui::Button("Choose Save Folder...")) {
        host_pick_save_dir_begin();
    }
    ImGui::SameLine();
    if (pokedex
            ? eidos_button_ex("Reset to Default", ImVec2(0, 0), 0xFFBD29u, false, cfg->save_dir[0] != '\0', false, et)
            : (cfg->save_dir[0] == '\0'
                   ? (ImGui::BeginDisabled(), ImGui::Button("Reset to Default"), ImGui::EndDisabled(), false)
                   : ImGui::Button("Reset to Default"))) {
        host_settings_set_save_dir("");
    }
    if (host_save_dir_status()[0] != '\0') {
        ImGui::TextWrapped("%s", host_save_dir_status());
    }
    ImGui::Separator();
    ImGui::TextDisabled("Diagnostics & Crash Logs (Termux / Shizuku / ADB):");
    ImGui::Spacing();
    {
        static char s_diag_status[640] = "";
        ImGui::TextWrapped("Crash log: %s", host_crash_primary_path());
        if (host_crash_has_log()) {
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.35f, 1.0f),
                               "Previous crash log found on disk.");
        } else {
            ImGui::TextDisabled("No prior crash log recorded.");
        }
        if (pokedex
                ? eidos_button_ex("Export Debug & Crash Log", ImVec2(0, 0), 0x31B4FFu, false, true, false, et)
                : ImGui::Button("Export Debug & Crash Log")) {
            host_crash_export_diag(s_diag_status, sizeof(s_diag_status));
        }
        help_marker("Bundles the latest crash log and stderr.txt into pokebw_diag.log in external app storage and your active save folder.");
        if (s_diag_status[0] != '\0') {
            ImGui::TextWrapped("%s", s_diag_status);
        }
    }
}

void draw_settings_modal(const SDL_Rect &safe, PokebwSettings *cfg)
{
    bool pokedex = (cfg->ui_theme == 0);
    int et = active_eidos_style();
    bool is_settings = (g_mode == OVERLAY_SETTINGS);
    float ui_scale = std::max(g_applied_scale, 1.5f);
    float ui_mul = std::max(1.0f, g_applied_scale * 0.48f);
    float win_w = std::min(static_cast<float>(safe.w) * 0.94f, std::max(1080.0f, 480.0f * ui_scale));
    float win_h = std::min(static_cast<float>(safe.h) * 0.88f, std::max(1100.0f, 520.0f * ui_scale));
    ImVec2 center(static_cast<float>(safe.x) + static_cast<float>(safe.w) * 0.5f,
                  static_cast<float>(safe.y) + static_cast<float>(safe.h) * 0.5f);

    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings;
    if (pokedex) {
        flags |= ImGuiWindowFlags_NoTitleBar;
    }

    const char *win_title = is_settings
                                ? "Pokemon Grayscale Settings###pokebw_modal"
                                : "Pokemon Grayscale Companion###pokebw_modal";
    if (ImGui::Begin(win_title, nullptr, flags)) {
        float child_w = 0.0f;
        float child_h = -ImGui::GetFrameHeightWithSpacing() * 2.2f;
        float scr_w = 0.0f;
        float footer_y_rel = 0.0f;

        if (pokedex) {
            ImVec2 wp = ImGui::GetWindowPos();
            ImVec2 ws = ImGui::GetWindowSize();
            ImDrawList *dl = ImGui::GetWindowDrawList();
            draw_pokedex_chassis_chrome(dl, wp, ws, ui_mul, true, false);

            /* Iconic Kanto big glowing blue lens + R/Y/G indicator LEDs */
            float lens_r = 14.5f * ui_mul;
            draw_pokedex_lens(dl, ImVec2(wp.x + 28.0f * ui_mul, wp.y + 23.0f * ui_mul), lens_r);

            float led_y = wp.y + 15.0f * ui_mul;
            float led_r = 4.2f * ui_mul;
            draw_pokedex_led(dl, ImVec2(wp.x + 54.0f * ui_mul, led_y), led_r,
                             IM_COL32(236, 52, 58, 255), IM_COL32(255, 70, 70, 70), IM_COL32(255, 200, 200, 230));
            draw_pokedex_led(dl, ImVec2(wp.x + 67.5f * ui_mul, led_y), led_r,
                             IM_COL32(246, 208, 48, 255), IM_COL32(255, 220, 60, 70), IM_COL32(255, 250, 205, 230));
            draw_pokedex_led(dl, ImVec2(wp.x + 81.0f * ui_mul, led_y), led_r,
                             IM_COL32(58, 228, 102, 255), IM_COL32(70, 245, 115, 70), IM_COL32(210, 255, 220, 230));

            const char *hdr_txt = is_settings
                                      ? ((ws.x >= 350.0f * ui_mul) ? "POKEDEX // SETTINGS" : "SETTINGS")
                                      : ((ws.x >= 350.0f * ui_mul) ? "POKEDEX // COMPANION" : "COMPANION");
            ImVec2 tx_pos(wp.x + 96.0f * ui_mul, wp.y + 7.0f * ui_mul);
            dl->AddText(ImVec2(tx_pos.x + 1.5f, tx_pos.y + 1.5f), IM_COL32(36, 4, 8, 220), hdr_txt);
            dl->AddText(tx_pos, IM_COL32(248, 245, 242, 255), hdr_txt);

            float close_bw = ImGui::CalcTextSize("X").x + 18.0f * ui_mul;
            float hinge_pad = 14.0f * ui_mul;
            ImGui::SetCursorPos(ImVec2(ws.x - hinge_pad - close_bw - 8.0f * ui_mul, 4.5f * ui_mul));
            if (eidos_button_ex("X##dex_close", ImVec2(close_bw, 0.0f), 0xDE184Au, true, true, true, et)) {
                g_mode = OVERLAY_CLOSED;
            }

            ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, 46.5f * ui_mul));
            ImVec2 scr_p0 = ImGui::GetCursorScreenPos();
            ImVec2 avail = ImGui::GetContentRegionAvail();
            scr_w = std::max(140.0f, avail.x - hinge_pad);
            float footer_h = ImGui::GetFrameHeightWithSpacing() * 2.35f;
            float scr_h = std::max(120.0f, avail.y - footer_h);

            draw_lcd_screen_bezel(dl, scr_p0, ImVec2(scr_p0.x + scr_w, scr_p0.y + scr_h), ui_mul, false);

            float bx = 7.0f * ui_mul;
            float bt = 10.0f * ui_mul;
            float bb = 17.5f * ui_mul;
            ImVec2 lcd_in0(scr_p0.x + bx, scr_p0.y + bt);
            child_w = std::max(100.0f, scr_w - bx * 2.0f);
            child_h = std::max(80.0f, scr_h - bt - bb);
            draw_eidos_lcd_backdrop(dl, lcd_in0, ImVec2(lcd_in0.x + child_w, lcd_in0.y + child_h),
                                    et, ui_mul);
            ImGui::SetCursorScreenPos(lcd_in0);
            footer_y_rel = (scr_p0.y - wp.y) + scr_h + ImGui::GetStyle().ItemSpacing.y * 0.45f;
        }

        if (pokedex) {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        }
        if (ImGui::BeginChild("##tabs_scroll", ImVec2(child_w, child_h), false)) {
            if (!is_settings) {
                draw_companion_tabs(host_gear_get());
            } else if (pokedex) {
                static int s_settings_tab = 0;
                static const char *const k_st_labels[4] = {
                    "Controls", "Display & Audio", "Gameplay", "QoL & Save"
                };
                static const uint32_t k_st_accents[4] = {
                    0x00D5C5u, 0x08B4FFu, 0x94EE18u, 0xFFBD29u
                };
                eidos_tab_strip("##pokebw_settings_strip", k_st_labels, k_st_accents, 4,
                                s_settings_tab, et);
                switch (s_settings_tab) {
                case 0: draw_settings_controls_tab(cfg); break;
                case 1: draw_settings_display_tab(cfg); break;
                case 2: draw_settings_gameplay_tab(cfg); break;
                case 3: draw_settings_qol_tab(cfg); break;
                default: break;
                }
            } else if (ImGui::BeginTabBar("##pokebw_tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
                if (ImGui::BeginTabItem("Controls")) {
                    draw_settings_controls_tab(cfg);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Display & Audio")) {
                    draw_settings_display_tab(cfg);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Gameplay")) {
                    draw_settings_gameplay_tab(cfg);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("QoL & Save")) {
                    draw_settings_qol_tab(cfg);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::EndChild();
        if (pokedex) {
            ImGui::PopStyleColor();
        }

        if (pokedex) {
            ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, footer_y_rel));
        } else {
            ImGui::Separator();
        }
        if (cfg->portable_pc != 0) {
            if (pokedex
                    ? eidos_button_ex("PC Box", ImVec2(0, 0), 0x63DE31u, false, true, false, et)
                    : ImGui::Button("PC Box")) {
                host_pc_request_open(2, static_cast<unsigned long long>(SDL_GetTicks()));
                g_mode = OVERLAY_CLOSED;
            }
            ImGui::SameLine();
        }
        if (is_settings) {
            if (pokedex
                    ? eidos_button_ex("Reset All", ImVec2(0, 0), 0xFFBD29u, false, true, false, et)
                    : ImGui::Button("Reset All")) {
                host_settings_reset_defaults();
            }
            ImGui::SameLine();
        }
        if (pokedex
                ? eidos_button_ex(is_settings ? "Companion" : "Settings", ImVec2(0, 0), 0x00D5C5u, false, true, false, et)
                : ImGui::Button(is_settings ? "Companion" : "Settings")) {
            g_mode = is_settings ? OVERLAY_COMPANION : OVERLAY_SETTINGS;
        }
        ImGui::SameLine();
        float close_w = -1.0f;
        if (pokedex && scr_w > 0.0f) {
            float used = ImGui::GetCursorPosX() - ImGui::GetStyle().WindowPadding.x;
            close_w = std::max(80.0f, scr_w - used);
        }
        if (pokedex
                ? eidos_button_ex("Close##modal_close", ImVec2(close_w, 0.0f), 0xDE184Au, false, true, false, et)
                : ImGui::Button("Close", ImVec2(close_w, 0.0f))) {
            g_mode = OVERLAY_CLOSED;
        }
        if (pokedex) {
            ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4(0.96f, 0.80f, 0.80f, 0.85f));
        }
        ImGui::TextDisabled("Saved: %s", host_settings_path());
        if (pokedex) {
            ImGui::PopStyleColor();
        }
    }
    ImGui::End();
}

void draw_pip_route_screen(const PokebwGearSnapshot *gear)
{
    static const char *const k_season_names[4] = { "SPR", "SUM", "AUT", "WIN" };
    static const char *const k_hab_short[POKEBW_GEAR_HABITATS] = {
        "GRASS", "DK GRS", "PHENOM", "SURF", "RIPPLE", "FISH", "RIP F"
    };
    static int s_pip_hab_filter = 0; /* 0 = ALL, 1..7 = h + 1 */
    static bool s_pip_uncaught_only = false;
    static int s_pip_sel_flat = 0;
    static uint16_t s_pip_selected_sp = 0u;
    static uint32_t s_pip_last_zone = 0xFFFFFFFFu;
    static double s_pip_last_dex_req_t = -10.0;
    static TouchDragScrollState s_pip_radar_scroll;

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float outer_w = std::max(140.0f, avail.x);
    float outer_h = std::max(96.0f, avail.y);
    float k = std::clamp(outer_w / 240.0f, 0.88f, 2.85f);
    float k_row = std::clamp(outer_w / 198.0f, 1.05f, 3.45f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    if (ImGui::BeginChild("##pip_radar_kosmos", ImVec2(outer_w, outer_h),
                          ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        float inset = std::max(3.0f, 4.0f * k);
        float inner_w = std::max(100.0f, ws.x - inset * 2.0f);
        float hdr_h = 20.0f * k;
        float footer_h = 16.5f * k;
        float footer_top_rel = std::max(inset + hdr_h + 24.0f * k, ws.y - inset - footer_h);

        draw_dex_panel_frame(dl, wp, ImVec2(wp.x + ws.x, wp.y + ws.y),
                             7.5f * k, 0x0C0C0Eu, 0x780E20u, k, true);
        draw_chamfer_poly(dl, ImVec2(wp.x + 2.0f * k, wp.y + 2.0f * k),
                          ImVec2(wp.x + ws.x - 2.0f * k, wp.y + ws.y - 2.0f * k),
                          6.5f * k, 0, eidos_u32(0x3C0812u, 255), std::max(1.0f, 0.85f * k));

        /* Full-width bottom hint bar (#181818 + 1px #780E20 top rule) */
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset, wp.y + ws.y - inset),
                          eidos_u32(0x181818u, 244));
        dl->AddRectFilled(ImVec2(wp.x + inset, wp.y + footer_top_rel),
                          ImVec2(wp.x + ws.x - inset,
                                 wp.y + footer_top_rel + std::max(1.0f, k)),
                          eidos_u32(0x780E20u, 255));

        if (gear == nullptr || gear->valid == 0u) {
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "RADAR", "OFFLINE", nullptr, k);
            ImVec2 msg_p0(wp.x + inset, wp.y + inset + hdr_h + 4.0f * k);
            ImVec2 msg_p1(wp.x + ws.x - inset, wp.y + footer_top_rel - 3.0f * k);
            draw_dex_panel_frame(dl, msg_p0, msg_p1, 5.5f * k, 0x08080Au, 0x780E20u, k, true);
            const char *msg = "Enter overworld to scan.";
            ImVec2 msz = dex_calc_text_sz(10.6f * k, msg);
            dex_draw_text_sz(dl,
                             ImVec2((msg_p0.x + msg_p1.x - msz.x) * 0.5f,
                                    (msg_p0.y + msg_p1.y - msz.y) * 0.5f),
                             10.6f * k, 0x9C9C9Cu, 0x393939, msg);
        } else {
            if (gear->zone_id != s_pip_last_zone) {
                s_pip_last_zone = gear->zone_id;
                s_pip_sel_flat = 0;
                s_pip_selected_sp = 0u;
                touch_drag_scroll_reset(s_pip_radar_scroll);
            }

            const PokebwDexIndex *dex_idx = host_dex_index_get();
            sync_dex_textures(nullptr, nullptr);
            if ((dex_idx->valid == 0u || g_dex_icon_atlas_tex == 0u) &&
                gear->has_encounters != 0u) {
                double now_s = ImGui::GetTime();
                if (now_s - s_pip_last_dex_req_t > 1.5) {
                    s_pip_last_dex_req_t = now_s;
                    host_dex_request_submit(
                        1, 0u, 0u, static_cast<unsigned long long>(now_s * 1000.0) + 1ULL);
                }
            }

            const char *tab_labels[POKEBW_GEAR_HABITATS + 1];
            int hab_map[POKEBW_GEAR_HABITATS + 1];
            int tab_count = 0;
            tab_labels[tab_count] = "ALL";
            hab_map[tab_count] = 0;
            tab_count++;

            uint8_t seen_sp[POKEBW_DEX_MAX_SPECIES + 1] = {};
            int zone_unique = 0;
            int zone_caught = 0;
            for (int h = 0; h < POKEBW_GEAR_HABITATS; h++) {
                const PokebwGearHabitat &hb = gear->habitats[h];
                if (hb.count > 0u) {
                    tab_labels[tab_count] = k_hab_short[h];
                    hab_map[tab_count] = h + 1;
                    tab_count++;
                }
                for (int e = 0; e < static_cast<int>(hb.count) && e < POKEBW_GEAR_MAX_ENC; e++) {
                    uint16_t sp = hb.entries[e].species;
                    if (sp >= 1u && sp <= POKEBW_DEX_MAX_SPECIES && seen_sp[sp] == 0u) {
                        seen_sp[sp] = 1u;
                        zone_unique++;
                        uint8_t ds = hb.entries[e].dex_state;
                        if (dex_idx->valid != 0u && dex_idx->dex_state[sp] > ds) {
                            ds = dex_idx->dex_state[sp];
                        }
                        if (ds >= 2u) {
                            zone_caught++;
                        }
                    }
                }
            }

            int active_tab_idx = 0;
            for (int t = 0; t < tab_count; t++) {
                if (hab_map[t] == s_pip_hab_filter) {
                    active_tab_idx = t;
                    break;
                }
            }
            if (active_tab_idx == 0) {
                s_pip_hab_filter = 0;
            }

            int season = static_cast<int>(gear->season & 3u);
            char hdr_right[48];
            if (zone_unique > 0) {
                std::snprintf(hdr_right, sizeof(hdr_right), "OWN %d/%d  %s",
                              zone_caught, zone_unique, k_season_names[season]);
            } else {
                std::snprintf(hdr_right, sizeof(hdr_right), "%s", k_season_names[season]);
            }
            draw_dex_modal_header(dl, ImVec2(wp.x + inset, wp.y + inset), inner_w, hdr_h,
                                  "RADAR", gear->zone_name, hdr_right, k);

            float cur_y = inset + hdr_h + 3.0f * k;
            if (gear->has_encounters == 0u) {
                ImVec2 msg_p0(wp.x + inset, wp.y + cur_y);
                ImVec2 msg_p1(wp.x + ws.x - inset, wp.y + footer_top_rel - 3.0f * k);
                draw_dex_panel_frame(dl, msg_p0, msg_p1, 5.5f * k, 0x08080Au, 0x780E20u, k, true);
                const char *msg = "No wild encounters here.";
                ImVec2 msz = dex_calc_text_sz(10.6f * k, msg);
                dex_draw_text_sz(dl,
                                 ImVec2((msg_p0.x + msg_p1.x - msz.x) * 0.5f,
                                        (msg_p0.y + msg_p1.y - msz.y) * 0.5f),
                                 10.6f * k, 0x9C9C9Cu, 0x393939, msg);
            } else {
                if (tab_count > 2) {
                    ImGui::SetCursorPos(ImVec2(inset, cur_y));
                    if (draw_dex_tab_bar("##pip_radar_tabs", tab_labels, tab_count,
                                         active_tab_idx, k * 0.92f,
                                         0x780E20u, 0xE61E3Cu, inner_w, true)) {
                        s_pip_hab_filter = hab_map[active_tab_idx];
                        s_pip_sel_flat = 0;
                        touch_drag_scroll_reset(s_pip_radar_scroll);
                    }
                    cur_y = ImGui::GetCursorPosY() + 2.0f * k;
                }

                RadarFlatEntry entries[POKEBW_GEAR_HABITATS * POKEBW_GEAR_MAX_ENC];
                int ecount = 0;
                for (int h = 0; h < POKEBW_GEAR_HABITATS; h++) {
                    if (s_pip_hab_filter != 0 && s_pip_hab_filter != h + 1) {
                        continue;
                    }
                    const PokebwGearHabitat &hb = gear->habitats[h];
                    for (int e = 0; e < static_cast<int>(hb.count) && e < POKEBW_GEAR_MAX_ENC; e++) {
                        const PokebwGearEncEntry &src = hb.entries[e];
                        if (src.species == 0u || src.species > POKEBW_DEX_MAX_SPECIES) {
                            continue;
                        }
                        uint8_t ds = src.dex_state;
                        if (dex_idx->valid != 0u && dex_idx->dex_state[src.species] > ds) {
                            ds = dex_idx->dex_state[src.species];
                        }
                        if (s_pip_uncaught_only && ds >= 2u) {
                            continue;
                        }
                        RadarFlatEntry &dst = entries[ecount++];
                        dst.species = src.species;
                        dst.min_lv = src.min_lv;
                        dst.max_lv = src.max_lv;
                        dst.chance_pct = src.chance_pct;
                        dst.dex_state = ds;
                        dst.hab_idx = h;
                        std::snprintf(dst.name, sizeof(dst.name), "%s",
                                      (src.name[0] != '\0')
                                          ? src.name
                                          : (dex_idx->valid ? dex_idx->names[src.species] : "..."));
                    }
                }

                if (ecount > 0) {
                    int match_i = -1;
                    if (s_pip_sel_flat >= 0 && s_pip_sel_flat < ecount &&
                        entries[s_pip_sel_flat].species == s_pip_selected_sp) {
                        match_i = s_pip_sel_flat;
                    } else {
                        for (int i = 0; i < ecount; i++) {
                            if (entries[i].species == s_pip_selected_sp) {
                                match_i = i;
                                break;
                            }
                        }
                    }
                    if (match_i < 0) {
                        match_i = 0;
                    }
                    s_pip_sel_flat = match_i;
                    s_pip_selected_sp = entries[match_i].species;
                } else {
                    s_pip_sel_flat = 0;
                }

                float list_h = std::max(32.0f * k, footer_top_rel - cur_y - 3.0f * k);
                ImVec2 list_p0(wp.x + inset, wp.y + cur_y);
                ImVec2 list_p1(wp.x + inset + inner_w, wp.y + cur_y + list_h);
                draw_dex_panel_frame(dl, list_p0, list_p1, 5.5f * k, 0x08080Au, 0x780E20u, k, true);

                if (ecount == 0) {
                    const char *msg = "All matching species caught!";
                    ImVec2 msz = dex_calc_text_sz(10.2f * k, msg);
                    dex_draw_text_sz(dl,
                                     ImVec2((list_p0.x + list_p1.x - msz.x) * 0.5f,
                                            (list_p0.y + list_p1.y - msz.y) * 0.5f),
                                     10.2f * k, 0x94EE18u, 0x393939, msg);
                } else {
                    float lpad = std::max(2.0f, 3.0f * k);
                    float list_in_w = std::max(80.0f, inner_w - lpad * 2.0f);
                    float list_in_h = std::max(24.0f, list_h - lpad * 2.0f);

                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 2.5f * k));
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(0, 0, 0, 0));
                    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
                    ImGui::SetCursorPos(ImVec2(inset + lpad, cur_y + lpad));
                    if (ImGui::BeginChild("##pip_radar_list", ImVec2(list_in_w, list_in_h),
                                          ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar)) {
                        touch_drag_scroll_begin(s_pip_radar_scroll, k);
                        float avail_row_w = ImGui::GetContentRegionAvail().x;
                        float row_h = std::max(34.0f, 34.0f * k_row);
                        for (int i = 0; i < ecount; i++) {
                            bool clicked = false;
                            draw_radar_enc_row(i, entries[i],
                                               k_hab_short[entries[i].hab_idx],
                                               (s_pip_hab_filter == 0),
                                               (i == s_pip_sel_flat),
                                               avail_row_w, row_h, k_row, clicked);
                            if (clicked && !s_pip_radar_scroll.suppress_click) {
                                s_pip_sel_flat = i;
                                s_pip_selected_sp = entries[i].species;
                            }
                        }
                        touch_drag_scroll_end(s_pip_radar_scroll, k);
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor(2);
                    ImGui::PopStyleVar(2);
                }

                /* Footer actions: [X] Uncaught toggle + optional CEA pill */
                float fy = footer_top_rel + std::max(1.5f, (footer_h - 13.0f * k) * 0.5f);
                ImGui::SetCursorPos(ImVec2(inset + 4.0f * k, fy));
                if (draw_dex_footer_btn("X", s_pip_uncaught_only ? "All" : "Uncaught",
                                        s_pip_uncaught_only, true, k * 0.92f)) {
                    s_pip_uncaught_only = !s_pip_uncaught_only;
                    s_pip_sel_flat = 0;
                    touch_drag_scroll_reset(s_pip_radar_scroll);
                }
            }

            if (gear->catch_em_all_active != 0u) {
                const char *cea = "CEA";
                float c_fs = 8.4f * k;
                ImVec2 c_sz = dex_calc_text_sz(c_fs, cea);
                float c_w = c_sz.x + 8.0f * k;
                float c_h = 11.5f * k;
                ImVec2 cp0(wp.x + ws.x - inset - 4.0f * k - c_w,
                           wp.y + footer_top_rel + (footer_h - c_h) * 0.5f);
                ImVec2 cp1(cp0.x + c_w, cp0.y + c_h);
                draw_chamfer_poly(dl, cp0, cp1, 2.5f * k,
                                  eidos_u32(0x163820u, 255), eidos_u32(0x2E9648u, 255),
                                  std::max(1.0f, 0.8f * k));
                dex_draw_text_sz(dl,
                                 ImVec2(cp0.x + (c_w - c_sz.x) * 0.5f,
                                        cp0.y + (c_h - c_sz.y) * 0.5f - 0.3f * k),
                                 c_fs, 0x94EE18u, 0x102814, cea);
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(1);
}

void draw_pip_minimap_screen(const PokebwGearSnapshot *gear)
{
    static uint64_t s_pip_map_poll_ms = 0ull;
    static uint16_t s_pip_map_zone = 0xFFFFu;
    static float s_pip_map_zoom = 1.15f;
    static int s_pip_preset = 0; /* 0=ALL, 1=ITEMS, 2=CLEAN */
    static bool s_cam_valid = false;
    static float s_cam_gx = 0.0f;
    static float s_cam_gz = 0.0f;

    if (gear == nullptr || gear->valid == 0u) {
        ImGui::TextDisabled("Enter overworld for live mini-map.");
        return;
    }

    uint64_t now_ms = SDL_GetTicks();
    const PokebwMapSnapshot *amap = host_map_get();

    if (amap->valid == 0u || amap->zone_id != gear->zone_id ||
        s_pip_map_zone != gear->zone_id) {
        if (s_pip_map_zone != gear->zone_id || (now_ms - s_pip_map_poll_ms >= 150ull)) {
            s_pip_map_zone = static_cast<uint16_t>(gear->zone_id);
            s_pip_map_poll_ms = now_ms;
            s_cam_valid = false;
            host_map_request_submit(1, now_ms);
        }
    } else if (now_ms - s_pip_map_poll_ms >= 60ull) {
        s_pip_map_poll_ms = now_ms;
        host_map_request_submit(0, now_ms);
    }

    if (amap->valid == 0u) {
        ImGui::TextDisabled("Scanning map terrain & items...");
        return;
    }

    if (g_map_track.zone_id != amap->zone_id) {
        g_map_track.zone_id = amap->zone_id;
        g_map_track.kind = MAP_TARGET_NONE;
        g_map_track.idx = -1;
    }

    float target_gx = static_cast<float>(amap->player_gx) + static_cast<float>(amap->player_sub_x) / 256.0f;
    float target_gz = static_cast<float>(amap->player_gz) + static_cast<float>(amap->player_sub_z) / 256.0f;
    if (!s_cam_valid ||
        std::fabs(target_gx - s_cam_gx) > 3.5f ||
        std::fabs(target_gz - s_cam_gz) > 3.5f) {
        s_cam_gx = target_gx;
        s_cam_gz = target_gz;
        s_cam_valid = true;
    } else {
        float alpha = std::clamp(ImGui::GetIO().DeltaTime * 14.0f, 0.18f, 0.70f);
        s_cam_gx += (target_gx - s_cam_gx) * alpha;
        s_cam_gz += (target_gz - s_cam_gz) * alpha;
    }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float canvas_w = std::max(120.0f, avail.x);
    float canvas_h = std::max(96.0f, avail.y);

    MapRenderOpts opts = {};
    opts.zoom = s_pip_map_zoom;
    opts.cam_gx = s_cam_gx;
    opts.cam_gz = s_cam_gz;
    opts.show_exits = (s_pip_preset != 2);
    opts.show_items = true;
    opts.show_collected = false;
    opts.show_trainers = (s_pip_preset == 0);
    opts.show_wilds = (s_pip_preset == 0);
    opts.pip_mode = true;
    opts.exit_labels = false;
    opts.allow_pan_tap = false;
    opts.track_kind = g_map_track.kind;
    opts.track_idx = g_map_track.idx;
    opts.pip_preset = s_pip_preset;

    MapCanvasInteraction act = {};
    draw_map_canvas("##pip_map_canvas", amap, canvas_w, canvas_h, opts, &act);
    if (act.pip_zoom_delta < 0) {
        s_pip_map_zoom = std::max(0.6f, s_pip_map_zoom - 0.2f);
    } else if (act.pip_zoom_delta > 0) {
        s_pip_map_zoom = std::min(2.4f, s_pip_map_zoom + 0.2f);
    } else if (act.pip_cycle_preset) {
        s_pip_preset = (s_pip_preset + 1) % 3;
    } else if (act.pip_reset_cam) {
        s_cam_gx = target_gx;
        s_cam_gz = target_gz;
    }
}

void draw_pip_daycare_screen(const PokebwGearSnapshot *gear)
{
    if (gear == nullptr || gear->valid == 0u) {
        ImGui::TextDisabled("Enter overworld for Day Care status.");
        return;
    }

    if (ImGui::BeginChild("##pip_dc_scroll", ImVec2(0.0f, 0.0f), false)) {
        const PokebwGearDaycare &dc = gear->daycare;
        if (dc.valid == 0u) {
            ImGui::TextDisabled("Day Care unavailable.");
        } else {
            if (dc.egg_ready != 0u) {
                ImGui::TextColored(ImVec4(0.32f, 0.96f, 0.48f, 1.0f),
                                   "EGG WAITING AT DAY CARE!");
            }
            if (dc.parent_count == 0u) {
                ImGui::TextDisabled("Day Care: Empty (0/2)");
                ImGui::TextDisabled("Egg Chance: --");
            } else if (dc.parent_count == 1u) {
                const PokebwGearDaycareParent &p0 = dc.parents[0].present ? dc.parents[0] : dc.parents[1];
                ImGui::Text("Slot: %s Lv.%u (1/2)", p0.name, (unsigned)p0.level);
                ImGui::TextDisabled("Egg Chance: 0%% (Need 2nd parent)");
            } else {
                ImGui::Text("%s + %s", dc.parents[0].name, dc.parents[1].name);
                ImVec4 ccol = (dc.compat_score >= 70u)
                                  ? ImVec4(0.32f, 0.94f, 0.48f, 1.0f)
                                  : (dc.compat_score >= 50u
                                         ? ImVec4(0.95f, 0.82f, 0.24f, 1.0f)
                                         : (dc.compat_score > 0u
                                                ? ImVec4(0.96f, 0.56f, 0.22f, 1.0f)
                                                : ImVec4(0.95f, 0.34f, 0.32f, 1.0f)));
                ImGui::TextColored(ccol, "Egg Chance: %u%%", (unsigned)dc.compat_score);
                if (dc.egg_ready != 0u) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("| Ready now!");
                } else if (dc.compat_score == 0u) {
                    ImGui::TextDisabled("Next Egg Check: N/A (0%%)");
                } else if (dc.egg_check_steps > 0u) {
                    ImGui::Text("Next Egg Check: %u step%s",
                                (unsigned)dc.egg_check_steps,
                                dc.egg_check_steps == 1u ? "" : "s");
                } else {
                    ImGui::TextDisabled("Next Egg Check: Walk in overworld");
                }
                if (dc.compat_score > 0u && dc.egg_species != 0u) {
                    ImGui::TextDisabled("Offspring: %s", dc.egg_species_name);
                }
            }
        }

        ImGui::Separator();

        int egg_idx = 0;
        for (int p = 0; p < (int)gear->party_count && p < POKEBW_GEAR_MAX_PARTY; p++) {
            const PokebwGearMon &mon = gear->party[p];
            if (!mon.is_egg) {
                continue;
            }
            egg_idx++;
            if (mon.egg_steps_left == 0u) {
                ImGui::TextColored(ImVec4(0.32f, 0.94f, 0.44f, 1.0f),
                                   "Egg #%d: Ready on next step!", egg_idx);
            } else {
                ImGui::Text("Egg #%d: %u steps left", egg_idx, (unsigned)mon.egg_steps_left);
            }
            if (mon.egg_hatch_boost != 0u) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.48f, 1.0f), "[2x]");
            }
            float efrac = (mon.egg_steps_max > 0u)
                              ? std::clamp(1.0f - static_cast<float>(mon.egg_steps_left) /
                                                      static_cast<float>(mon.egg_steps_max),
                                           0.0f, 1.0f)
                              : (mon.egg_steps_left == 0u ? 1.0f : 0.0f);
            if (is_pokedex_eidos_mode()) {
                eidos_bar(efrac, -1.0f, ImGui::GetTextLineHeight() * 0.55f, 0xFFBD29u, "");
            } else {
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.72f, 0.24f, 1.0f));
                ImGui::ProgressBar(efrac, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 0.55f), "");
                ImGui::PopStyleColor();
            }
        }
        if (egg_idx == 0) {
            ImGui::TextDisabled("Party Eggs: None");
        }
    }
    ImGui::EndChild();
}

void draw_pip_hud(const SDL_Rect &safe, PokebwSettings *cfg)
{
    const PokebwGearSnapshot *gear = host_gear_get();
    int screen = std::clamp(cfg->pip_screen, 0, 2);
    bool pokedex = (cfg->ui_theme == 0);
    int et = active_eidos_style();
    static const char *const k_hdr_titles[3] = { "1/3 Radar", "2/3 Mini-Map", "3/3 Day Care" };

    float top_offset = std::clamp(static_cast<float>(safe.h) * 0.068f, 52.0f, 145.0f);
    ImVec2 anchor(static_cast<float>(safe.x) + 8.0f, static_cast<float>(safe.y) + top_offset);
    ImGui::SetNextWindowPos(anchor, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(pokedex ? 0.96f : 0.80f);

    float pad_mul = std::clamp(g_applied_scale * 0.48f, 1.0f, 1.9f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(7.0f * pad_mul, 6.0f * pad_mul));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f * pad_mul, 4.0f * pad_mul));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(5.0f * pad_mul, 4.0f * pad_mul));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);

    if (cfg->pip_enabled == 0 || cfg->pip_collapsed != 0) {
        g_pip_rect = { 0.0f, 0.0f, 0.0f, 0.0f };
        ImGui::PopStyleVar(4);
        return;
    }

    bool landscape = safe.w > safe.h;
    bool is_map = (screen == 1);
    float scale = static_cast<float>(std::clamp(cfg->pip_scale, 60, 180)) / 100.0f;
    float frac_w = landscape ? (is_map ? 0.36f : 0.32f) : (is_map ? 0.68f : 0.60f);
    float frac_h = landscape ? (is_map ? 0.44f : 0.38f) : (is_map ? 0.36f : 0.30f);
    float base_w = std::max(260.0f, static_cast<float>(safe.w) * frac_w);
    float base_h = std::max(220.0f, static_cast<float>(safe.h) * frac_h);
    float pip_w = std::clamp(base_w * scale, 200.0f, std::max(200.0f, static_cast<float>(safe.w) - 16.0f));
    float max_h = std::max(180.0f, (static_cast<float>(safe.h) - top_offset) * 0.72f);
    float pip_h = std::clamp(base_h * scale, 160.0f, max_h);
    float pip_font_mul = std::clamp(0.74f * (0.76f + 0.24f * scale), 0.58f, 0.96f);
    ImGui::SetNextWindowSize(ImVec2(pip_w, pip_h), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * pip_font_mul);
    if (ImGui::Begin("##pokebw_pip_hud", nullptr, flags)) {
        ImVec2 wp = ImGui::GetWindowPos();
        ImVec2 ws = ImGui::GetWindowSize();
        g_pip_rect = { wp.x, wp.y, ws.x, ws.y };

        ImDrawList *dl = ImGui::GetWindowDrawList();
        float pip_ui = std::max(0.75f, pad_mul * 0.72f);
        if (pokedex) {
            draw_pokedex_chassis_chrome(dl, wp, ws, pip_ui, false, true);
            float lens_r = 7.2f * pip_ui;
            draw_pokedex_lens(dl, ImVec2(wp.x + 12.5f * pip_ui, wp.y + 12.5f * pip_ui), lens_r);
            float lr = 2.3f * pip_ui;
            float ly = wp.y + 9.0f * pip_ui;
            draw_pokedex_led(dl, ImVec2(wp.x + 24.5f * pip_ui, ly), lr,
                             IM_COL32(236, 52, 58, 255), IM_COL32(255, 70, 70, 55), IM_COL32(255, 200, 200, 220));
            draw_pokedex_led(dl, ImVec2(wp.x + 31.5f * pip_ui, ly), lr,
                             IM_COL32(246, 208, 48, 255), IM_COL32(255, 220, 60, 55), IM_COL32(255, 250, 205, 220));
            draw_pokedex_led(dl, ImVec2(wp.x + 38.5f * pip_ui, ly), lr,
                             IM_COL32(58, 228, 102, 255), IM_COL32(70, 245, 115, 55), IM_COL32(210, 255, 220, 220));
            ImGui::Dummy(ImVec2(39.0f * pip_ui, 1.0f));
            ImGui::SameLine();
        }

        if (pokedex
                ? eidos_button_ex("<##pip_prev", ImVec2(0, 0), 0x00D5C5u, false, true, true, et)
                : ImGui::SmallButton("<##pip_prev")) {
            cfg->pip_screen = (screen + 2) % 3;
            screen = cfg->pip_screen;
            (void)host_settings_save();
        }
        ImGui::SameLine();
        if (pokedex
                ? eidos_button_ex(k_hdr_titles[screen], ImVec2(0, 0), 0x00D5C5u, true, true, true, et)
                : ImGui::SmallButton(k_hdr_titles[screen])) {
            cfg->pip_screen = (screen + 1) % 3;
            screen = cfg->pip_screen;
            (void)host_settings_save();
        }
        ImGui::SameLine();
        if (pokedex
                ? eidos_button_ex(">##pip_next", ImVec2(0, 0), 0x00D5C5u, false, true, true, et)
                : ImGui::SmallButton(">##pip_next")) {
            cfg->pip_screen = (screen + 1) % 3;
            screen = cfg->pip_screen;
            (void)host_settings_save();
        }
        float hide_w = ImGui::CalcTextSize("Hide").x + (pokedex ? 16.0f * pip_ui : ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f);
        float hide_x = ws.x - ImGui::GetStyle().WindowPadding.x - hide_w;
        if (hide_x > ImGui::GetItemRectMax().x - wp.x + 6.0f) {
            ImGui::SameLine(hide_x);
        } else {
            ImGui::SameLine();
        }
        if (pokedex
                ? eidos_button_ex("Hide##pip_hide", ImVec2(0, 0), 0xDE184Au, false, true, true, et)
                : ImGui::SmallButton("Hide##pip_hide")) {
            cfg->pip_collapsed = 1;
            (void)host_settings_save();
        }

        if (pokedex) {
            ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), 27.0f * pip_ui));
            ImVec2 lcd_p0 = ImGui::GetCursorScreenPos();
            ImVec2 lcd_av = ImGui::GetContentRegionAvail();
            float lcd_w = std::max(100.0f, lcd_av.x);
            float lcd_h = std::max(80.0f, lcd_av.y);
            draw_lcd_screen_bezel(dl, lcd_p0, ImVec2(lcd_p0.x + lcd_w, lcd_p0.y + lcd_h), pip_ui, true);
            float bx = 4.5f * pip_ui;
            float bt = 6.5f * pip_ui;
            float bb = 5.0f * pip_ui;
            ImVec2 lcd_in0(lcd_p0.x + bx, lcd_p0.y + bt);
            float in_w = std::max(80.0f, lcd_w - bx * 2.0f);
            float in_h = std::max(60.0f, lcd_h - bt - bb);
            draw_eidos_lcd_backdrop(dl, lcd_in0, ImVec2(lcd_in0.x + in_w, lcd_in0.y + in_h), et, pip_ui);
            ImGui::SetCursorScreenPos(lcd_in0);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.0f * pip_ui, 4.0f * pip_ui));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            if (ImGui::BeginChild("##pip_lcd",
                                  ImVec2(in_w, in_h),
                                  false,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                if (screen == 0) {
                    draw_pip_route_screen(gear);
                } else if (screen == 1) {
                    draw_pip_minimap_screen(gear);
                } else {
                    draw_pip_daycare_screen(gear);
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
        } else {
            ImGui::Separator();

            if (screen == 0) {
                draw_pip_route_screen(gear);
            } else if (screen == 1) {
                draw_pip_minimap_screen(gear);
            } else {
                draw_pip_daycare_screen(gear);
            }
        }
    }
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleVar(4);
}

} // namespace

extern "C" {

void host_imgui_toggle(void)
{
    g_mode = (g_mode == OVERLAY_CLOSED) ? OVERLAY_COMPANION : OVERLAY_CLOSED;
    g_pip_finger_active = 0;
    g_pip_mouse_active = 0;
}

void host_imgui_open_settings(void)
{
    g_mode = OVERLAY_SETTINGS;
    g_pip_finger_active = 0;
    g_pip_mouse_active = 0;
}

void host_imgui_set_open(int open)
{
    g_mode = open ? OVERLAY_COMPANION : OVERLAY_CLOSED;
    g_pip_finger_active = 0;
    g_pip_mouse_active = 0;
}

int host_imgui_is_open(void)
{
    return (g_mode != OVERLAY_CLOSED) ? 1 : 0;
}

int host_imgui_point_in_pip(float x, float y)
{
    return (g_mode == OVERLAY_CLOSED && g_initialized && point_in_pip_rect(x, y)) ? 1 : 0;
}

int host_imgui_process_event(const SDL_Event *ev)
{
    if (!g_initialized || ev == nullptr) {
        return 0;
    }
    if (g_mode == OVERLAY_CLOSED) {
        if (g_pip_rect.w <= 0.0f || g_pip_rect.h <= 0.0f ||
            g_last_ww <= 0.0f || g_last_wh <= 0.0f) {
            g_pip_finger_active = 0;
            g_pip_mouse_active = 0;
            return 0;
        }
        switch (ev->type) {
        case SDL_EVENT_FINGER_DOWN: {
            float fx = ev->tfinger.x * g_last_ww;
            float fy = ev->tfinger.y * g_last_wh;
            if (point_in_pip_rect(fx, fy)) {
                g_pip_finger_active = 1;
                g_pip_finger_id = ev->tfinger.fingerID;
                ImGui_ImplSDL3_ProcessEvent(ev);
                return 1;
            }
            return 0;
        }
        case SDL_EVENT_FINGER_MOTION:
            if (g_pip_finger_active && ev->tfinger.fingerID == g_pip_finger_id) {
                ImGui_ImplSDL3_ProcessEvent(ev);
                return 1;
            }
            return 0;
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
            if (g_pip_finger_active && ev->tfinger.fingerID == g_pip_finger_id) {
                g_pip_finger_active = 0;
                ImGui_ImplSDL3_ProcessEvent(ev);
                return 1;
            }
            return 0;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (point_in_pip_rect(ev->button.x, ev->button.y)) {
                g_pip_mouse_active = 1;
                ImGui_ImplSDL3_ProcessEvent(ev);
                return 1;
            }
            return 0;
        case SDL_EVENT_MOUSE_MOTION:
            if (g_pip_mouse_active || point_in_pip_rect(ev->motion.x, ev->motion.y)) {
                ImGui_ImplSDL3_ProcessEvent(ev);
                return g_pip_mouse_active ? 1 : 0;
            }
            return 0;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (g_pip_mouse_active || point_in_pip_rect(ev->button.x, ev->button.y)) {
                g_pip_mouse_active = 0;
                ImGui_ImplSDL3_ProcessEvent(ev);
                return 1;
            }
            return 0;
        case SDL_EVENT_MOUSE_WHEEL:
            if (point_in_pip_rect(ev->wheel.mouse_x, ev->wheel.mouse_y)) {
                ImGui_ImplSDL3_ProcessEvent(ev);
                return 1;
            }
            return 0;
        default:
            return 0;
        }
    }
    ImGui_ImplSDL3_ProcessEvent(ev);

    switch (ev->type) {
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_CANCELED:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
        return 1;
    default:
        return 0;
    }
}

void host_imgui_set_nftr_font(const void *data, unsigned size)
{
    if (data == nullptr || size < 0x30u || size > 2u * 1024u * 1024u) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_nftr_mu);
    const uint8_t *bytes = static_cast<const uint8_t *>(data);
    g_nftr_cache.assign(bytes, bytes + size);
    g_nftr_pending = true;
}

void host_imgui_render(SDL_Window *window)
{
    host_pick_save_dir_pump();
    host_ow_pack_import_pump();
    host_player_pack_import_pump();

    Uint64 now = SDL_GetTicksNS();
    if (g_last_ns != 0 && now > g_last_ns) {
        float dt = static_cast<float>(now - g_last_ns) * 1e-9f;
        if (dt > 0.0005f && dt < 0.5f) {
            g_fps = g_fps * 0.90f + (1.0f / dt) * 0.10f;
        }
    }
    g_last_ns = now;

    PokebwSettings *cfg = host_settings_get();
    bool modal_open = (g_mode != OVERLAY_CLOSED);
    bool pip_visible = (!modal_open && cfg->pip_enabled != 0 && cfg->pip_collapsed == 0);
    if (!modal_open && !cfg->show_fps && !pip_visible) {
        g_pip_rect = { 0.0f, 0.0f, 0.0f, 0.0f };
        g_pip_finger_active = 0;
        g_pip_mouse_active = 0;
        return;
    }
    if (!ensure_init(window)) {
        return;
    }

    int ww = 0, wh = 0, pw = 0, ph = 0;
    if (!SDL_GetWindowSize(window, &ww, &wh) || ww <= 0 || wh <= 0) {
        return;
    }
    if (!SDL_GetWindowSizeInPixels(window, &pw, &ph) || pw <= 0 || ph <= 0) {
        return;
    }
    SDL_Rect safe;
    if (!SDL_GetWindowSafeArea(window, &safe) || safe.w <= 0 || safe.h <= 0) {
        safe = { 0, 0, ww, wh };
    }

    {
        std::vector<uint8_t> nftr_copy;
        {
            std::lock_guard<std::mutex> lock(g_nftr_mu);
            if (g_nftr_pending && !g_nftr_cache.empty()) {
                nftr_copy = g_nftr_cache;
                g_nftr_pending = false;
            }
        }
        if (!nftr_copy.empty()) {
            std::vector<uint8_t> ttf;
            if (nftr_build_ttf(nftr_copy.data(), nftr_copy.size(), &ttf) && !ttf.empty()) {
                void *mem = ImGui::MemAlloc(ttf.size());
                if (mem != nullptr) {
                    std::memcpy(mem, ttf.data(), ttf.size());
                    ImFontConfig fcfg;
                    fcfg.OversampleH = 1;
                    fcfg.OversampleV = 1;
                    fcfg.PixelSnapH = true;
                    fcfg.FontDataOwnedByAtlas = true;
                    ImGuiIO &io = ImGui::GetIO();
                    if (g_eidos_font != nullptr) {
                        io.Fonts->RemoveFont(g_eidos_font);
                        g_eidos_font = nullptr;
                    }
                    ImFont *loaded = io.Fonts->AddFontFromMemoryTTF(
                        mem, static_cast<int>(ttf.size()), 15.0f, &fcfg);
                    if (loaded != nullptr) {
                        g_eidos_font = loaded;
                        io.FontDefault = loaded;
                        g_applied_scale = 0.0f;
                    }
                }
            }
        }
    }

    g_last_ww = static_cast<float>(ww);
    g_last_wh = static_cast<float>(wh);
    g_pip_rect = { 0.0f, 0.0f, 0.0f, 0.0f };

    update_scale(window, cfg->ui_theme, active_eidos_style());

    GLint prev_fbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    if (pip_visible) {
        draw_pip_hud(safe, cfg);
    }
    if (cfg->show_fps) {
        draw_fps_badge(safe, pip_visible, cfg->ui_theme);
    }
    if (modal_open) {
        draw_settings_modal(safe, cfg);
    }

    ImGui::Render();
    glViewport(0, 0, pw, ph);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev_fbo));
}

void host_imgui_shutdown(void)
{
    if (!g_initialized) {
        return;
    }
    if (g_dex_icon_atlas_tex != 0u) {
        glDeleteTextures(1, &g_dex_icon_atlas_tex);
        g_dex_icon_atlas_tex = 0u;
    }
    g_dex_icon_atlas_gen = 0u;
    if (g_dex_sprite_tex != 0u) {
        glDeleteTextures(1, &g_dex_sprite_tex);
        g_dex_sprite_tex = 0u;
    }
    g_dex_sprite_gen = 0u;
    g_dex_sprite_w = 0;
    g_dex_sprite_h = 0;
    if (g_map_bg_tex != 0u) {
        glDeleteTextures(1, &g_map_bg_tex);
        g_map_bg_tex = 0u;
    }
    g_map_bg_tex_gen = 0u;
    g_map_bg_meta = {};
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    g_eidos_font = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_nftr_mu);
        if (!g_nftr_cache.empty()) {
            g_nftr_pending = true;
        }
    }
    g_initialized = 0;
    g_applied_scale = 0.0f;
    g_applied_eidos_theme = -1;
}

} // extern "C"

#endif /* HOST_IMGUI */
