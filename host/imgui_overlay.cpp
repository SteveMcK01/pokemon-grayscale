/*
 * host/imgui_overlay.cpp -- Dear ImGui v1.93.0 settings menu & FPS HUD over
 * SDL3 + OpenGL ES 3.0 on Android.
 */

#if defined(HOST_IMGUI)

#include "crash_handler.h"
#include "imgui_overlay.h"
#include "pokebw_events.h"
#include "pokebw_settings.h"
#include "pokebw_settings_ids.h"

#include <GLES3/gl3.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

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
ImGuiStyle g_base_style;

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

void apply_theme(ImGuiStyle &s, int ui_theme)
{
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = (ui_theme == 0) ? 16.0f : 14.0f;
    s.ChildRounding = 10.0f;
    s.FrameRounding = (ui_theme == 0) ? 7.0f : 8.0f;
    s.PopupRounding = (ui_theme == 0) ? 10.0f : 8.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding = (ui_theme == 0) ? 6.0f : 8.0f;
    s.TabRounding = (ui_theme == 0) ? 6.0f : 8.0f;
    s.WindowBorderSize = (ui_theme == 0) ? 2.0f : 1.5f;
    s.FrameBorderSize = 1.0f;
    s.ChildBorderSize = (ui_theme == 0) ? 1.5f : 1.0f;
    s.WindowPadding = ImVec2(14.0f, 12.0f);
    s.FramePadding = ImVec2(12.0f, 9.0f);
    s.ItemSpacing = ImVec2(10.0f, 10.0f);
    s.ScrollbarSize = 24.0f;
    s.GrabMinSize = 22.0f;
    s.TouchExtraPadding = ImVec2(6.0f, 6.0f);

    ImVec4 *c = s.Colors;
    if (ui_theme == 0) {
        /* Gen 1 Kanto Pokedex: Crimson Red Shell + Dark Charcoal/Teal LCD Screen */
        c[ImGuiCol_WindowBg]            = ImVec4(0.68f, 0.08f, 0.12f, 0.97f);
        c[ImGuiCol_ChildBg]             = ImVec4(0.06f, 0.11f, 0.13f, 0.97f);
        c[ImGuiCol_PopupBg]             = ImVec4(0.08f, 0.14f, 0.16f, 0.98f);
        c[ImGuiCol_Border]              = ImVec4(0.18f, 0.03f, 0.04f, 0.92f);
        c[ImGuiCol_BorderShadow]        = ImVec4(0.92f, 0.30f, 0.32f, 0.25f);
        c[ImGuiCol_Text]                = ImVec4(0.94f, 0.97f, 0.96f, 1.00f);
        c[ImGuiCol_TextDisabled]        = ImVec4(0.56f, 0.69f, 0.67f, 1.00f);
        c[ImGuiCol_TitleBg]             = ImVec4(0.46f, 0.05f, 0.08f, 1.00f);
        c[ImGuiCol_TitleBgActive]       = ImVec4(0.58f, 0.07f, 0.10f, 1.00f);
        c[ImGuiCol_FrameBg]             = ImVec4(0.11f, 0.18f, 0.21f, 0.96f);
        c[ImGuiCol_FrameBgHovered]      = ImVec4(0.16f, 0.27f, 0.31f, 1.00f);
        c[ImGuiCol_FrameBgActive]       = ImVec4(0.20f, 0.34f, 0.39f, 1.00f);
        c[ImGuiCol_CheckMark]           = ImVec4(0.32f, 0.92f, 0.45f, 1.00f);
        c[ImGuiCol_SliderGrab]          = ImVec4(0.20f, 0.80f, 0.96f, 1.00f);
        c[ImGuiCol_SliderGrabActive]    = ImVec4(0.45f, 0.91f, 1.00f, 1.00f);
        c[ImGuiCol_Button]              = ImVec4(0.15f, 0.23f, 0.27f, 0.96f);
        c[ImGuiCol_ButtonHovered]       = ImVec4(0.21f, 0.34f, 0.40f, 1.00f);
        c[ImGuiCol_ButtonActive]        = ImVec4(0.16f, 0.48f, 0.62f, 1.00f);
        c[ImGuiCol_Tab]                 = ImVec4(0.10f, 0.15f, 0.18f, 0.96f);
        c[ImGuiCol_TabHovered]          = ImVec4(0.19f, 0.36f, 0.44f, 1.00f);
        c[ImGuiCol_TabSelected]         = ImVec4(0.14f, 0.48f, 0.60f, 1.00f);
        c[ImGuiCol_TabDimmed]           = ImVec4(0.08f, 0.12f, 0.15f, 0.95f);
        c[ImGuiCol_TabDimmedSelected]   = ImVec4(0.12f, 0.38f, 0.48f, 0.96f);
        c[ImGuiCol_Header]              = ImVec4(0.15f, 0.33f, 0.39f, 0.90f);
        c[ImGuiCol_HeaderHovered]       = ImVec4(0.20f, 0.44f, 0.52f, 0.95f);
        c[ImGuiCol_HeaderActive]        = ImVec4(0.24f, 0.54f, 0.64f, 1.00f);
        c[ImGuiCol_Separator]           = ImVec4(0.22f, 0.42f, 0.48f, 0.65f);
        c[ImGuiCol_ScrollbarBg]         = ImVec4(0.04f, 0.08f, 0.10f, 0.85f);
        c[ImGuiCol_ScrollbarGrab]       = ImVec4(0.24f, 0.44f, 0.50f, 0.90f);
        c[ImGuiCol_ScrollbarGrabHovered]= ImVec4(0.30f, 0.62f, 0.72f, 1.00f);
        c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.40f, 0.78f, 0.90f, 1.00f);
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

void update_scale(SDL_Window *window, int ui_theme)
{
    int ww = 0, wh = 0;
    if (!SDL_GetWindowSize(window, &ww, &wh) || ww <= 0 || wh <= 0) {
        return;
    }
    float short_side = static_cast<float>(std::min(ww, wh));
    float scale = std::clamp(short_side / 360.0f, 1.50f, 4.20f);
    if (std::fabs(scale - g_applied_scale) > 0.05f || ui_theme != g_applied_theme) {
        apply_theme(g_base_style, ui_theme);
        ImGuiStyle s = g_base_style;
        s.ScaleAllSizes(scale * 0.78f);
        s.FontScaleMain = scale;
        ImGui::GetStyle() = s;
        g_applied_scale = scale;
        g_applied_theme = ui_theme;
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
    apply_theme(g_base_style, init_theme);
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
    g_initialized = 1;
    return true;
}

void help_marker(const char *help)
{
    if (help != nullptr && help[0] != '\0') {
        ImGui::SameLine();
        ImGui::PushID(help);
        if (ImGui::SmallButton("?")) {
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
            if (ImGui::Button("Close")) {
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
    ImVec2 pos = top_right
                     ? ImVec2(static_cast<float>(safe.x + safe.w - 12),
                              static_cast<float>(safe.y + 12))
                     : ImVec2(static_cast<float>(safe.x + 12),
                              static_cast<float>(safe.y + 12));
    ImVec2 pivot = top_right ? ImVec2(1.0f, 0.0f) : ImVec2(0.0f, 0.0f);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
    ImGui::SetNextWindowBgAlpha(ui_theme == 0 ? 0.92f : 0.55f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration |
                             ImGuiWindowFlags_NoInputs |
                             ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav;
    if (ui_theme == 0) {
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.06f, 0.11f, 0.13f, 0.94f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.84f, 0.14f, 0.18f, 0.95f));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.96f, 0.72f, 1.00f));
    }
    if (ImGui::Begin("##fps_badge", nullptr, flags)) {
        ImGui::Text("%.0f FPS", g_fps);
    }
    ImGui::End();
    if (ui_theme == 0) {
        ImGui::PopStyleColor(3);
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

static void draw_dex_type_badge(uint8_t type_id)
{
    int ti = type_id < 18u ? static_cast<int>(type_id) : 17;
    ImVec4 tc = k_type_colors[ti];
    ImVec4 fill(tc.x * 0.45f, tc.y * 0.45f, tc.z * 0.45f, 0.96f);
    ImVec4 border(tc.x * 0.90f, tc.y * 0.90f, tc.z * 0.90f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, fill);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, fill);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, fill);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    ImGui::SmallButton(k_type_names[ti]);
    ImGui::PopStyleColor(4);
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

static void draw_dex_move_table(const char *table_id, const PokebwDexMove *moves, int count, int mode)
{
    if (count <= 0) {
        ImGui::TextDisabled("None.");
        return;
    }
    static const char *const k_cat_names[3] = { "Stat", "Phys", "Spec" };
    int ncols = (mode == 2) ? 6 : 7;
    if (ImGui::BeginTable(table_id, ncols,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                              ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, std::min(280.0f, 34.0f * (count + 1))))) {
        if (mode == 0) {
            ImGui::TableSetupColumn("Lv", ImGuiTableColumnFlags_WidthFixed);
        } else if (mode == 1) {
            ImGui::TableSetupColumn("TM", ImGuiTableColumnFlags_WidthFixed);
        }
        ImGui::TableSetupColumn("Move", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Cat", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Pwr", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Acc", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("PP", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();

        for (int i = 0; i < count; i++) {
            const PokebwDexMove &m = moves[i];
            int cat_idx = m.category < 3u ? static_cast<int>(m.category) : 0;
            ImGui::TableNextRow();
            if (mode == 0) {
                ImGui::TableNextColumn();
                if (m.tag <= 1u) {
                    ImGui::TextUnformatted("Start");
                } else {
                    ImGui::Text("Lv.%u", (unsigned)m.tag);
                }
            } else if (mode == 1) {
                ImGui::TableNextColumn();
                if (m.tag > 100u) {
                    ImGui::Text("HM%02u", (unsigned)(m.tag - 100u));
                } else {
                    ImGui::Text("TM%02u", (unsigned)m.tag);
                }
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(m.name);
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            draw_dex_type_badge(m.type);
            ImGui::PopID();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(k_cat_names[cat_idx]);
            ImGui::TableNextColumn();
            if (m.power == 0u) {
                ImGui::TextDisabled("-");
            } else {
                ImGui::Text("%u", (unsigned)m.power);
            }
            ImGui::TableNextColumn();
            if (m.accuracy == 0u) {
                ImGui::TextDisabled("-");
            } else {
                ImGui::Text("%u", (unsigned)m.accuracy);
            }
            ImGui::TableNextColumn();
            ImGui::Text("%u", (unsigned)m.pp);
        }
        ImGui::EndTable();
    }
}

static void draw_map_canvas(const char *id, const PokebwMapSnapshot *amap,
                            float canvas_w, float canvas_h, float zoom,
                            bool show_warps, bool show_collected,
                            int selected_item_idx)
{
    ImGui::InvisibleButton(id, ImVec2(canvas_w, canvas_h));
    ImVec2 p0 = ImGui::GetItemRectMin();
    ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    bool pokedex_mode = (host_settings_get() && host_settings_get()->ui_theme == 0);
    dl->AddRectFilled(p0, p1,
                      pokedex_mode ? IM_COL32(10, 22, 24, 255) : IM_COL32(16, 18, 24, 255),
                      6.0f);

    if (amap == nullptr || amap->valid == 0u) {
        dl->AddRect(p0, p1,
                    pokedex_mode ? IM_COL32(72, 186, 206, 200) : IM_COL32(75, 85, 105, 255),
                    6.0f, 0, 1.2f);
        return;
    }

    ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    float ui_mul = std::max(1.0f, g_applied_scale * 0.62f);
    float tile_px = 7.5f * ui_mul * zoom;

    dl->PushClipRect(p0, p1, true);

    if (pokedex_mode) {
        float step = tile_px * 4.0f;
        if (step >= 10.0f) {
            ImU32 grid_col = IM_COL32(28, 72, 74, 58);
            for (float gx = center.x; gx >= p0.x; gx -= step) {
                dl->AddLine(ImVec2(gx, p0.y), ImVec2(gx, p1.y), grid_col, 1.0f);
            }
            for (float gx = center.x + step; gx <= p1.x; gx += step) {
                dl->AddLine(ImVec2(gx, p0.y), ImVec2(gx, p1.y), grid_col, 1.0f);
            }
            for (float gy = center.y; gy >= p0.y; gy -= step) {
                dl->AddLine(ImVec2(p0.x, gy), ImVec2(p1.x, gy), grid_col, 1.0f);
            }
            for (float gy = center.y + step; gy <= p1.y; gy += step) {
                dl->AddLine(ImVec2(p0.x, gy), ImVec2(p1.x, gy), grid_col, 1.0f);
            }
        }
    }

    static const ImU32 k_tile_cols[8] = {
        IM_COL32(18, 20, 26, 255),   /* VOID */
        IM_COL32(50, 54, 66, 255),   /* BLOCKED */
        IM_COL32(94, 102, 114, 255), /* WALKABLE */
        IM_COL32(58, 134, 68, 255),  /* GRASS */
        IM_COL32(34, 92, 46, 255),   /* DARK_GRASS */
        IM_COL32(46, 108, 188, 255), /* WATER */
        IM_COL32(168, 152, 112, 255),/* SAND_SNOW */
        IM_COL32(128, 112, 82, 255)  /* LEDGE */
    };

    for (int tz = 0; tz < (int)amap->grid_h; tz++) {
        int world_z = (int)amap->origin_z + tz;
        float y0 = center.y + (static_cast<float>(world_z - (int)amap->player_gz) - 0.5f) * tile_px;
        float y1 = y0 + tile_px;
        if (y1 < p0.y || y0 > p1.y) {
            continue;
        }
        for (int tx = 0; tx < (int)amap->grid_w; tx++) {
            uint8_t t = amap->tiles[tz * POKEBW_MAP_MAX_W + tx];
            if (t == POKEBW_TILE_VOID) {
                continue;
            }
            int world_x = (int)amap->origin_x + tx;
            float x0 = center.x + (static_cast<float>(world_x - (int)amap->player_gx) - 0.5f) * tile_px;
            float x1 = x0 + tile_px;
            if (x1 < p0.x || x0 > p1.x) {
                continue;
            }
            ImU32 col = k_tile_cols[t < 8u ? t : 0];
            dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1 + 0.5f, y1 + 0.5f), col);
        }
    }

    /* Warps / Exits */
    if (show_warps) {
        for (int w = 0; w < (int)amap->warp_count && w < POKEBW_MAP_MAX_WARPS; w++) {
            const PokebwMapWarp &wp = amap->warps[w];
            float wx0 = center.x + (static_cast<float>((int)wp.gx - (int)amap->player_gx) - 0.5f) * tile_px;
            float wy0 = center.y + (static_cast<float>((int)wp.gz - (int)amap->player_gz) - 0.5f) * tile_px;
            float wx1 = wx0 + static_cast<float>(std::max<int>(1, (int)wp.size_x)) * tile_px;
            float wy1 = wy0 + static_cast<float>(std::max<int>(1, (int)wp.size_z)) * tile_px;
            dl->AddRectFilled(ImVec2(wx0, wy0), ImVec2(wx1, wy1), IM_COL32(55, 210, 235, 95));
            dl->AddRect(ImVec2(wx0, wy0), ImVec2(wx1, wy1), IM_COL32(110, 235, 255, 220), 0.0f, 0, 1.5f);
        }
    }

    /* Guide line to selected item */
    if (selected_item_idx >= 0 && selected_item_idx < (int)amap->item_count) {
        const PokebwMapItem &sel = amap->items[selected_item_idx];
        float sx = center.x + static_cast<float>((int)sel.gx - (int)amap->player_gx) * tile_px;
        float sy = center.y + static_cast<float>((int)sel.gz - (int)amap->player_gz) * tile_px;
        dl->AddLine(center, ImVec2(sx, sy), IM_COL32(120, 245, 255, 190), 2.0f);
    }

    /* Item Balls & Hidden Dowsing Items */
    for (int i = 0; i < (int)amap->item_count && i < POKEBW_MAP_MAX_ITEMS; i++) {
        const PokebwMapItem &it = amap->items[i];
        if (it.collected != 0u && !show_collected) {
            continue;
        }
        float ix = center.x + static_cast<float>((int)it.gx - (int)amap->player_gx) * tile_px;
        float iy = center.y + static_cast<float>((int)it.gz - (int)amap->player_gz) * tile_px;
        bool in_view = (ix >= p0.x + 4.0f && ix <= p1.x - 4.0f &&
                        iy >= p0.y + 4.0f && iy <= p1.y - 4.0f);

        if (!in_view) {
            if (it.collected == 0u) {
                float dx = ix - center.x;
                float dy = iy - center.y;
                float margin = 8.0f * ui_mul;
                float half_w = (p1.x - p0.x) * 0.5f - margin;
                float half_h = (p1.y - p0.y) * 0.5f - margin;
                float scale = std::min(dx != 0.0f ? half_w / std::fabs(dx) : 1e6f,
                                       dy != 0.0f ? half_h / std::fabs(dy) : 1e6f);
                if (scale < 1.0f) {
                    float ex = center.x + dx * scale;
                    float ey = center.y + dy * scale;
                    float len = std::sqrt(dx * dx + dy * dy);
                    float ux = (len > 0.01f) ? (dx / len) : 0.0f;
                    float uy = (len > 0.01f) ? (dy / len) : -1.0f;
                    float a_tip = 6.0f * ui_mul;
                    float a_back = 5.0f * ui_mul;
                    float a_wing = 4.5f * ui_mul;
                    ImVec2 tip(ex + ux * a_tip, ey + uy * a_tip);
                    ImVec2 b1(ex - ux * a_back - uy * a_wing, ey - uy * a_back + ux * a_wing);
                    ImVec2 b2(ex - ux * a_back + uy * a_wing, ey - uy * a_back - ux * a_wing);
                    ImU32 arrow_col = (it.kind == POKEBW_ITEM_BALL)
                                          ? IM_COL32(255, 85, 75, 240)
                                          : IM_COL32(255, 220, 60, 240);
                    dl->AddTriangleFilled(tip, b1, b2, arrow_col);
                }
            }
            continue;
        }

        if (it.collected != 0u) {
            float cr = std::clamp(tile_px * 0.35f, 4.0f, 9.0f);
            dl->AddCircleFilled(ImVec2(ix, iy), cr, IM_COL32(150, 155, 165, 130));
            dl->AddCircle(ImVec2(ix, iy), cr + 0.5f, IM_COL32(95, 100, 110, 170), 0, 1.2f);
        } else if (it.kind == POKEBW_ITEM_BALL) {
            float r = std::clamp(tile_px * 0.52f, 4.5f, 16.0f);
            dl->PathArcTo(ImVec2(ix, iy), r, -3.1415926f, 0.0f, 12);
            dl->PathFillConvex(IM_COL32(235, 55, 50, 255));
            dl->PathArcTo(ImVec2(ix, iy), r, 0.0f, 3.1415926f, 12);
            dl->PathFillConvex(IM_COL32(245, 245, 245, 255));
            dl->AddCircle(ImVec2(ix, iy), r, IM_COL32(20, 20, 24, 255), 0, 1.4f);
            dl->AddLine(ImVec2(ix - r, iy), ImVec2(ix + r, iy), IM_COL32(20, 20, 24, 255), 1.4f);
            dl->AddCircleFilled(ImVec2(ix, iy), r * 0.30f, IM_COL32(255, 255, 255, 255));
        } else {
            float r = std::clamp(tile_px * 0.56f, 4.8f, 17.0f);
            ImVec2 top(ix, iy - r), right(ix + r, iy), bot(ix, iy + r), left(ix - r, iy);
            dl->AddQuadFilled(top, right, bot, left, IM_COL32(255, 214, 48, 255));
            dl->AddQuad(top, right, bot, left, IM_COL32(30, 24, 8, 255), 1.4f);
            if (it.kind == POKEBW_ITEM_HIDDEN_DAILY) {
                dl->AddCircle(ImVec2(ix, iy), r + 2.5f * ui_mul, IM_COL32(205, 120, 255, 230), 0, 1.6f);
            }
        }

        if (i == selected_item_idx) {
            dl->AddCircle(ImVec2(ix, iy), std::clamp(tile_px * 0.85f, 11.5f, 22.0f),
                          IM_COL32(110, 245, 255, 255), 0, 2.2f);
        }
    }

    /* Player chevron facing player_dir (0=N, 1=S, 2=W, 3=E) */
    {
        static const float k_dir_dx[4] = { 0.0f, 0.0f, -1.0f, 1.0f };
        static const float k_dir_dy[4] = { -1.0f, 1.0f, 0.0f, 0.0f };
        int d = amap->player_dir < 4u ? (int)amap->player_dir : 1;
        float ux = k_dir_dx[d], uy = k_dir_dy[d];
        float pr = std::clamp(tile_px * 0.65f, 5.2f, 14.0f);
        ImVec2 tip(center.x + ux * (pr + 2.0f * ui_mul), center.y + uy * (pr + 2.0f * ui_mul));
        ImVec2 b1(center.x - ux * pr - uy * pr * 0.8f, center.y - uy * pr + ux * pr * 0.8f);
        ImVec2 b2(center.x - ux * pr + uy * pr * 0.8f, center.y - uy * pr - ux * pr * 0.8f);
        dl->AddTriangleFilled(tip, b1, b2, IM_COL32(255, 255, 255, 255));
        dl->AddTriangle(tip, b1, b2, IM_COL32(15, 22, 34, 255), 1.5f);
    }

    dl->PopClipRect();
    dl->AddRect(p0, p1, IM_COL32(75, 85, 105, 255), 6.0f, 0, 1.2f);
}

static bool is_wide_companion_layout(void)
{
    return ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 34.0f;
}

void draw_companion_hmtm_tab(const PokebwGearSnapshot *gear)
{
    ImGui::Spacing();
    if (gear->valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to use field moves.");
        return;
    }

    static const char *const k_fm_names[POKEBW_GEAR_FIELD_MOVES] = {
        "Cut", "Fly", "Surf", "Strength", "Waterfall", "Dive", "Flash", "Dig"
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
    float btn_h = ImGui::GetFrameHeight() * 1.45f;
    if (ImGui::BeginTable("##hm_grid", cols, ImGuiTableFlags_SizingStretchSame)) {
        for (int k = 0; k < count; k++) {
            int idx = order[k];
            const PokebwGearFieldMove &fm = gear->field_moves[idx];
            const char *mname = k_fm_names[idx];

            ImGui::TableNextColumn();
            ImGui::PushID(idx);
            if (fm.usable && fm.party_slot < gear->party_count) {
                char btn[64];
                std::snprintf(btn, sizeof(btn), "%s\n(%s)",
                              mname, gear->party[fm.party_slot].name);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.52f, 0.36f, 0.94f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.18f, 0.64f, 0.44f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.10f, 0.42f, 0.28f, 1.0f));
                if (ImGui::Button(btn, ImVec2(-1.0f, btn_h))) {
                    host_hm_request_use((int)fm.skill_index,
                                        static_cast<unsigned long long>(SDL_GetTicks()));
                    g_mode = OVERLAY_CLOSED;
                }
                ImGui::PopStyleColor(3);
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
                std::snprintf(btn, sizeof(btn), "%s\n%s", mname, reason);
                ImGui::BeginDisabled();
                ImGui::Button(btn, ImVec2(-1.0f, btn_h));
                ImGui::EndDisabled();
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
    ImGui::BeginGroup();
    if (mon.is_egg) {
        ImGui::Text("Egg");
        if (mon.egg_hatch_boost != 0u) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.48f, 1.0f),
                               "[2x Hatch]");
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
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.72f, 0.24f, 1.0f));
            ImGui::ProgressBar(efrac, ImVec2(-1.0f, 0.0f), egg_buf);
            ImGui::PopStyleColor();
        }
    } else {
        if (std::strcmp(mon.name, mon.species_name) != 0) {
            ImGui::Text("%s (%s)  Lv.%u", mon.name, mon.species_name, (unsigned)mon.level);
        } else {
            ImGui::Text("%s  Lv.%u", mon.name, (unsigned)mon.level);
        }
        const char *st_label = nullptr;
        ImVec4 st_col(1.0f, 1.0f, 1.0f, 1.0f);
        if (mon.hp == 0u) {
            st_label = "FNT";
            st_col = ImVec4(0.88f, 0.22f, 0.26f, 1.0f);
        } else {
            format_status_badge(mon.status, &st_label, &st_col);
        }
        if (st_label != nullptr) {
            ImGui::SameLine();
            ImGui::TextColored(st_col, "[%s]", st_label);
        }

        float frac = mon.max_hp > 0u
                         ? std::clamp(static_cast<float>(mon.hp) / static_cast<float>(mon.max_hp), 0.0f, 1.0f)
                         : 0.0f;
        ImVec4 hp_col = frac > 0.5f
                            ? ImVec4(0.24f, 0.80f, 0.40f, 1.0f)
                            : (frac > 0.2f ? ImVec4(0.92f, 0.78f, 0.22f, 1.0f)
                                           : ImVec4(0.92f, 0.28f, 0.24f, 1.0f));
        char hp_buf[32];
        std::snprintf(hp_buf, sizeof(hp_buf), "HP %u/%u", (unsigned)mon.hp, (unsigned)mon.max_hp);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, hp_col);
        ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), hp_buf);
        ImGui::PopStyleColor();

        if (mon.move_count > 0u && ImGui::BeginTable("##moves", 2, ImGuiTableFlags_SizingStretchSame)) {
            for (int m = 0; m < (int)mon.move_count && m < POKEBW_GEAR_MAX_MOVES; m++) {
                const PokebwGearMove &mv = mon.moves[m];
                int ti = mv.type < 18u ? (int)mv.type : 17;
                ImVec4 tc = k_type_colors[ti];
                ImVec4 fill(tc.x * 0.42f, tc.y * 0.42f, tc.z * 0.42f, 0.95f);
                ImVec4 border(tc.x * 0.88f, tc.y * 0.88f, tc.z * 0.88f, 1.0f);

                ImGui::TableNextColumn();
                ImGui::PushStyleColor(ImGuiCol_Button, fill);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, fill);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, fill);
                ImGui::PushStyleColor(ImGuiCol_Border, border);
                char mv_buf[48];
                std::snprintf(mv_buf, sizeof(mv_buf), "%s  %u/%u",
                              mv.name, (unsigned)mv.pp, (unsigned)mv.max_pp);
                ImGui::Button(mv_buf, ImVec2(-1.0f, 0.0f));
                ImGui::PopStyleColor(4);
            }
            ImGui::EndTable();
        }
    }
    ImGui::EndGroup();
}

void draw_companion_party_tab(const PokebwGearSnapshot *gear)
{
    ImGui::Spacing();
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
            if (p + 1 < (int)gear->party_count) {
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
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.72f, 0.24f, 1.0f));
            ImGui::ProgressBar(efrac, ImVec2(-1.0f, 0.0f), egg_buf);
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
    }
    if (eggs == 0) {
        ImGui::TextDisabled("No Eggs in your active party.");
    }
}

void draw_companion_daycare_tab(const PokebwGearSnapshot *gear)
{
    ImGui::Spacing();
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

void draw_radar_habitat_block(const PokebwGearHabitat &hab, const char *title)
{
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.76f, 0.86f, 1.00f, 1.0f), "%s", title);
    if (ImGui::BeginTable(title, 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("Dex", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Species", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Level", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Rate", ImGuiTableColumnFlags_WidthFixed);
        for (int e = 0; e < (int)hab.count && e < POKEBW_GEAR_MAX_ENC; e++) {
            const PokebwGearEncEntry &en = hab.entries[e];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (en.dex_state == 2u) {
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "[Caught]");
            } else if (en.dex_state == 1u) {
                ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.25f, 1.0f), "[Seen]");
            } else {
                ImGui::TextColored(ImVec4(0.40f, 0.85f, 0.98f, 1.0f), "[New]");
            }
            ImGui::TableNextColumn();
            ImGui::Text("%s", en.name);
            ImGui::TableNextColumn();
            if (en.min_lv == en.max_lv) {
                ImGui::Text("Lv.%u", (unsigned)en.min_lv);
            } else {
                ImGui::Text("Lv.%u-%u", (unsigned)en.min_lv, (unsigned)en.max_lv);
            }
            ImGui::TableNextColumn();
            ImGui::Text("%u%%", (unsigned)en.chance_pct);
        }
        ImGui::EndTable();
    }
}

void draw_companion_radar_tab(const PokebwGearSnapshot *gear)
{
    static const char *const k_season_names[] = { "Spring", "Summer", "Autumn", "Winter" };
    static const ImVec4 k_season_colors[] = {
        ImVec4(0.45f, 0.88f, 0.52f, 1.0f),
        ImVec4(0.96f, 0.78f, 0.26f, 1.0f),
        ImVec4(0.92f, 0.50f, 0.24f, 1.0f),
        ImVec4(0.55f, 0.82f, 0.98f, 1.0f)
    };
    static const char *const k_hab_names[POKEBW_GEAR_HABITATS] = {
        "Tall Grass / Cave",
        "Dark Grass",
        "Phenomena (Shaking / Dust)",
        "Surfing",
        "Rippling Water",
        "Fishing",
        "Rippling Fishing"
    };

    ImGui::Spacing();
    if (gear->valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to scan Unova habitats.");
        return;
    }

    int season_idx = (int)(gear->season & 3u);
    ImGui::Text("%s", gear->zone_name);
    ImGui::SameLine();
    ImGui::TextColored(k_season_colors[season_idx], "[%s]", k_season_names[season_idx]);
    if (gear->catch_em_all_active != 0u) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.96f, 1.0f), "[Catch 'Em All]");
    }

    if (gear->has_encounters == 0u) {
        ImGui::Spacing();
        ImGui::TextDisabled("No wild encounters in this area.");
        return;
    }

    bool has_land = false, has_water = false;
    for (int h = 0; h < 3; h++) {
        if (gear->habitats[h].count > 0u) has_land = true;
    }
    for (int h = 3; h < POKEBW_GEAR_HABITATS; h++) {
        if (gear->habitats[h].count > 0u) has_water = true;
    }

    if (is_wide_companion_layout() && has_land && has_water) {
        if (ImGui::BeginTable("##radar_split", 2,
                              ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableNextColumn();
            for (int h = 0; h < 3; h++) {
                if (gear->habitats[h].count > 0u) {
                    draw_radar_habitat_block(gear->habitats[h], k_hab_names[h]);
                }
            }
            ImGui::TableNextColumn();
            for (int h = 3; h < POKEBW_GEAR_HABITATS; h++) {
                if (gear->habitats[h].count > 0u) {
                    draw_radar_habitat_block(gear->habitats[h], k_hab_names[h]);
                }
            }
            ImGui::EndTable();
        }
    } else {
        for (int h = 0; h < POKEBW_GEAR_HABITATS; h++) {
            if (gear->habitats[h].count > 0u) {
                draw_radar_habitat_block(gear->habitats[h], k_hab_names[h]);
            }
        }
    }
}

void draw_map_item_list_table(const PokebwMapSnapshot *amap, bool show_collected,
                              int &selected_item_idx, float table_h)
{
    if (amap->item_count == 0u) {
        ImGui::TextDisabled("No item balls or hidden items in this zone.");
        return;
    }
    int order[POKEBW_MAP_MAX_ITEMS];
    int ord_n = 0;
    for (int i = 0; i < (int)amap->item_count && i < POKEBW_MAP_MAX_ITEMS; i++) {
        if (amap->items[i].collected != 0u && !show_collected) {
            continue;
        }
        order[ord_n++] = i;
    }
    std::sort(order, order + ord_n, [amap](int a, int b) {
        const PokebwMapItem &ia = amap->items[a];
        const PokebwMapItem &ib = amap->items[b];
        if (ia.collected != ib.collected) {
            return ia.collected < ib.collected;
        }
        int dax = (int)ia.gx - (int)amap->player_gx;
        int daz = (int)ia.gz - (int)amap->player_gz;
        int dbx = (int)ib.gx - (int)amap->player_gx;
        int dbz = (int)ib.gz - (int)amap->player_gz;
        int da = dax * dax + daz * daz;
        int db = dbx * dbx + dbz * dbz;
        return da != db ? (da < db) : (a < b);
    });

    if (ord_n == 0) {
        ImGui::TextDisabled("Enable \"Show Collected\" to view picked-up items.");
    } else if (ImGui::BeginTable("##area_item_list", 4,
                                 ImGuiTableFlags_RowBg |
                                     ImGuiTableFlags_SizingFixedFit |
                                     ImGuiTableFlags_ScrollY,
                                 ImVec2(0.0f, table_h))) {
        ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Offset", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (int k = 0; k < ord_n; k++) {
            int idx = order[k];
            const PokebwMapItem &it = amap->items[idx];
            int dx = (int)it.gx - (int)amap->player_gx;
            int dz = (int)it.gz - (int)amap->player_gz;
            char off_buf[24];
            if (dx == 0 && dz == 0) {
                std::snprintf(off_buf, sizeof(off_buf), "Here");
            } else {
                int ax = dx < 0 ? -dx : dx;
                int az = dz < 0 ? -dz : dz;
                if (ax > 0 && az > 0) {
                    std::snprintf(off_buf, sizeof(off_buf), "%d%c %d%c",
                                  az, dz < 0 ? 'N' : 'S', ax, dx < 0 ? 'W' : 'E');
                } else if (az > 0) {
                    std::snprintf(off_buf, sizeof(off_buf), "%d%c",
                                  az, dz < 0 ? 'N' : 'S');
                } else {
                    std::snprintf(off_buf, sizeof(off_buf), "%d%c",
                                  ax, dx < 0 ? 'W' : 'E');
                }
            }

            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (it.kind == POKEBW_ITEM_BALL) {
                ImGui::TextColored(ImVec4(0.98f, 0.42f, 0.36f, 1.0f), "[Ball]");
            } else if (it.kind == POKEBW_ITEM_HIDDEN_DAILY) {
                ImGui::TextColored(ImVec4(0.84f, 0.58f, 0.98f, 1.0f), "[Daily]");
            } else {
                ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.24f, 1.0f), "[Hidden]");
            }
            ImGui::TableNextColumn();
            char lbl[48];
            if (it.qty > 1u) {
                std::snprintf(lbl, sizeof(lbl), "%s x%u##ait_%d",
                              it.name, (unsigned)it.qty, idx);
            } else {
                std::snprintf(lbl, sizeof(lbl), "%s##ait_%d", it.name, idx);
            }
            if (ImGui::Selectable(lbl, selected_item_idx == idx,
                                  ImGuiSelectableFlags_SpanAllColumns)) {
                selected_item_idx = (selected_item_idx == idx) ? -1 : idx;
            }
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(off_buf);
            ImGui::TableNextColumn();
            if (it.collected != 0u) {
                ImGui::TextDisabled("Got");
            } else {
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "Left");
            }
        }
        ImGui::EndTable();
    }
}

void draw_companion_map_tab(const PokebwGearSnapshot *gear)
{
    ImGui::Spacing();
    if (gear->valid == 0u) {
        ImGui::TextDisabled("Enter the overworld to scan area items and terrain.");
        return;
    }

    static uint64_t s_last_map_poll_ms = 0ull;
    static uint16_t s_last_map_zone = 0xFFFFu;
    static bool s_show_collected = false;
    static bool s_show_warps = true;
    static float s_map_zoom = 1.4f;
    static int s_selected_item_idx = -1;

    uint64_t now_ms = SDL_GetTicks();
    const PokebwMapSnapshot *amap = host_map_get();

    if (amap->valid == 0u || amap->zone_id != gear->zone_id ||
        s_last_map_zone != gear->zone_id) {
        s_last_map_zone = static_cast<uint16_t>(gear->zone_id);
        s_last_map_poll_ms = now_ms;
        s_selected_item_idx = -1;
        host_map_request_submit(1, now_ms);
    } else if (now_ms - s_last_map_poll_ms >= 400ull) {
        s_last_map_poll_ms = now_ms;
        host_map_request_submit(0, now_ms);
    }

    if (amap->valid == 0u) {
        ImGui::TextDisabled("Scanning map terrain & events...");
        return;
    }

    ImGui::Text("%s  (%d, %d)", amap->zone_name,
                (int)amap->player_gx, (int)amap->player_gz);
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    if (amap->uncollected_balls == 0u && amap->uncollected_hidden == 0u) {
        ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f),
                           "All Area Items Collected! (%u checked)",
                           (unsigned)amap->item_count);
    } else {
        ImGui::TextColored(ImVec4(0.98f, 0.42f, 0.36f, 1.0f),
                           "%u Item Ball%s",
                           (unsigned)amap->uncollected_balls,
                           amap->uncollected_balls == 1u ? "" : "s");
        ImGui::SameLine();
        ImGui::TextDisabled("|");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.24f, 1.0f),
                           "%u Hidden Remaining",
                           (unsigned)amap->uncollected_hidden);
    }

    ImGui::Checkbox("Show Collected", &s_show_collected);
    ImGui::SameLine();
    ImGui::Checkbox("Exits", &s_show_warps);
    ImGui::SameLine();
    if (ImGui::SmallButton("Rescan")) {
        s_last_map_poll_ms = now_ms;
        host_map_request_submit(1, now_ms);
    }
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::SliderFloat("##map_zoom", &s_map_zoom, 1.0f, 2.5f, "Zoom %.1fx");

    if (is_wide_companion_layout()) {
        float row_h = std::max(260.0f, ImGui::GetContentRegionAvail().y - ImGui::GetTextLineHeightWithSpacing() * 1.5f);
        if (ImGui::BeginTable("##map_split", 2,
                              ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Map", ImGuiTableColumnFlags_WidthStretch, 0.54f);
            ImGui::TableSetupColumn("Items", ImGuiTableColumnFlags_WidthStretch, 0.46f);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            float cw = std::max(200.0f, ImGui::GetContentRegionAvail().x);
            float ch = std::clamp(row_h, 240.0f, std::max(260.0f, cw * 0.90f));
            draw_map_canvas("##area_map_canvas", amap, cw, ch, s_map_zoom,
                            s_show_warps, s_show_collected, s_selected_item_idx);
            ImGui::TextDisabled("White=You  Red=Ball  Gold=Hidden  Purple=Daily  Cyan=Exit");

            ImGui::TableNextColumn();
            draw_map_item_list_table(amap, s_show_collected, s_selected_item_idx, ch);
            ImGui::EndTable();
        }
    } else {
        float avail_w = ImGui::GetContentRegionAvail().x;
        float canvas_w = std::max(220.0f, avail_w);
        float canvas_h = std::clamp(canvas_w * 0.58f, 240.0f,
                                    std::max(340.0f, ImGui::GetWindowHeight() * 0.48f));
        draw_map_canvas("##area_map_canvas", amap, canvas_w, canvas_h, s_map_zoom,
                        s_show_warps, s_show_collected, s_selected_item_idx);
        ImGui::TextDisabled("Legend: White=You  RedBall=Item Ball  Gold=Hidden  Purple=Daily  Cyan=Exit");
        float tbl_h = std::min(260.0f, std::max(140.0f, ImGui::GetContentRegionAvail().y));
        draw_map_item_list_table(amap, s_show_collected, s_selected_item_idx, tbl_h);
    }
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
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.44f, 0.72f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.54f, 0.84f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.14f, 0.34f, 0.58f, 1.0f));
        if (ImGui::Button(pc_btn, ImVec2(-1.0f, 0.0f))) {
            int kind = (s_pc_sel == 0) ? POKEBW_SORT_KIND_PC_ALL : POKEBW_SORT_KIND_PC_BOX;
            int target = (s_pc_sel == 0) ? 0 : (s_pc_sel - 1);
            host_sort_request_submit(kind, s_pc_mode, target,
                                     static_cast<unsigned long long>(SDL_GetTicks()));
        }
        ImGui::PopStyleColor(3);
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
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.56f, 0.42f, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.68f, 0.50f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.14f, 0.44f, 0.32f, 1.0f));
    if (ImGui::Button(bag_btn, ImVec2(-1.0f, 0.0f))) {
        int kind = (s_bag_sel == 0) ? POKEBW_SORT_KIND_BAG_ALL : POKEBW_SORT_KIND_BAG_POCKET;
        int target = (s_bag_sel == 0) ? 0 : (s_bag_sel - 1);
        host_sort_request_submit(kind, s_bag_mode, target,
                                 static_cast<unsigned long long>(SDL_GetTicks()));
    }
    ImGui::PopStyleColor(3);
}

void draw_companion_sort_tab(const PokebwGearSnapshot *gear)
{
    ImGui::Spacing();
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

void draw_dex_detail_pane(const PokebwDexDetail *dex_det, const PokebwDexIndex *dex_idx,
                          uint16_t &s_selected_species, uint8_t &s_selected_form,
                          uint64_t now_ms, bool show_sep)
{
    if (dex_det->valid != 0u) {
        if (show_sep) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
        }

        const char *st_label = dex_det->dex_state == 2u
                                   ? "[Caught]"
                                   : (dex_det->dex_state == 1u ? "[Seen]" : "[Unseen]");
        ImVec4 st_col = dex_det->dex_state == 2u
                            ? ImVec4(0.35f, 0.90f, 0.45f, 1.0f)
                            : (dex_det->dex_state == 1u
                                   ? ImVec4(0.95f, 0.78f, 0.25f, 1.0f)
                                   : ImVec4(0.65f, 0.65f, 0.70f, 1.0f));
        ImGui::Text("#%03u  %s", (unsigned)dex_det->species, dex_det->name);
                ImGui::SameLine();
                ImGui::TextColored(st_col, "%s", st_label);
                if (dex_det->category[0] != '\0') {
                    ImGui::TextDisabled("%s Pokemon", dex_det->category);
                }

                draw_dex_type_badge(dex_det->type1);
                if (dex_det->type2 != dex_det->type1) {
                    ImGui::SameLine();
                    draw_dex_type_badge(dex_det->type2);
                }

                if (dex_det->form_count > 1u) {
                    ImGui::SameLine();
                    char flab[24];
                    std::snprintf(flab, sizeof(flab), "Form %u/%u >",
                                  (unsigned)dex_det->form + 1u, (unsigned)dex_det->form_count);
                    if (ImGui::SmallButton(flab)) {
                        uint8_t next_form = static_cast<uint8_t>((dex_det->form + 1u) % dex_det->form_count);
                        s_selected_form = next_form;
                        host_dex_request_submit(0, dex_det->species, next_form, now_ms);
                    }
                }

                ImGui::Spacing();
                ImGui::TextDisabled("Abilities:");
                bool any_ab = false;
                for (int a = 0; a < 3; a++) {
                    if (dex_det->ability_ids[a] == 0u || dex_det->abilities[a][0] == '\0') {
                        continue;
                    }
                    if (a > 0 && dex_det->ability_ids[a] == dex_det->ability_ids[0]) {
                        continue;
                    }
                    if (any_ab) {
                        ImGui::SameLine();
                        ImGui::TextDisabled("|");
                        ImGui::SameLine();
                    }
                    if (a == 2) {
                        ImGui::TextColored(ImVec4(0.96f, 0.78f, 0.30f, 1.0f),
                                           "%s [HA]", dex_det->abilities[a]);
                    } else {
                        ImGui::Text("%s", dex_det->abilities[a]);
                    }
                    any_ab = true;
                }

                /* Egg Groups, Gender Ratio, Catch Rate */
                {
                    char gbuf[40];
                    format_gender_ratio(dex_det->gender_ratio, gbuf, sizeof(gbuf));
                    int eg1 = dex_det->egg_group1 < 16u ? (int)dex_det->egg_group1 : 0;
                    int eg2 = dex_det->egg_group2 < 16u ? (int)dex_det->egg_group2 : 0;
                    if (eg2 != 0 && eg2 != eg1) {
                        ImGui::TextDisabled("Egg: %s / %s  |  Cycles: %u  |  Catch: %u  |  %s",
                                            k_egg_group_names[eg1], k_egg_group_names[eg2],
                                            (unsigned)dex_det->egg_cycles,
                                            (unsigned)dex_det->catch_rate, gbuf);
                    } else {
                        ImGui::TextDisabled("Egg: %s  |  Cycles: %u  |  Catch: %u  |  %s",
                                            k_egg_group_names[eg1],
                                            (unsigned)dex_det->egg_cycles,
                                            (unsigned)dex_det->catch_rate, gbuf);
                    }
                }

                if (ImGui::BeginTabBar("##dex_detail_tabs")) {
                    if (ImGui::BeginTabItem("Stats & Evo")) {
                        static const char *const k_stat_names[6] = {
                            "HP", "Atk", "Def", "SpA", "SpD", "Spe"
                        };
                        ImGui::Text("Base Stats  (BST: %u)", (unsigned)dex_det->bst);
                        for (int s = 0; s < 6; s++) {
                            uint8_t val = dex_det->base_stats[s];
                            float frac = std::clamp(static_cast<float>(val) / 200.0f, 0.0f, 1.0f);
                            ImVec4 col = val >= 110u
                                             ? ImVec4(0.24f, 0.84f, 0.48f, 1.0f)
                                             : (val >= 75u
                                                    ? ImVec4(0.45f, 0.78f, 0.92f, 1.0f)
                                                    : (val >= 50u
                                                           ? ImVec4(0.95f, 0.78f, 0.25f, 1.0f)
                                                           : ImVec4(0.92f, 0.34f, 0.28f, 1.0f)));
                            ImGui::Text("%-3s %3u", k_stat_names[s], (unsigned)val);
                            ImGui::SameLine(110.0f);
                            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, col);
                            ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), "");
                            ImGui::PopStyleColor();
                        }

                        ImGui::Spacing();
                        ImGui::Text("Evolution Family");
                        if (dex_det->pre_evo_count == 0u && dex_det->evo_count == 0u) {
                            ImGui::TextDisabled("Does not evolve.");
                        } else {
                            bool tfix = dex_det->trade_evo_fix_active != 0u;
                            for (int i = 0; i < (int)dex_det->pre_evo_count; i++) {
                                const PokebwDexEvo &e = dex_det->pre_evos[i];
                                char desc[64];
                                format_dex_evo_desc(e, tfix, desc, sizeof(desc));
                                ImGui::TextDisabled("From:");
                                ImGui::SameLine();
                                ImGui::PushID(3000 + i);
                                if (ImGui::SmallButton(e.target_name)) {
                                    s_selected_species = e.target_species;
                                    s_selected_form = 0u;
                                    host_dex_request_submit(0, e.target_species, 0u, now_ms);
                                }
                                ImGui::PopID();
                                ImGui::SameLine();
                                ImGui::TextWrapped("(%s)", desc);
                            }
                            for (int i = 0; i < (int)dex_det->evo_count; i++) {
                                const PokebwDexEvo &e = dex_det->evos[i];
                                char desc[64];
                                format_dex_evo_desc(e, tfix, desc, sizeof(desc));
                                ImGui::TextDisabled("To:");
                                ImGui::SameLine();
                                ImGui::PushID(3100 + i);
                                if (ImGui::SmallButton(e.target_name)) {
                                    s_selected_species = e.target_species;
                                    s_selected_form = 0u;
                                    host_dex_request_submit(0, e.target_species, 0u, now_ms);
                                }
                                ImGui::PopID();
                                ImGui::SameLine();
                                ImGui::TextWrapped("(%s)", desc);
                            }
                        }
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Moves")) {
                        if (ImGui::BeginTabBar("##dex_move_tabs")) {
                            char lbl[32];
                            std::snprintf(lbl, sizeof(lbl), "Level (%u)###dlvl", (unsigned)dex_det->lvl_count);
                            if (ImGui::BeginTabItem(lbl)) {
                                draw_dex_move_table("##tbl_lvl", dex_det->lvl_moves,
                                                    (int)dex_det->lvl_count, 0);
                                ImGui::EndTabItem();
                            }
                            std::snprintf(lbl, sizeof(lbl), "TM/HM (%u)###dtm", (unsigned)dex_det->tm_count);
                            if (ImGui::BeginTabItem(lbl)) {
                                draw_dex_move_table("##tbl_tm", dex_det->tm_moves,
                                                    (int)dex_det->tm_count, 1);
                                ImGui::EndTabItem();
                            }
                            std::snprintf(lbl, sizeof(lbl), "Egg (%u)###degg", (unsigned)dex_det->egg_count);
                            if (ImGui::BeginTabItem(lbl)) {
                                draw_dex_move_table("##tbl_egg", dex_det->egg_moves,
                                                    (int)dex_det->egg_count, 2);
                                ImGui::EndTabItem();
                            }
                            std::snprintf(lbl, sizeof(lbl), "Tutor (%u)###dtut", (unsigned)dex_det->tutor_count);
                            if (ImGui::BeginTabItem(lbl)) {
                                draw_dex_move_table("##tbl_tut", dex_det->tutor_moves,
                                                    (int)dex_det->tutor_count, 2);
                                ImGui::EndTabItem();
                            }
                            ImGui::EndTabBar();
                        }
                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Locations")) {
                        if (dex_det->loc_catch_em_all_active != 0u) {
                            ImGui::TextColored(ImVec4(0.40f, 0.88f, 0.96f, 1.0f),
                                               "Includes Gotta Catch 'Em All! spawns");
                        }
                        if (dex_det->loc_count == 0u) {
                            ImGui::TextDisabled("No wild Unova encounters (evolve, gift, static, or breed).");
                        } else if (ImGui::BeginTable("##dex_locs", 4,
                                                     ImGuiTableFlags_RowBg |
                                                         ImGuiTableFlags_SizingFixedFit |
                                                         ImGuiTableFlags_ScrollY,
                                                     ImVec2(0.0f, std::min(280.0f, 36.0f * (dex_det->loc_count + 1))))) {
                            static const char *const k_short_hab[POKEBW_DEX_HABITATS] = {
                                "Grass/Cave", "Dark Grass", "Phenomena",
                                "Surf", "Ripple Surf", "Fish", "Ripple Fish"
                            };
                            ImGui::TableSetupColumn("Location", ImGuiTableColumnFlags_WidthStretch);
                            ImGui::TableSetupColumn("Habitat", ImGuiTableColumnFlags_WidthFixed);
                            ImGui::TableSetupColumn("Lv / Rate", ImGuiTableColumnFlags_WidthFixed);
                            ImGui::TableSetupColumn("Season", ImGuiTableColumnFlags_WidthFixed);
                            ImGui::TableHeadersRow();
                            for (int l = 0; l < (int)dex_det->loc_count; l++) {
                                const PokebwDexLocation &loc = dex_det->locations[l];
                                int hi = loc.habitat < POKEBW_DEX_HABITATS ? (int)loc.habitat : 0;
                                ImGui::TableNextRow();
                                ImGui::TableNextColumn();
                                ImGui::TextUnformatted(loc.place_name);
                                ImGui::TableNextColumn();
                                ImGui::TextUnformatted(k_short_hab[hi]);
                                ImGui::TableNextColumn();
                                if (loc.min_lv == loc.max_lv) {
                                    ImGui::Text("Lv.%u (%u%%)", (unsigned)loc.min_lv, (unsigned)loc.chance_pct);
                                } else {
                                    ImGui::Text("Lv.%u-%u (%u%%)", (unsigned)loc.min_lv,
                                                (unsigned)loc.max_lv, (unsigned)loc.chance_pct);
                                }
                                ImGui::TableNextColumn();
                                if ((loc.seasons_mask & 0x0Fu) == 0x0Fu) {
                                    ImGui::TextDisabled("All");
                                } else {
                                    char sbuf[16];
                                    int at = 0;
                                    if (loc.seasons_mask & 1u) { sbuf[at++] = 'S'; sbuf[at++] = 'p'; }
                                    if (loc.seasons_mask & 2u) { if (at) sbuf[at++] = '/'; sbuf[at++] = 'S'; sbuf[at++] = 'u'; }
                                    if (loc.seasons_mask & 4u) { if (at) sbuf[at++] = '/'; sbuf[at++] = 'A'; sbuf[at++] = 'u'; }
                                    if (loc.seasons_mask & 8u) { if (at) sbuf[at++] = '/'; sbuf[at++] = 'W'; sbuf[at++] = 'i'; }
                                    sbuf[at] = '\0';
                                    ImGui::TextUnformatted(sbuf);
                                }
                            }
                            ImGui::EndTable();
                        }
                        if (dex_det->loc_truncated != 0u) {
                            ImGui::TextDisabled("(Showing first %u locations)",
                                                (unsigned)POKEBW_DEX_MAX_LOCATIONS);
                        }
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }
}

void draw_companion_dex_controls(const PokebwGearSnapshot *gear, const PokebwDexIndex *dex_idx,
                                 const PokebwDexDetail *dex_det, char (&s_dex_search)[40],
                                 int &s_dex_sort_az, int &s_dex_letter, int &s_dex_owned_filter,
                                 uint16_t &s_selected_species, uint8_t &s_selected_form,
                                 uint64_t now_ms)
{
    if (gear->party_count > 0u) {
        ImGui::TextDisabled("Party:");
        for (int p = 0; p < (int)gear->party_count && p < POKEBW_GEAR_MAX_PARTY; p++) {
            const PokebwGearMon &pm = gear->party[p];
            if (pm.is_egg || pm.species == 0u || pm.species > POKEBW_DEX_MAX_SPECIES) {
                continue;
            }
            ImGui::SameLine();
            ImGui::PushID(2000 + p);
            if (ImGui::SmallButton(pm.species_name[0] != '\0' ? pm.species_name : pm.name)) {
                s_selected_species = pm.species;
                s_selected_form = 0u;
                host_dex_request_submit(dex_idx->valid == 0u ? 1 : 0,
                                        s_selected_species, 0u, now_ms);
            }
            ImGui::PopID();
        }
    }

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##dex_search", "Search name or # (e.g. Excadrill, 530)",
                             s_dex_search, sizeof(s_dex_search));

    if (ImGui::RadioButton("A-Z", s_dex_sort_az == 1)) {
        s_dex_sort_az = 1;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("#001-649", s_dex_sort_az == 0)) {
        s_dex_sort_az = 0;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Refresh")) {
        host_dex_request_submit(1, s_selected_species, s_selected_form, now_ms);
    }

    static const char *const k_letter_items =
        "All\0A\0B\0C\0D\0E\0F\0G\0H\0I\0J\0K\0L\0M\0N\0O\0P\0Q\0R\0S\0T\0U\0V\0W\0X\0Y\0Z\0";
    static const char *const k_owned_items = "All\0Seen+\0Caught\0";
    ImGui::SetNextItemWidth(100.0f);
    ImGui::Combo("AZ", &s_dex_letter, k_letter_items);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(115.0f);
    ImGui::Combo("State", &s_dex_owned_filter, k_owned_items);

    if (host_dex_status()[0] != '\0') {
        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.25f, 1.0f), "%s", host_dex_status());
    }
    (void)dex_det;
}

void draw_companion_dex_list(const PokebwDexIndex *dex_idx, const char *s_dex_search,
                             int s_dex_sort_az, int s_dex_letter, int s_dex_owned_filter,
                             uint16_t &s_selected_species, uint8_t &s_selected_form,
                             uint64_t now_ms, float list_h)
{
    if (dex_idx->valid == 0u) {
        return;
    }

    static uint16_t s_filtered[POKEBW_DEX_MAX_SPECIES];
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
                if (sp != num_query) {
                    continue;
                }
            } else if (!dex_icontains(nm, s_dex_search)) {
                continue;
            }
        }
        s_filtered[fcount++] = static_cast<uint16_t>(sp);
    }

    if (s_dex_sort_az != 0 && fcount > 1) {
        std::sort(s_filtered, s_filtered + fcount, [dex_idx](uint16_t a, uint16_t b) {
            int c = dex_icmp(dex_idx->names[a], dex_idx->names[b]);
            return c != 0 ? (c < 0) : (a < b);
        });
    }

    ImGui::TextDisabled("%d matching species", fcount);
    if (ImGui::BeginChild("##dex_list", ImVec2(-1.0f, list_h), ImGuiChildFlags_Borders)) {
        ImGuiListClipper clipper;
        clipper.Begin(fcount);
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
                uint16_t sp = s_filtered[i];
                uint8_t ds = dex_idx->dex_state[sp];
                const char *tag = (ds == 2u) ? "[C]" : (ds == 1u ? "[S]" : "   ");
                char row_label[64];
                std::snprintf(row_label, sizeof(row_label), "%s #%03u  %s##drow_%u",
                              tag, (unsigned)sp, dex_idx->names[sp], (unsigned)sp);
                bool is_sel = (sp == s_selected_species);
                if (ImGui::Selectable(row_label, is_sel)) {
                    s_selected_species = sp;
                    s_selected_form = 0u;
                    host_dex_request_submit(0, sp, 0u, now_ms);
                }
            }
        }
    }
    ImGui::EndChild();
}

void draw_companion_dex_tab(const PokebwGearSnapshot *gear)
{
    static bool s_dex_auto_req = false;
    static char s_dex_search[40] = "";
    static int s_dex_sort_az = 1;
    static int s_dex_letter = 0; /* 0 = All, 1..26 = A..Z */
    static int s_dex_owned_filter = 0; /* 0=All, 1=Seen+, 2=Caught */
    static uint16_t s_selected_species = 0u;
    static uint8_t s_selected_form = 0u;

    const PokebwDexIndex *dex_idx = host_dex_index_get();
    const PokebwDexDetail *dex_det = host_dex_detail_get();

    ImGui::Spacing();
    if (gear->valid == 0u) {
        s_dex_auto_req = false;
        ImGui::TextDisabled("Enter the overworld to browse ROM Pokedex data.");
        return;
    }

    uint64_t now_ms = SDL_GetTicks();
    uint16_t default_sp = (gear->party_count > 0u && gear->party[0].species >= 1u &&
                           gear->party[0].species <= POKEBW_DEX_MAX_SPECIES)
                              ? gear->party[0].species
                              : 1u;
    if (s_selected_species == 0u) {
        s_selected_species = default_sp;
    }
    if ((dex_idx->valid == 0u || dex_det->valid == 0u) && !s_dex_auto_req) {
        s_dex_auto_req = true;
        host_dex_request_submit(1, s_selected_species, s_selected_form, now_ms);
    }

    if (is_wide_companion_layout()) {
        float full_h = std::max(280.0f, ImGui::GetContentRegionAvail().y - 4.0f);
        if (ImGui::BeginTable("##dex_split", 2,
                              ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("List", ImGuiTableColumnFlags_WidthStretch, 0.41f);
            ImGui::TableSetupColumn("Detail", ImGuiTableColumnFlags_WidthStretch, 0.59f);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            draw_companion_dex_controls(gear, dex_idx, dex_det, s_dex_search,
                                        s_dex_sort_az, s_dex_letter, s_dex_owned_filter,
                                        s_selected_species, s_selected_form, now_ms);
            float list_h = std::max(140.0f, full_h - 140.0f);
            draw_companion_dex_list(dex_idx, s_dex_search, s_dex_sort_az, s_dex_letter,
                                    s_dex_owned_filter, s_selected_species, s_selected_form,
                                    now_ms, list_h);
            ImGui::TableNextColumn();
            if (ImGui::BeginChild("##dex_detail", ImVec2(-1.0f, full_h), ImGuiChildFlags_None)) {
                draw_dex_detail_pane(dex_det, dex_idx, s_selected_species, s_selected_form, now_ms, false);
            }
            ImGui::EndChild();
            ImGui::EndTable();
        }
    } else {
        draw_companion_dex_controls(gear, dex_idx, dex_det, s_dex_search,
                                    s_dex_sort_az, s_dex_letter, s_dex_owned_filter,
                                    s_selected_species, s_selected_form, now_ms);
        float dex_list_h = std::max(200.0f, ImGui::GetTextLineHeightWithSpacing() * 7.0f);
        draw_companion_dex_list(dex_idx, s_dex_search, s_dex_sort_az, s_dex_letter,
                                s_dex_owned_filter, s_selected_species, s_selected_form,
                                now_ms, dex_list_h);
        draw_dex_detail_pane(dex_det, dex_idx, s_selected_species, s_selected_form, now_ms, true);
    }
}

void draw_companion_backups_tab(const PokebwGearSnapshot *gear)
{
    static int g_confirm_restore_slot = 0;
    int active_slot = host_gear_active_save_slot();

    ImGui::Spacing();
    ImGui::Text("Active eidos Save: Slot %d / 8", active_slot);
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
        if (ImGui::Button("Backup")) {
            host_backup_slot_save(s);
            g_confirm_restore_slot = 0;
        }
        ImGui::SameLine();
        if (!info.exists) {
            ImGui::BeginDisabled();
        }
        if (g_confirm_restore_slot == s) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.20f, 0.20f, 1.0f));
            if (ImGui::Button("Confirm Restore?")) {
                host_backup_slot_restore(s);
                g_confirm_restore_slot = 0;
            }
            ImGui::PopStyleColor();
        } else {
            if (ImGui::Button("Restore")) {
                g_confirm_restore_slot = s;
            }
        }
        if (!info.exists) {
            ImGui::EndDisabled();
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

void draw_settings_modal(const SDL_Rect &safe, PokebwSettings *cfg)
{
    bool pokedex = (cfg->ui_theme == 0);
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

            float close_bw = ImGui::CalcTextSize("X").x + ImGui::GetStyle().FramePadding.x * 2.0f;
            float hinge_pad = 14.0f * ui_mul;
            ImGui::SetCursorPos(ImVec2(ws.x - hinge_pad - close_bw - 8.0f * ui_mul, 4.5f * ui_mul));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.32f, 0.05f, 0.08f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.48f, 0.08f, 0.12f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.22f, 0.03f, 0.05f, 1.00f));
            if (ImGui::SmallButton("X##dex_close")) {
                g_mode = OVERLAY_CLOSED;
            }
            ImGui::PopStyleColor(3);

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
            ImGui::SetCursorScreenPos(ImVec2(scr_p0.x + bx, scr_p0.y + bt));
            child_w = std::max(100.0f, scr_w - bx * 2.0f);
            child_h = std::max(80.0f, scr_h - bt - bb);
            footer_y_rel = (scr_p0.y - wp.y) + scr_h + ImGui::GetStyle().ItemSpacing.y * 0.45f;
        }

        if (ImGui::BeginChild("##tabs_scroll", ImVec2(child_w, child_h), false)) {
            if (!is_settings) {
                draw_companion_tabs(host_gear_get());
            } else if (ImGui::BeginTabBar("##pokebw_tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
                if (ImGui::BeginTabItem("Controls")) {
                    ImGui::Spacing();
                    setting_checkbox("Show On-Screen Controls", nullptr, &cfg->touch_visible);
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
                    if (ImGui::Button("Reset Controls")) {
                        host_settings_reset_controls();
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Display & Audio")) {
                    static const char *const k_ui_themes[] = { "Gen 1 Pokedex", "Classic Slate" };
                    static const char *const k_layouts[] = { "Stacked", "Side-by-Side", "One Screen" };
                    static const char *const k_themes[] = { "Kosmos", "Plasma", "Harmonia" };
                    static const char *const k_resolutions[] = { "Auto", "1x", "2x", "3x", "4x", "5x", "6x" };
                    static const char *const k_backdrops[] = { "Real Map", "Original" };

                    ImGui::Spacing();
                    if (ImGui::Combo("Overlay UI Theme", &cfg->ui_theme, k_ui_themes, 2)) {
                        host_settings_save();
                    }
                    help_marker("Switch between the Gen 1 Kanto Pokedex theme (red chassis, dark LCD, Poke Ball touch controls) and Classic Slate.");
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
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("Gameplay")) {
                    ImGui::Spacing();
                    ImGui::TextDisabled("Phase 1 hooks (saved automatically):");
                    ImGui::Spacing();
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

                        /* 1. Liberty Pass (Victini) */
                        bool lib_sent = (st & POKEBW_EVT_ST_LIBERTY_SENT) != 0u;
                        if (!in_world || lib_sent) ImGui::BeginDisabled();
                        if (ImGui::Button(lib_sent ? "Liberty Pass Sent (Victini)" : "Send Liberty Pass (Victini)")) {
                            host_event_request_submit(POKEBW_EVT_LIBERTY_PASS, now_ms);
                        }
                        if (!in_world || lib_sent) ImGui::EndDisabled();
                        help_marker("Available anytime. Pick up from any Pokemon Center Deliveryman, then take the boat from Castelia Liberty Pier to Liberty Garden (Lv. 15 Victini).");

                        /* 2. Opposite Roaming Genie (Tornadus / Thundurus -> Landorus) */
                        bool gen_done = (st & (POKEBW_EVT_ST_OPP_GENIE_ACTIVE | POKEBW_EVT_ST_OPP_GENIE_CAUGHT)) != 0u;
                        const char *gen_lbl = (st & POKEBW_EVT_ST_OPP_GENIE_CAUGHT)
                                                  ? (is_white ? "Tornadus Caught" : "Thundurus Caught")
                                                  : ((st & POKEBW_EVT_ST_OPP_GENIE_ACTIVE)
                                                         ? (is_white ? "Tornadus Roaming" : "Thundurus Roaming")
                                                         : (is_white ? "Unleash Tornadus (Lv. 40 Roamer)"
                                                                     : "Unleash Thundurus (Lv. 40 Roamer)"));
                        if (!in_world || !postgame || gen_done) ImGui::BeginDisabled();
                        if (ImGui::Button(gen_lbl)) {
                            host_event_request_submit(POKEBW_EVT_OPP_GENIE, now_ms);
                        }
                        if (!in_world || !postgame || gen_done) ImGui::EndDisabled();
                        help_marker("Post-Game only. Unleash the opposite version's Lv. 40 storm roamer natively. Catching both unlocks Lv. 70 Landorus at Abundant Shrine.");

                        /* 3. Keldeo Wonder Card */
                        bool kel_sent = (st & POKEBW_EVT_ST_KELDEO_SENT) != 0u;
                        if (!in_world || !postgame || kel_sent) ImGui::BeginDisabled();
                        if (ImGui::Button(kel_sent ? "Keldeo Wonder Card Sent" : "Send Keldeo Wonder Card (Lv. 15)")) {
                            host_event_request_submit(POKEBW_EVT_KELDEO, now_ms);
                        }
                        if (!in_world || !postgame || kel_sent) ImGui::EndDisabled();
                        help_marker("Post-Game only. Pick up from Deliveryman, then bring Keldeo + Cobalion/Terrakion/Virizion to Moor of Icirrus for the Secret Sword event.");

                        /* 4. Meloetta Wonder Card */
                        bool mel_sent = (st & POKEBW_EVT_ST_MELOETTA_SENT) != 0u;
                        if (!in_world || !postgame || mel_sent) ImGui::BeginDisabled();
                        if (ImGui::Button(mel_sent ? "Meloetta Wonder Card Sent" : "Send Meloetta Wonder Card (Lv. 50)")) {
                            host_event_request_submit(POKEBW_EVT_MELOETTA, now_ms);
                        }
                        if (!in_world || !postgame || mel_sent) ImGui::EndDisabled();
                        help_marker("Post-Game only. Pick up from Deliveryman, then visit Castelia City Cafe Sonata to trigger the Relic Song event.");

                        /* 5. Genesect Wonder Card */
                        bool gen_sent = (st & POKEBW_EVT_ST_GENESECT_SENT) != 0u;
                        if (!in_world || !postgame || gen_sent) ImGui::BeginDisabled();
                        if (ImGui::Button(gen_sent ? "Genesect Wonder Card Sent" : "Send Genesect Wonder Card (Lv. 15)")) {
                            host_event_request_submit(POKEBW_EVT_GENESECT, now_ms);
                        }
                        if (!in_world || !postgame || gen_sent) ImGui::EndDisabled();
                        help_marker("Post-Game only. Pick up from Deliveryman, then visit P2 Laboratory for the Plasma Scientist battle and 4 Drives.");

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
                        help_marker("Swap live between HGSS/DS Overworld, Mystery Dungeon (PMD), Modern Gen 8 Box (PokeSprite), Gen 5 DS Mini Icons, or directly import PokeMMO Gen 5 Follower Sprites (.mod/.zip) and Pokemon Essentials follower packs (.zip).");
                        {
                            int imp_busy = host_ow_pack_import_busy();
                            if (imp_busy) {
                                ImGui::BeginDisabled();
                            }
                            if (ImGui::SmallButton("Import .mod / .zip / .bwsp...")) {
                                host_ow_pack_import_begin();
                            }
                            if (imp_busy) {
                                ImGui::EndDisabled();
                            }
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Rescan OW Packs")) {
                                host_ow_packs_refresh();
                                host_ow_pack_bump_gen();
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
                        help_marker("Swap between Vanilla, Custom Boy (v2 Classic), and Custom Boy (Gen 5 Head), or place custom packs/PNG-converted files in your save folder's player_sprites directory.");
                        if (ImGui::SmallButton("Rescan Player Packs")) {
                            host_player_packs_refresh();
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
                        if (ImGui::Button("Open PC Box (Organize)")) {
                            host_pc_request_open(2, static_cast<unsigned long long>(SDL_GetTicks()));
                            g_mode = OVERLAY_CLOSED;
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Move Items")) {
                            host_pc_request_open(3, static_cast<unsigned long long>(SDL_GetTicks()));
                            g_mode = OVERLAY_CLOSED;
                        }
                        if (host_pc_last_status() < 0) {
                            ImGui::TextDisabled("Last PC request was blocked (only available while free-roaming on the overworld).");
                        }
                    }
                    ImGui::EndTabItem();
                }

                if (ImGui::BeginTabItem("QoL & Save")) {
                    static const char *const k_transitions[] = { "Original", "Fast", "Seamless" };
                    static const char *const k_ff_speeds[]   = { "2x", "3x", "4x", "Max (Uncapped)" };
                    static const char *const k_shiny_odds[]  = {
                        "1/8192 (Vanilla)",
                        "1/1024 (8x)",
                        "1/256 (32x)",
                        "1/64 (128x)",
                        "100% (Always Shiny)"
                    };

                    ImGui::Spacing();
                    ImGui::TextDisabled("Fast-Forward & Shiny Odds:");
                    ImGui::Spacing();
                    setting_checkbox("Fast-Forward Active",
                                     "Run overworld and battles at boosted speed. You can also tap the top-center FF pill anytime.",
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
                    if (ImGui::Button("Choose Save Folder...")) {
                        host_pick_save_dir_begin();
                    }
                    ImGui::SameLine();
                    if (cfg->save_dir[0] == '\0') {
                        ImGui::BeginDisabled();
                    }
                    if (ImGui::Button("Reset to Default")) {
                        host_settings_set_save_dir("");
                    }
                    if (cfg->save_dir[0] == '\0') {
                        ImGui::EndDisabled();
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
                        if (ImGui::Button("Export Debug & Crash Log")) {
                            host_crash_export_diag(s_diag_status, sizeof(s_diag_status));
                        }
                        help_marker("Bundles the latest crash log and stderr.txt into pokebw_diag.log in external app storage and your active save folder.");
                        if (s_diag_status[0] != '\0') {
                            ImGui::TextWrapped("%s", s_diag_status);
                        }
                    }
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        ImGui::EndChild();

        if (pokedex) {
            ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, footer_y_rel));
        } else {
            ImGui::Separator();
        }
        if (cfg->portable_pc != 0) {
            if (pokedex) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.42f, 0.24f, 0.96f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.15f, 0.56f, 0.32f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.19f, 0.66f, 0.39f, 1.00f));
            }
            if (ImGui::Button("PC Box")) {
                host_pc_request_open(2, static_cast<unsigned long long>(SDL_GetTicks()));
                g_mode = OVERLAY_CLOSED;
            }
            if (pokedex) {
                ImGui::PopStyleColor(3);
            }
            ImGui::SameLine();
        }
        if (is_settings) {
            if (pokedex) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.52f, 0.32f, 0.08f, 0.96f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.68f, 0.42f, 0.11f, 1.00f));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.80f, 0.52f, 0.15f, 1.00f));
            }
            if (ImGui::Button("Reset All")) {
                host_settings_reset_defaults();
            }
            if (pokedex) {
                ImGui::PopStyleColor(3);
            }
            ImGui::SameLine();
        }
        if (pokedex) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.34f, 0.48f, 0.96f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.14f, 0.45f, 0.64f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.54f, 0.76f, 1.00f));
        }
        if (ImGui::Button(is_settings ? "Companion" : "Settings")) {
            g_mode = is_settings ? OVERLAY_COMPANION : OVERLAY_SETTINGS;
        }
        if (pokedex) {
            ImGui::PopStyleColor(3);
        }
        ImGui::SameLine();
        float close_w = -1.0f;
        if (pokedex && scr_w > 0.0f) {
            float used = ImGui::GetCursorPosX() - ImGui::GetStyle().WindowPadding.x;
            close_w = std::max(80.0f, scr_w - used);
        }
        if (pokedex) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.13f, 0.18f, 0.21f, 0.96f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.28f, 0.33f, 1.00f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.24f, 0.36f, 0.42f, 1.00f));
        }
        if (ImGui::Button("Close", ImVec2(close_w, 0.0f))) {
            g_mode = OVERLAY_CLOSED;
        }
        if (pokedex) {
            ImGui::PopStyleColor(3);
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
    static const char *const k_season_names[4] = { "Spring", "Summer", "Autumn", "Winter" };
    static const ImVec4 k_season_cols[4] = {
        ImVec4(0.45f, 0.88f, 0.52f, 1.0f),
        ImVec4(0.96f, 0.78f, 0.26f, 1.0f),
        ImVec4(0.92f, 0.50f, 0.24f, 1.0f),
        ImVec4(0.55f, 0.82f, 0.98f, 1.0f)
    };
    static const char *const k_hab_short[POKEBW_GEAR_HABITATS] = {
        "Grass", "DkGrs", "Phenom", "Surf", "RipSrf", "Fish", "RipFsh"
    };
    static const ImVec4 k_hab_cols[POKEBW_GEAR_HABITATS] = {
        ImVec4(0.45f, 0.86f, 0.45f, 1.0f),
        ImVec4(0.32f, 0.68f, 0.36f, 1.0f),
        ImVec4(0.96f, 0.72f, 0.28f, 1.0f),
        ImVec4(0.42f, 0.74f, 0.98f, 1.0f),
        ImVec4(0.52f, 0.88f, 1.00f, 1.0f),
        ImVec4(0.68f, 0.80f, 0.96f, 1.0f),
        ImVec4(0.84f, 0.66f, 0.98f, 1.0f)
    };

    if (gear == nullptr || gear->valid == 0u) {
        ImGui::TextDisabled("Enter overworld to track route.");
        return;
    }

    int season = static_cast<int>(gear->season & 3u);
    ImGui::Text("%s", gear->zone_name);
    ImGui::SameLine();
    ImGui::TextColored(k_season_cols[season], "[%s]", k_season_names[season]);

    if (gear->has_encounters == 0u) {
        ImGui::TextDisabled("No wild encounters in this area.");
        return;
    }

    if (ImGui::BeginTable("##pip_route_tbl", 4,
                          ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_SizingFixedFit |
                              ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, 0.0f))) {
        ImGui::TableSetupColumn("Dex", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Pokemon", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Method", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed);

        for (int h = 0; h < POKEBW_GEAR_HABITATS; h++) {
            const PokebwGearHabitat &hab = gear->habitats[h];
            for (int e = 0; e < (int)hab.count && e < POKEBW_GEAR_MAX_ENC; e++) {
                const PokebwGearEncEntry &en = hab.entries[e];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (en.dex_state == 2u) {
                    ImGui::TextColored(ImVec4(0.35f, 0.92f, 0.45f, 1.0f), "[C]");
                } else if (en.dex_state == 1u) {
                    ImGui::TextColored(ImVec4(0.96f, 0.78f, 0.24f, 1.0f), "[S]");
                } else {
                    ImGui::TextColored(ImVec4(0.42f, 0.86f, 0.98f, 1.0f), "[N]");
                }
                ImGui::TableNextColumn();
                ImGui::Text("%s", en.name);
                ImGui::TableNextColumn();
                ImGui::TextColored(k_hab_cols[h], "%s", k_hab_short[h]);
                ImGui::TableNextColumn();
                ImGui::Text("%u%%", (unsigned)en.chance_pct);
            }
        }
        ImGui::EndTable();
    }
}

void draw_pip_minimap_screen(const PokebwGearSnapshot *gear)
{
    static uint64_t s_pip_map_poll_ms = 0ull;
    static uint16_t s_pip_map_zone = 0xFFFFu;
    static float s_pip_map_zoom = 1.1f;

    if (gear == nullptr || gear->valid == 0u) {
        ImGui::TextDisabled("Enter overworld for live mini-map.");
        return;
    }

    uint64_t now_ms = SDL_GetTicks();
    const PokebwMapSnapshot *amap = host_map_get();

    if (amap->valid == 0u || amap->zone_id != gear->zone_id ||
        s_pip_map_zone != gear->zone_id) {
        if (s_pip_map_zone != gear->zone_id || (now_ms - s_pip_map_poll_ms >= 200ull)) {
            s_pip_map_zone = static_cast<uint16_t>(gear->zone_id);
            s_pip_map_poll_ms = now_ms;
            host_map_request_submit(1, now_ms);
        }
    } else if (now_ms - s_pip_map_poll_ms >= 250ull) {
        s_pip_map_poll_ms = now_ms;
        host_map_request_submit(0, now_ms);
    }

    if (amap->valid == 0u) {
        ImGui::TextDisabled("Scanning map terrain & items...");
        return;
    }

    ImGui::Text("%s", amap->zone_name);
    {
        float btn_w = ImGui::CalcTextSize("- +").x + ImGui::GetStyle().FramePadding.x * 4.0f + 12.0f;
        float right_x = ImGui::GetWindowSize().x - ImGui::GetStyle().WindowPadding.x - btn_w;
        if (right_x > ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + 4.0f) {
            ImGui::SameLine(right_x);
        } else {
            ImGui::SameLine();
        }
        if (ImGui::SmallButton("-##pip_z")) {
            s_pip_map_zoom = std::max(0.5f, s_pip_map_zoom - 0.2f);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("+##pip_z")) {
            s_pip_map_zoom = std::min(2.4f, s_pip_map_zoom + 0.2f);
        }
    }
    if (amap->uncollected_balls == 0u && amap->uncollected_hidden == 0u) {
        ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f),
                           "All items found (%u)", (unsigned)amap->item_count);
    } else {
        ImGui::TextColored(ImVec4(0.98f, 0.42f, 0.36f, 1.0f),
                           "%u Ball%s", (unsigned)amap->uncollected_balls,
                           amap->uncollected_balls == 1u ? "" : "s");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.98f, 0.84f, 0.24f, 1.0f),
                           "%u Hid", (unsigned)amap->uncollected_hidden);
    }

    ImVec2 avail = ImGui::GetContentRegionAvail();
    float footer_h = ImGui::GetTextLineHeightWithSpacing();
    float canvas_w = std::max(140.0f, avail.x);
    float canvas_h = std::max(110.0f, avail.y - footer_h);
    draw_map_canvas("##pip_map_canvas", amap, canvas_w, canvas_h, s_pip_map_zoom, true, false, -1);

    ImGui::TextDisabled("Wht=You Red=Ball Gold=Hid Cyn=Exit");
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
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.92f, 0.72f, 0.24f, 1.0f));
            ImGui::ProgressBar(efrac, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 0.55f), "");
            ImGui::PopStyleColor();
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
    static const char *const k_hdr_titles[3] = { "1/3 Route", "2/3 Mini-Map", "3/3 Day Care" };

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

        if (ImGui::SmallButton("<##pip_prev")) {
            cfg->pip_screen = (screen + 2) % 3;
            screen = cfg->pip_screen;
            (void)host_settings_save();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(k_hdr_titles[screen])) {
            cfg->pip_screen = (screen + 1) % 3;
            screen = cfg->pip_screen;
            (void)host_settings_save();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(">##pip_next")) {
            cfg->pip_screen = (screen + 1) % 3;
            screen = cfg->pip_screen;
            (void)host_settings_save();
        }
        float hide_w = ImGui::CalcTextSize("Hide").x + ImGui::GetStyle().FramePadding.x * 2.0f + 4.0f;
        float hide_x = ws.x - ImGui::GetStyle().WindowPadding.x - hide_w;
        if (hide_x > ImGui::GetItemRectMax().x - wp.x + 6.0f) {
            ImGui::SameLine(hide_x);
        } else {
            ImGui::SameLine();
        }
        if (ImGui::SmallButton("Hide##pip_hide")) {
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
            ImGui::SetCursorScreenPos(ImVec2(lcd_p0.x + bx, lcd_p0.y + bt));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5.0f * pip_ui, 4.0f * pip_ui));
            if (ImGui::BeginChild("##pip_lcd",
                                  ImVec2(std::max(80.0f, lcd_w - bx * 2.0f),
                                         std::max(60.0f, lcd_h - bt - bb)),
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

void host_imgui_render(SDL_Window *window)
{
    host_pick_save_dir_pump();
    host_ow_pack_import_pump();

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

    g_last_ww = static_cast<float>(ww);
    g_last_wh = static_cast<float>(wh);
    g_pip_rect = { 0.0f, 0.0f, 0.0f, 0.0f };

    update_scale(window, cfg->ui_theme);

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
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    g_initialized = 0;
    g_applied_scale = 0.0f;
}

} // extern "C"

#endif /* HOST_IMGUI */
