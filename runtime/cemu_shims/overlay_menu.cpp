// BotWRecomp: replaces Cemu's LatteOverlay. Drawn with Cemu's ImGui pass right after the TV image
// (LatteRenderTarget_copyToBackbuffer, GPU thread): FPS HUD, floating Toast banner, and the
// Sheikah Slate Two-Column Control Center (Settings, Cheats, Real-Time Item Spawner, Virtual Amiibo).
#include <imgui.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <pthread.h>
#include <string>

#include "../src/game/cheats.h"
#include "../src/host/menu.h"
#include "../src/host/soft_keyboard.h"
#include "../src/host/touch.h"
#include "../src/host/touch_draw.h"
#include "../src/misc/amiibo.h"
#include "../src/os.h"
#include "../src/settings.h"
#include "Cafe/HW/Latte/Core/LatteOverlay.h"

void log_write(const char* fmt, ...);
extern std::atomic<uint32_t> g_last_render_passes;
extern std::atomic<uint32_t> g_last_clears;
extern std::atomic<uint32_t> g_last_cmd_bufs;
extern std::atomic<uint32_t> g_diag_inpass_copies;
extern std::atomic<uint32_t> g_diag_blit_fallbacks;
extern std::atomic<uint32_t> g_diag_clear_merged;
extern std::atomic<uint32_t> g_diag_clear_flushed;
extern std::atomic<uint32_t> g_diag_inline_bytes;
extern std::atomic<uint32_t> g_diag_pfv_promotes;
extern std::atomic<uint32_t> g_diag_pfv_inpass_blocks;
extern std::atomic<int> g_opt_inpass_copy;
extern std::atomic<int> g_opt_omit_pfv;
extern std::atomic<int> g_opt_defer_clear;
extern std::atomic<int> g_opt_inline_bytes;
extern std::atomic<int> g_pause_on_menu;
extern std::atomic<int> g_inf_amiibo;
extern "C" void botw_menu_notify_pause_changed();

namespace threads {
std::string main_wait_report();
}

namespace {
std::atomic<float> g_fps{0};
std::atomic<float> g_fg_fps{0};
std::atomic<int> g_fg_frames{0};
std::atomic<int> g_draws{0};
std::atomic<float> g_gpu_ms_f{0};
std::atomic<float> g_us_per_draw{0};

constexpr ImU32 kColObsidian  = IM_COL32(18, 22, 29, 240);
constexpr ImU32 kColSidebar   = IM_COL32(12, 15, 21, 246);
constexpr ImU32 kColCard      = IM_COL32(28, 34, 46, 225);
constexpr ImU32 kColCardSel   = IM_COL32(38, 52, 72, 242);
constexpr ImU32 kColGold      = IM_COL32(200, 168, 88, 220);
constexpr ImU32 kColGoldSoft  = IM_COL32(200, 168, 88, 85);
constexpr ImU32 kColCyan      = IM_COL32(55, 198, 244, 245);
constexpr ImU32 kColCyanDim   = IM_COL32(55, 198, 244, 58);
constexpr ImU32 kColSubText   = IM_COL32(158, 170, 188, 230);
constexpr ImU32 kColText      = IM_COL32(242, 245, 248, 250);

bool draw_toggle_pill(const char* id, bool active, float w, float h, float ui) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float hx = 10.0f * ui, hy = 8.0f * ui;
    ImGui::SetCursorScreenPos({p.x - hx, p.y - hy});
    bool clicked = ImGui::InvisibleButton(id, {w + hx * 2.0f, h + hy * 2.0f});
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 track = active ? IM_COL32(42, 168, 212, hov ? 255 : 230) : IM_COL32(58, 66, 82, hov ? 235 : 200);
    ImU32 border = active ? kColCyan : IM_COL32(115, 128, 150, 150);
    dl->AddRectFilled(p, {p.x + w, p.y + h}, track, h * 0.5f);
    dl->AddRect(p, {p.x + w, p.y + h}, border, h * 0.5f, 0, 1.2f * ui);
    float r = h * 0.38f;
    float cx = active ? (p.x + w - h * 0.5f) : (p.x + h * 0.5f);
    float cy = p.y + h * 0.5f;
    dl->AddCircleFilled({cx, cy}, r, active ? IM_COL32(246, 252, 255, 255) : IM_COL32(195, 204, 218, 235));
    return clicked;
}

void draw_amber_badge(const char* text, float ui) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 tsz = ImGui::CalcTextSize(text);
    float pad_x = 6.0f * ui;
    float bw = tsz.x + pad_x * 2.0f;
    float bh = tsz.y + 4.0f * ui;
    dl->AddRectFilled(p, {p.x + bw, p.y + bh}, IM_COL32(224, 158, 48, 52), 5.0f * ui);
    dl->AddRect(p, {p.x + bw, p.y + bh}, IM_COL32(238, 174, 68, 185), 5.0f * ui, 0, 1.0f * ui);
    dl->AddText({p.x + pad_x, p.y + 2.0f * ui}, IM_COL32(248, 198, 96, 255), text);
    ImGui::Dummy({bw, bh});
}

int draw_segmented(const char* id_prefix, int count, const char* const* labels, int active_idx, float total_w, float h, float ui) {
    int chosen = -1;
    if (count <= 0) return -1;
    float gap = 4.0f * ui;
    float bw = (total_w - gap * (count - 1)) / (float)count;
    for (int i = 0; i < count; i++) {
        if (i > 0) ImGui::SameLine(0, gap);
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::PushID(i);
        if (ImGui::InvisibleButton(id_prefix, {bw, h})) chosen = i;
        ImGui::PopID();
        bool hov = ImGui::IsItemHovered();
        bool on = (i == active_idx);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImU32 bg = on ? IM_COL32(45, 168, 214, 210) : hov ? IM_COL32(52, 62, 82, 230) : IM_COL32(34, 41, 56, 210);
        ImU32 bd = on ? kColCyan : IM_COL32(90, 102, 126, 130);
        dl->AddRectFilled(p, {p.x + bw, p.y + h}, bg, 7.0f * ui);
        dl->AddRect(p, {p.x + bw, p.y + h}, bd, 7.0f * ui, 0, 1.1f * ui);
        ImVec2 tsz = ImGui::CalcTextSize(labels[i]);
        dl->AddText({p.x + (bw - tsz.x) * 0.5f, p.y + (h - tsz.y) * 0.5f},
                    on ? IM_COL32(255, 255, 255, 255) : IM_COL32(204, 212, 224, 240), labels[i]);
    }
    return chosen;
}

bool draw_pill_btn(const char* id, const char* label, float w, float h, ImU32 bg, ImU32 border, ImU32 text_col, float ui) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, {w, h});
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 use_bg = hov ? IM_COL32(std::min(255, (int)((bg >> 0) & 0xff) + 22),
                                  std::min(255, (int)((bg >> 8) & 0xff) + 22),
                                  std::min(255, (int)((bg >> 16) & 0xff) + 22),
                                  (int)((bg >> 24) & 0xff))
                       : bg;
    dl->AddRectFilled(p, {p.x + w, p.y + h}, use_bg, 8.0f * ui);
    dl->AddRect(p, {p.x + w, p.y + h}, border, 8.0f * ui, 0, 1.2f * ui);
    ImVec2 tsz = ImGui::CalcTextSize(label);
    dl->AddText({p.x + (w - tsz.x) * 0.5f, p.y + (h - tsz.y) * 0.5f}, text_col, label);
    return clicked;
}

}  // namespace

extern "C" void botw_record_frame_gen_present() {
    g_fg_frames.fetch_add(1, std::memory_order_relaxed);
}

// Cemu's GPU thread (LatteThread), for the host loop's slow-frame sampler (window.mm).
std::atomic<pthread_t> g_gpu_thread{nullptr};

void LatteOverlay_updateStats(double fps, sint32 drawcalls, sint32 fastDrawcalls) {
    g_gpu_thread = pthread_self();  // stats are updated on the GPU thread
    g_fps = (float)fps;
    g_draws = drawcalls;
    using clock = std::chrono::steady_clock;
    static auto s_prev_tp = clock::now();
    auto now_tp = clock::now();
    double dt_s = std::chrono::duration<double>(now_tp - s_prev_tp).count();
    s_prev_tp = now_tp;
    const int fg_cnt = g_fg_frames.exchange(0, std::memory_order_relaxed);
    g_fg_fps.store((dt_s > 0.05) ? (float)((double)fg_cnt / dt_s) : 0.0f, std::memory_order_relaxed);
    uint64_t gpu_us = g_gpu_hw_time_us.exchange(0, std::memory_order_relaxed);
    double gpu_ms_f = 0.0, us_per_draw = 0.0;
    if (dt_s > 0.05 && fps > 0.5) {
        gpu_ms_f = ((double)gpu_us / 1000.0) / (fps * dt_s);
        if (drawcalls > 0) us_per_draw = (gpu_ms_f * 1000.0) / (double)drawcalls;
    }
    g_gpu_ms_f.store((float)gpu_ms_f, std::memory_order_relaxed);
    g_us_per_draw.store((float)us_per_draw, std::memory_order_relaxed);
    if (!g_boot_world_ready.load(std::memory_order_relaxed)) {
        static int s_world_ticks = 0;
        if (fps > 0.0 && drawcalls >= 600) {
            if (++s_world_ticks >= 3) {
                g_boot_world_ready.store(true, std::memory_order_release);
                log_write("fps: 3D world ready (%d draws/frame), unlocking 60 fps", drawcalls);
            }
        } else {
            s_world_ticks = 0;
        }
    }
    static int n = 0;
    if (fps > 0 && (n++ % 3) == 0) {
        log_write("[gpu] %.1f fps, %d draws/frame (%d fast), passes=%u clears=%u cbuf=%u, gpu_hw=%.2fms/f (%.2fus/d), %s lp=%d; main thread waits: %s",
                  fps, drawcalls, fastDrawcalls,
                  g_last_render_passes.load(std::memory_order_relaxed),
                  g_last_clears.load(std::memory_order_relaxed),
                  g_last_cmd_bufs.load(std::memory_order_relaxed),
                  gpu_ms_f, us_per_draw,
                  botw_thermal_state_name(botw_thermal_state()), (int)botw_low_power_mode(),
                  threads::main_wait_report().c_str());
        log_write("[diag] opt=%d%d%d%d inpass=%u blit=%u pfv=%u(inpass=%u) clrM=%u clrF=%u inline=%u",
                  g_opt_inpass_copy.load(std::memory_order_relaxed),
                  g_opt_omit_pfv.load(std::memory_order_relaxed),
                  g_opt_defer_clear.load(std::memory_order_relaxed),
                  g_opt_inline_bytes.load(std::memory_order_relaxed),
                  g_diag_inpass_copies.load(std::memory_order_relaxed),
                  g_diag_blit_fallbacks.load(std::memory_order_relaxed),
                  g_diag_pfv_promotes.load(std::memory_order_relaxed),
                  g_diag_pfv_inpass_blocks.load(std::memory_order_relaxed),
                  g_diag_clear_merged.load(std::memory_order_relaxed),
                  g_diag_clear_flushed.load(std::memory_order_relaxed),
                  g_diag_inline_bytes.load(std::memory_order_relaxed));
    }
}

void LatteOverlay_render(bool padView) {
    if (padView) return;
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    const float W = io.DisplaySize.x;
    const float H = io.DisplaySize.y;
    if (W <= 0 || H <= 0) return;

    const float ui = std::max(1.0f, H / 540.0f);
    // Font atlas is baked at 36 px (imgui_font.mm); scale relative to 36 px so Retina text is razor-sharp.
    const float font_scale = (14.5f * ui) / 36.0f;

    float px, py;
    bool down;
    menu::pointer_state(&px, &py, &down);

    static bool s_menu_was_open = false;
    static bool s_wait_release = false;
    static bool s_was_down = false;
    static bool s_drag_in_list = false;
    static bool s_drag_scrolling = false;
    static float s_drag_start_y = 0.0f;
    static float s_drag_last_y = 0.0f;
    static float s_scroll_delta = 0.0f;
    static float s_scroll_vel = 0.0f;
    static ImVec2 s_list_min{0, 0}, s_list_max{0, 0};

    const bool menu_open = menu::is_open();
    const bool kb_active = swkbd_ui_active() != 0;
    if (!menu_open || kb_active) {
        s_menu_was_open = false;
        s_wait_release = false;
        s_was_down = s_drag_in_list = s_drag_scrolling = false;
        s_scroll_delta = s_scroll_vel = 0.0f;
        io.AddMousePosEvent(kb_active ? -1.0f : px, kb_active ? -1.0f : py);
        io.AddMouseButtonEvent(0, kb_active ? false : down);
    } else {
        if (!s_menu_was_open) {
            s_menu_was_open = true;
            if (down) s_wait_release = true;
        }
        if (s_wait_release) {
            if (!down) s_wait_release = false;
            s_was_down = false;
            io.AddMousePosEvent(-1.0f, -1.0f);
            io.AddMouseButtonEvent(0, false);
        } else {
            bool suppress_click = false;
            if (down && !s_was_down) {
                s_drag_in_list = (px >= s_list_min.x && px <= s_list_max.x && py >= s_list_min.y && py <= s_list_max.y);
                s_drag_scrolling = false;
                s_drag_start_y = py;
                s_drag_last_y = py;
                if (s_drag_in_list) s_scroll_vel = 0.0f;
            } else if (down && s_was_down && s_drag_in_list) {
                const float dy = py - s_drag_last_y;
                s_drag_last_y = py;
                if (!s_drag_scrolling && std::fabs(py - s_drag_start_y) > 15.0f * ui) {
                    s_drag_scrolling = true;
                }
                if (s_drag_scrolling) {
                    s_scroll_delta -= dy;
                    s_scroll_vel = -dy;
                    suppress_click = true;
                }
            } else if (!down) {
                if (s_was_down && s_drag_scrolling) suppress_click = true;
                s_drag_in_list = false;
                s_drag_scrolling = false;
                if (std::fabs(s_scroll_vel) > 0.35f) {
                    s_scroll_delta += s_scroll_vel;
                    s_scroll_vel *= 0.86f;
                } else {
                    s_scroll_vel = 0.0f;
                }
            }
            s_was_down = down;
            if (suppress_click) {
                io.AddMousePosEvent(-1.0f, -1.0f);
                io.AddMouseButtonEvent(0, false);
            } else {
                io.AddMousePosEvent(px, py);
                io.AddMouseButtonEvent(0, down);
            }
        }
    }

    const ImGuiWindowFlags overlay = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;

    // 1. FPS / GPU / Thermal corner HUD
    const int show_mode = settings::get().show_fps;
    if (show_mode > 0) {
        float sl, st, sr, sb;
        menu::safe_area(&sl, &st, &sr, &sb);
        ImVec2 pos{W - sr - 16 * ui, st + 12 * ui}, pivot{1.0f, 0.0f};
        const touch::DrawState ts = touch::draw_state();
        if (ts.visible && !ts.collapsed && ts.w > 0)
            for (const touch::DrawItem& it : ts.items)
                if (it.shape == touch::DrawItem::kMenu) {
                    const float k = W / ts.w;
                    pos = {it.x * k, (it.y + it.r + 10 * ts.u) * k}, pivot = {0.5f, 0.0f};
                }
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
        ImGui::SetNextWindowBgAlpha(0.58f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * ui);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f * ui, 5.0f * ui});
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.86f, 0.71f, 0.34f, 0.35f));
        if (ImGui::Begin("##fps", nullptr, overlay | ImGuiWindowFlags_NoInputs)) {
            ImGui::SetWindowFontScale(font_scale * 0.90f);
            const float base_fps = g_fps.load(std::memory_order_relaxed);
            const float fg_fps = g_fg_fps.load(std::memory_order_relaxed);
            if (settings::get().frame_gen != 0 || fg_fps >= 0.5f) {
                ImGui::Text("%.0f FPS (原%.0f+插%.0f)  ·  %d Draws",
                            (double)(base_fps + fg_fps), (double)base_fps, (double)fg_fps, (int)g_draws);
            } else {
                ImGui::Text("%.0f FPS  ·  %d Draws", (double)base_fps, (int)g_draws);
            }
            if (show_mode >= 2) {
                const float gpu_ms = g_gpu_ms_f.load(std::memory_order_relaxed);
                const float us_d = g_us_per_draw.load(std::memory_order_relaxed);
                const int draws = g_draws.load(std::memory_order_relaxed);
                const char* gpu_state = "";
                ImVec4 gpu_col(0.75f, 0.78f, 0.82f, 1.0f);
                if (draws >= 2500 && us_d > 0.0f) {
                    if (us_d <= 3.85f) {
                        gpu_state = "(满速)";
                        gpu_col = ImVec4(0.45f, 0.92f, 0.55f, 1.0f);
                    } else if (us_d <= 4.65f) {
                        gpu_state = "(轻度降频)";
                        gpu_col = ImVec4(0.98f, 0.85f, 0.35f, 1.0f);
                    } else {
                        gpu_state = "(降频)";
                        gpu_col = ImVec4(1.00f, 0.35f, 0.25f, 1.0f);
                    }
                }
                ImGui::SameLine(0, 8.0f * ui);
                ImGui::TextColored(gpu_col, "GPU:%.1fms%s%s", (double)gpu_ms, gpu_state,
                                   botw_low_power_mode() ? " [省电]" : "");
            }
        }
        ImGui::End();
        ImGui::PopStyleColor(1);
        ImGui::PopStyleVar(2);
    }

    // 2. Touch virtual pad (when menu closed)
    menu::View v = menu::view();
    if (!v.open) touch::draw();

    // 3. Sheikah Slate Two-Column Control Center
    if (v.open) {
        // Poll custom actor keyboard if we are inside Custom Actor sub-tab
        if (v.tab == menu::kTabItems && v.subtab == 6) {
            int kr = swkbd_ui_poll();
            if (kr == 1) {
                char buf[128] = {};
                swkbd_ui_text(buf, sizeof(buf));
                swkbd_ui_reset_result();
                if (buf[0]) {
                    cheats::queue_spawn_item(buf, buf, menu::item_qty_value(), 0, v.item_mod);
                }
            } else if (kr == -1) {
                swkbd_ui_reset_result();
            }
        }

        float sl, st, sr, sb;
        menu::safe_area(&sl, &st, &sr, &sb);
        const float avail_w = std::max(360.0f, W - sl - sr);
        const float avail_h = std::max(280.0f, H - st - sb);
        const float win_w = std::min(avail_w * 0.92f, 980.0f * ui);
        const float win_h = std::min(avail_h * 0.88f, 500.0f * ui);
        const float win_x = sl + (avail_w - win_w) * 0.5f;
        const float win_y = st + (avail_h - win_h) * 0.5f;

        // Dimmed backdrop behind card
        ImDrawList* bg_dl = ImGui::GetBackgroundDrawList();
        bg_dl->AddRectFilled({0, 0}, {W, H}, IM_COL32(6, 9, 14, 150));

        ImGui::SetNextWindowPos({win_x, win_y}, ImGuiCond_Always);
        ImGui::SetNextWindowSize({win_w, win_h}, ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16.0f * ui);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f * ui);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(kColObsidian));
        ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(kColGold));

        float close_rect_norm[4] = {0, 0, 0, 0};
        ImGuiWindowFlags main_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
                                      ImGuiWindowFlags_NoScrollWithMouse;
        if (ImGui::Begin("##sheikah_cc", nullptr, main_flags)) {
            ImGui::SetWindowFontScale(font_scale);
            const float side_w = std::round(win_w * 0.23f);
            const float pad = 14.0f * ui;

            // --- Left Sidebar ---
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::ColorConvertU32ToFloat4(kColSidebar));
            if (ImGui::BeginChild("##sidebar", {side_w, win_h}, false, ImGuiWindowFlags_NoScrollbar)) {
                ImDrawList* sdl = ImGui::GetWindowDrawList();
                ImVec2 sp = ImGui::GetWindowPos();
                sdl->AddLine({sp.x + side_w - 1.0f, sp.y + 10.0f * ui},
                             {sp.x + side_w - 1.0f, sp.y + win_h - 10.0f * ui},
                             kColGoldSoft, 1.0f * ui);

                ImGui::SetCursorPos({pad, pad});
                ImGui::SetWindowFontScale(font_scale * 1.15f);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColGold), "塞尔达 控制台");
                ImGui::SetWindowFontScale(font_scale * 0.85f);
                ImGui::SetCursorPosX(pad);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColSubText), "希卡石板中心");
                ImGui::SetWindowFontScale(font_scale);
                ImGui::Dummy({1, 6.0f * ui});

                struct TabDef { const char* title; const char* tag; };
                const TabDef kTabs[menu::kTabCount] = {
                    {"画面与性能", "画质"},
                    {"操控与触屏", "操控"},
                    {"金手指",     "修改"},
                    {"物品添加",   "背包"},
                    {"虚拟 Amiibo","NFC"},
                };
                const float btn_w = side_w - pad * 2.0f;
                const float btn_h = 36.0f * ui;
                for (int i = 0; i < menu::kTabCount; i++) {
                    ImGui::SetCursorPosX(pad);
                    ImVec2 tp = ImGui::GetCursorScreenPos();
                    ImGui::PushID(100 + i);
                    if (ImGui::InvisibleButton("##tab", {btn_w, btn_h})) menu::set_tab(i);
                    ImGui::PopID();
                    bool on = (v.tab == i);
                    bool hov = ImGui::IsItemHovered();
                    if (on || hov) {
                        sdl->AddRectFilled(tp, {tp.x + btn_w, tp.y + btn_h},
                                           on ? kColCyanDim : IM_COL32(255, 255, 255, 16), 9.0f * ui);
                    }
                    if (on) {
                        sdl->AddRect(tp, {tp.x + btn_w, tp.y + btn_h}, kColCyan, 9.0f * ui, 0, 1.2f * ui);
                        sdl->AddRectFilled({tp.x + 2.0f * ui, tp.y + 7.0f * ui},
                                           {tp.x + 5.0f * ui, tp.y + btn_h - 7.0f * ui}, kColCyan, 2.0f * ui);
                    }
                    ImVec2 tsz = ImGui::CalcTextSize(kTabs[i].title);
                    sdl->AddText({tp.x + 12.0f * ui, tp.y + (btn_h - tsz.y) * 0.5f},
                                 on ? kColText : IM_COL32(198, 208, 222, 235), kTabs[i].title);
                    ImGui::Dummy({1, 3.0f * ui});
                }

                // Bottom quick pause toggle & Close button anchored at bottom of sidebar
                const float bottom_y = win_h - 86.0f * ui;
                if (ImGui::GetCursorPosY() < bottom_y) ImGui::SetCursorPosY(bottom_y);

                ImGui::SetCursorPosX(pad);
                bool paused_cfg = (g_pause_on_menu.load(std::memory_order_relaxed) != 0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColSubText), "开菜单暂停");
                ImGui::SameLine(side_w - pad - 40.0f * ui);
                if (draw_toggle_pill("##side_pause", paused_cfg, 40.0f * ui, 22.0f * ui, ui)) {
                    Settings s = settings::get();
                    s.pause_on_menu = paused_cfg ? 0 : 1;
                    settings::set(s);
                    botw_menu_notify_pause_changed();
                }

                ImGui::Dummy({1, 4.0f * ui});
                ImGui::SetCursorPosX(pad);
                ImVec2 cp = ImGui::GetCursorScreenPos();
                const float ch = 34.0f * ui;
                close_rect_norm[0] = cp.x / W;
                close_rect_norm[1] = cp.y / H;
                close_rect_norm[2] = (cp.x + btn_w) / W;
                close_rect_norm[3] = (cp.y + ch) / H;
                if (draw_pill_btn("##close_menu", "关闭菜单", btn_w, ch,
                                  IM_COL32(46, 34, 34, 225), IM_COL32(220, 110, 95, 190),
                                  IM_COL32(255, 206, 198, 255), ui)) {
                    menu::close();
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();

            // --- Right Content Area ---
            ImGui::SameLine(0, 0);
            const float right_w = win_w - side_w;
            if (ImGui::BeginChild("##content_wrap", {right_w, win_h}, false,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
                const float hdr_h = 42.0f * ui;
                const char* kTabHeaders[menu::kTabCount] = {
                    "画面与性能", "操控与触屏", "内置金手指", "实时物品添加", "虚拟 Amiibo 刷取"
                };
                ImDrawList* rdl = ImGui::GetWindowDrawList();
                ImVec2 rp = ImGui::GetWindowPos();
                rdl->AddLine({rp.x + pad, rp.y + hdr_h}, {rp.x + right_w - pad, rp.y + hdr_h},
                             IM_COL32(255, 255, 255, 26), 1.0f * ui);

                ImGui::SetCursorPos({pad, 11.0f * ui});
                ImGui::SetWindowFontScale(font_scale * 1.12f);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColText), "%s", kTabHeaders[v.tab]);
                ImGui::SetWindowFontScale(font_scale * 0.82f);
                const char* hint_str = "LB/RB 切页 · A 确认 · B 关闭";
                ImVec2 hsz = ImGui::CalcTextSize(hint_str);
                ImGui::SameLine(right_w - pad - hsz.x);
                ImGui::SetCursorPosY(14.0f * ui);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColSubText), "%s", hint_str);
                ImGui::SetWindowFontScale(font_scale);

                // Scrollable Body
                ImGui::SetCursorPos({0, hdr_h + 2.0f * ui});
                const float body_h = win_h - hdr_h - 4.0f * ui;
                if (ImGui::BeginChild("##body", {right_w, body_h}, false, ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
                    s_list_min = ImGui::GetWindowPos();
                    s_list_max = {s_list_min.x + ImGui::GetWindowSize().x, s_list_min.y + ImGui::GetWindowSize().y};
                    if (s_scroll_delta != 0.0f) {
                        float next_y = std::clamp(ImGui::GetScrollY() + s_scroll_delta, 0.0f, ImGui::GetScrollMaxY());
                        ImGui::SetScrollY(next_y);
                        s_scroll_delta = 0.0f;
                    }
                    bool do_scroll_here = menu::consume_scroll_request();

                    const float content_w = ImGui::GetContentRegionAvail().x - pad * 2.0f;
                    ImGui::SetCursorPos({pad, 10.0f * ui});

                    if (v.tab == menu::kTabGfx) {
                        // 3 Quick Presets at top of Graphics tab
                        const char* preset_names[3] = {"省电续航 · 30帧", "均衡畅玩 · 60帧", "极清通透 · 去雾"};
                        const char* preset_sub[3] = {"0.8x · 低草 · 自动超分", "1.0x · 原生草地 · 自动", "1.0x · 必开MFX · 清除远景雾"};
                        float pw = (content_w - 16.0f * ui) / 3.0f;
                        float ph = 52.0f * ui;
                        for (int p = 0; p < 3; p++) {
                            if (p > 0) ImGui::SameLine(0, 8.0f * ui);
                            ImVec2 bp = ImGui::GetCursorScreenPos();
                            ImGui::PushID(200 + p);
                            if (ImGui::InvisibleButton("##preset", {pw, ph})) menu::apply_gfx_preset(p);
                            ImGui::PopID();
                            bool hov = ImGui::IsItemHovered();
                            ImDrawList* bdl = ImGui::GetWindowDrawList();
                            bdl->AddRectFilled(bp, {bp.x + pw, bp.y + ph},
                                               hov ? IM_COL32(42, 54, 74, 240) : IM_COL32(28, 36, 50, 225), 10.0f * ui);
                            bdl->AddRect(bp, {bp.x + pw, bp.y + ph}, kColGoldSoft, 10.0f * ui, 0, 1.1f * ui);
                            bdl->AddText({bp.x + 10.0f * ui, bp.y + 8.0f * ui}, kColGold, preset_names[p]);
                            ImGui::SetWindowFontScale(font_scale * 0.80f);
                            bdl->AddText({bp.x + 10.0f * ui, bp.y + 29.0f * ui}, kColSubText, preset_sub[p]);
                            ImGui::SetWindowFontScale(font_scale);
                        }
                        ImGui::Dummy({1, 8.0f * ui});
                    }

                    if (v.tab == menu::kTabGfx || v.tab == menu::kTabControls || v.tab == menu::kTabCheats) {
                        const int total_rows = (int)v.rows.size();
                        if (v.tab == menu::kTabCheats) {
                            // 2-column switch cards for indices 0..10 (first 11 items), then Quick Actions bar at bottom
                            const int n_switches = std::min(total_rows, 11);
                            const float col_gap = 10.0f * ui;
                            const float cw = (content_w - col_gap) * 0.5f;
                            const float ch = 64.0f * ui;
                            for (int i = 0; i < n_switches; i++) {
                                const auto& row = v.rows[i];
                                int col = i % 2;
                                if (col == 0) ImGui::SetCursorPosX(pad);
                                else ImGui::SameLine(0, col_gap);

                                ImVec2 cp = ImGui::GetCursorScreenPos();
                                bool sel = (i == v.cursor);
                                if (sel && do_scroll_here) ImGui::SetScrollHereY(0.5f);

                                ImDrawList* cdl = ImGui::GetWindowDrawList();
                                cdl->AddRectFilled(cp, {cp.x + cw, cp.y + ch}, sel ? kColCardSel : kColCard, 10.0f * ui);
                                cdl->AddRect(cp, {cp.x + cw, cp.y + ch},
                                             sel ? kColGold : (row.active ? kColCyanDim : IM_COL32(255, 255, 255, 24)),
                                             10.0f * ui, 0, sel ? 1.5f * ui : 1.0f * ui);

                                // Text + subtitle on left, control on right
                                cdl->AddText({cp.x + 12.0f * ui, cp.y + 9.0f * ui}, kColText, row.label.c_str());
                                ImGui::SetWindowFontScale(font_scale * 0.78f);
                                cdl->AddText({cp.x + 12.0f * ui, cp.y + 34.0f * ui}, kColSubText, row.hint.c_str());
                                ImGui::SetWindowFontScale(font_scale);

                                ImGui::PushID(300 + i);
                                if (row.kind == menu::Row::kToggle) {
                                    ImGui::SetCursorScreenPos({cp.x + cw - 54.0f * ui, cp.y + (ch - 24.0f * ui) * 0.5f});
                                    if (draw_toggle_pill("##tog", row.active, 42.0f * ui, 24.0f * ui, ui))
                                        menu::click(i, 0);
                                } else if (row.kind == menu::Row::kSegmented) {
                                    float sw = 128.0f * ui;
                                    ImGui::SetCursorScreenPos({cp.x + cw - sw - 10.0f * ui, cp.y + (ch - 26.0f * ui) * 0.5f});
                                    int picked = draw_segmented("##seg", row.seg_count, row.seg_labels, row.seg_idx, sw, 26.0f * ui, ui);
                                    if (picked >= 0) menu::click(i, 100 + picked);
                                }
                                ImGui::PopID();

                                if (col == 1 || i + 1 == n_switches) {
                                    ImGui::SetCursorScreenPos({cp.x, cp.y + ch});
                                    ImGui::Dummy({1, 8.0f * ui});
                                }
                            }

                            // Bottom 1-click Action Buttons (indices 11..16)
                            ImGui::SetCursorPosX(pad);
                            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColGold), "即时生效操作");
                            ImGui::Dummy({1, 4.0f * ui});
                            const int act_start = 11;
                            const int act_count = total_rows - act_start;
                            const float gap = 8.0f * ui;
                            const float abw = (content_w - gap * 2.0f) / 3.0f;
                            const float abh = 36.0f * ui;
                            for (int a = 0; a < act_count; a++) {
                                int idx = act_start + a;
                                int acol = a % 3;
                                if (acol == 0) ImGui::SetCursorPosX(pad);
                                else ImGui::SameLine(0, gap);
                                bool sel = (idx == v.cursor);
                                if (sel && do_scroll_here) ImGui::SetScrollHereY(0.5f);
                                ImGui::PushID(400 + a);
                                if (draw_pill_btn("##act", v.rows[idx].label.c_str(), abw, abh,
                                                  sel ? IM_COL32(72, 58, 28, 245) : IM_COL32(42, 37, 26, 230),
                                                  sel ? IM_COL32(255, 220, 120, 255) : kColGold,
                                                  IM_COL32(248, 224, 152, 255), ui)) {
                                    menu::click(idx, 0);
                                }
                                ImGui::PopID();
                                if (acol == 2 || a + 1 == act_count) ImGui::Dummy({1, 6.0f * ui});
                            }
                        } else {
                            // Settings rows (Graphics or Controls)
                            const float rh = 56.0f * ui;
                            for (int i = 0; i < total_rows; i++) {
                                if (v.tab == menu::kTabGfx && i == 12) {
                                    // Live diagnostic monitor banner right above the 4 Opt switches
                                    ImGui::Dummy({1, 4.0f * ui});
                                    ImGui::SetCursorPosX(pad);
                                    ImVec2 dp = ImGui::GetCursorScreenPos();
                                    const float dh = 46.0f * ui;
                                    ImDrawList* ddl = ImGui::GetWindowDrawList();
                                    ddl->AddRectFilled(dp, {dp.x + content_w, dp.y + dh}, IM_COL32(22, 34, 44, 235), 9.0f * ui);
                                    ddl->AddRect(dp, {dp.x + content_w, dp.y + dh}, kColCyanDim, 9.0f * ui, 0, 1.1f * ui);
                                    char dline1[160], dline2[160];
                                    snprintf(dline1, sizeof(dline1),
                                             "实时渲染监测  ·  Pass:%u  |  GPU:%.1fms (%.1f FPS)  |  PFV升格:%u (Pass内:%u)",
                                             g_last_render_passes.load(std::memory_order_relaxed),
                                             (double)g_gpu_ms_f.load(std::memory_order_relaxed),
                                             (double)g_fps.load(std::memory_order_relaxed),
                                             g_diag_pfv_promotes.load(std::memory_order_relaxed),
                                             g_diag_pfv_inpass_blocks.load(std::memory_order_relaxed));
                                    snprintf(dline2, sizeof(dline2),
                                             "Pass内拷贝:%u/Blit:%u  |  Clear合并:%u/刷新:%u  |  内联Uniform:%u",
                                             g_diag_inpass_copies.load(std::memory_order_relaxed),
                                             g_diag_blit_fallbacks.load(std::memory_order_relaxed),
                                             g_diag_clear_merged.load(std::memory_order_relaxed),
                                             g_diag_clear_flushed.load(std::memory_order_relaxed),
                                             g_diag_inline_bytes.load(std::memory_order_relaxed));
                                    ImGui::SetWindowFontScale(font_scale * 0.80f);
                                    ddl->AddText({dp.x + 12.0f * ui, dp.y + 6.0f * ui}, kColCyan, dline1);
                                    ddl->AddText({dp.x + 12.0f * ui, dp.y + 25.0f * ui}, kColSubText, dline2);
                                    ImGui::SetWindowFontScale(font_scale);
                                    ImGui::SetCursorScreenPos({dp.x, dp.y + dh});
                                    ImGui::Dummy({1, 6.0f * ui});
                                }
                                const auto& row = v.rows[i];
                                ImGui::SetCursorPosX(pad);
                                ImVec2 rp2 = ImGui::GetCursorScreenPos();
                                bool sel = (i == v.cursor);
                                if (sel && do_scroll_here) ImGui::SetScrollHereY(0.5f);

                                ImDrawList* rdl2 = ImGui::GetWindowDrawList();
                                rdl2->AddRectFilled(rp2, {rp2.x + content_w, rp2.y + rh}, sel ? kColCardSel : kColCard, 10.0f * ui);
                                rdl2->AddRect(rp2, {rp2.x + content_w, rp2.y + rh},
                                              sel ? kColGold : IM_COL32(255, 255, 255, 22),
                                              10.0f * ui, 0, sel ? 1.5f * ui : 1.0f * ui);

                                rdl2->AddText({rp2.x + 14.0f * ui, rp2.y + 8.0f * ui}, kColText, row.label.c_str());
                                if (row.restart_badge) {
                                    ImVec2 lsz = ImGui::CalcTextSize(row.label.c_str());
                                    ImGui::SetWindowFontScale(font_scale * 0.75f);
                                    ImGui::SetCursorScreenPos({rp2.x + 22.0f * ui + lsz.x, rp2.y + 7.0f * ui});
                                    draw_amber_badge("需重启", ui);
                                    ImGui::SetWindowFontScale(font_scale);
                                }
                                ImGui::SetWindowFontScale(font_scale * 0.80f);
                                rdl2->AddText({rp2.x + 14.0f * ui, rp2.y + 32.0f * ui}, kColSubText, row.hint.c_str());
                                ImGui::SetWindowFontScale(font_scale);

                                ImGui::PushID(500 + i);
                                if (row.kind == menu::Row::kToggle) {
                                    ImGui::SetCursorScreenPos({rp2.x + content_w - 58.0f * ui, rp2.y + (rh - 24.0f * ui) * 0.5f});
                                    if (draw_toggle_pill("##tog", row.active, 44.0f * ui, 24.0f * ui, ui))
                                        menu::click(i, 0);
                                } else if (row.kind == menu::Row::kSegmented) {
                                    float sw = std::min(content_w * 0.44f, 220.0f * ui);
                                    ImGui::SetCursorScreenPos({rp2.x + content_w - sw - 12.0f * ui, rp2.y + (rh - 28.0f * ui) * 0.5f});
                                    int picked = draw_segmented("##seg", row.seg_count, row.seg_labels, row.seg_idx, sw, 28.0f * ui, ui);
                                    if (picked >= 0) menu::click(i, 100 + picked);
                                } else if (row.kind == menu::Row::kAction) {
                                    float aw = 108.0f * ui;
                                    ImGui::SetCursorScreenPos({rp2.x + content_w - aw - 12.0f * ui, rp2.y + (rh - 30.0f * ui) * 0.5f});
                                    if (draw_pill_btn("##act_gfx", row.value.c_str(), aw, 30.0f * ui,
                                                      IM_COL32(60, 48, 22, 235), kColGold,
                                                      IM_COL32(252, 226, 146, 255), ui))
                                        menu::click(i, 0);
                                } else {
                                    // Stepper: [-] value [+]
                                    float sw = 152.0f * ui;
                                    float bx = rp2.x + content_w - sw - 12.0f * ui;
                                    float by = rp2.y + (rh - 28.0f * ui) * 0.5f;
                                    float bw = 32.0f * ui;
                                    ImGui::SetCursorScreenPos({bx, by});
                                    if (draw_pill_btn("##m", "-", bw, 28.0f * ui, IM_COL32(42, 50, 66, 230),
                                                      IM_COL32(120, 134, 158, 130), kColText, ui))
                                        menu::click(i, -1);
                                    ImVec2 vsz = ImGui::CalcTextSize(row.value.c_str());
                                    rdl2->AddText({bx + bw + (sw - bw * 2.0f - vsz.x) * 0.5f, by + (28.0f * ui - vsz.y) * 0.5f},
                                                  kColCyan, row.value.c_str());
                                    ImGui::SetCursorScreenPos({bx + sw - bw, by});
                                    if (draw_pill_btn("##p", "+", bw, 28.0f * ui, IM_COL32(42, 50, 66, 230),
                                                      IM_COL32(120, 134, 158, 130), kColText, ui))
                                        menu::click(i, +1);
                                }
                                ImGui::PopID();

                                ImGui::SetCursorScreenPos({rp2.x, rp2.y + rh});
                                ImGui::Dummy({1, 6.0f * ui});
                            }
                        }
                    } else if (v.tab == menu::kTabItems) {
                        // Category Sub-tab Bar
                        const char* kCats[7] = {"武器", "弓箭", "盾牌", "箭矢", "防具", "素材", "自定义"};
                        ImGui::SetCursorPosX(pad);
                        int picked_cat = draw_segmented("##cat", 7, kCats, v.subtab, content_w, 30.0f * ui, ui);
                        if (picked_cat >= 0) menu::set_subtab(picked_cat);
                        ImGui::Dummy({1, 8.0f * ui});

                        // Modifier / Quantity Bar
                        if (v.subtab <= 2 || v.subtab == 6) {
                            const char* kMods[4] = {"无词条", "攻击/防御+", "耐久+", "五连发(弓)"};
                            ImGui::SetCursorPosX(pad);
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColSubText), "装备词条:");
                            ImGui::SameLine(0, 10.0f * ui);
                            float mw = ImGui::GetContentRegionAvail().x - pad;
                            int picked_mod = draw_segmented("##mod", 4, kMods, v.item_mod, mw, 26.0f * ui, ui);
                            if (picked_mod >= 0) menu::set_item_mod(picked_mod);
                            ImGui::Dummy({1, 8.0f * ui});
                        }
                        if (v.subtab == 3 || v.subtab == 5 || v.subtab == 6) {
                            const char* kQtys[3] = {"数量 x10", "数量 x50", "数量 x99"};
                            ImGui::SetCursorPosX(pad);
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kColSubText), "堆叠数量:");
                            ImGui::SameLine(0, 10.0f * ui);
                            float qw = ImGui::GetContentRegionAvail().x - pad;
                            int picked_qty = draw_segmented("##qty", 3, kQtys, v.item_qty_idx, qw, 26.0f * ui, ui);
                            if (picked_qty >= 0) menu::set_item_qty_idx(picked_qty);
                            ImGui::Dummy({1, 8.0f * ui});
                        }

                        if (v.subtab == 6) {
                            ImGui::SetCursorPosX(pad);
                            ImVec2 cp = ImGui::GetCursorScreenPos();
                            float ch = 136.0f * ui;
                            ImDrawList* cdl = ImGui::GetWindowDrawList();
                            cdl->AddRectFilled(cp, {cp.x + content_w, cp.y + ch}, kColCard, 12.0f * ui);
                            cdl->AddRect(cp, {cp.x + content_w, cp.y + ch}, kColGoldSoft, 12.0f * ui, 0, 1.2f * ui);
                            cdl->AddText({cp.x + 16.0f * ui, cp.y + 14.0f * ui}, kColText, "输入任意 BotW Actor ID 实时生成物品");
                            ImGui::SetWindowFontScale(font_scale * 0.85f);
                            cdl->AddText({cp.x + 16.0f * ui, cp.y + 42.0f * ui}, kColSubText,
                                         "支持大小写与下划线，例如: Weapon_Sword_070 / Armor_048_Head / Item_Ore_J");
                            ImGui::SetWindowFontScale(font_scale);
                            ImGui::SetCursorScreenPos({cp.x + 16.0f * ui, cp.y + 78.0f * ui});
                            if (draw_pill_btn("##open_swkbd", "打开虚拟键盘输入 Actor ID", 240.0f * ui, 38.0f * ui,
                                              IM_COL32(42, 168, 212, 220), kColCyan, IM_COL32(255, 255, 255, 255), ui)) {
                                menu::open_custom_item_keyboard();
                            }
                            ImGui::SetCursorScreenPos({cp.x, cp.y + ch});
                            ImGui::Dummy({1, 8.0f * ui});
                        } else {
                            const int n_cards = cheats::item_count_in_category(v.subtab);
                            const float col_gap = 10.0f * ui;
                            const float cw = (content_w - col_gap) * 0.5f;
                            const float ch = 64.0f * ui;
                            for (int i = 0; i < n_cards; i++) {
                                int cat_idx = cheats::item_index_in_category(v.subtab, i);
                                const auto& item = cheats::item_at(cat_idx);
                                int col = i % 2;
                                if (col == 0) ImGui::SetCursorPosX(pad);
                                else ImGui::SameLine(0, col_gap);

                                ImVec2 cp = ImGui::GetCursorScreenPos();
                                bool sel = (i == v.cursor);
                                if (sel && do_scroll_here) ImGui::SetScrollHereY(0.5f);

                                ImDrawList* cdl = ImGui::GetWindowDrawList();
                                cdl->AddRectFilled(cp, {cp.x + cw, cp.y + ch}, sel ? kColCardSel : kColCard, 10.0f * ui);
                                cdl->AddRect(cp, {cp.x + cw, cp.y + ch},
                                             sel ? kColGold : IM_COL32(255, 255, 255, 24),
                                             10.0f * ui, 0, sel ? 1.5f * ui : 1.0f * ui);

                                cdl->AddText({cp.x + 12.0f * ui, cp.y + 10.0f * ui}, kColText, item.name);
                                ImGui::SetWindowFontScale(font_scale * 0.78f);
                                cdl->AddText({cp.x + 12.0f * ui, cp.y + 36.0f * ui}, kColSubText, item.actor_id);
                                ImGui::SetWindowFontScale(font_scale);

                                ImGui::PushID(700 + i);
                                ImGui::SetCursorScreenPos({cp.x + cw - 78.0f * ui, cp.y + (ch - 32.0f * ui) * 0.5f});
                                if (draw_pill_btn("##add", "+ 添加", 66.0f * ui, 32.0f * ui,
                                                  IM_COL32(45, 168, 214, 215), kColCyan,
                                                  IM_COL32(255, 255, 255, 255), ui)) {
                                    menu::trigger_item_card(i);
                                }
                                ImGui::PopID();

                                if (col == 1 || i + 1 == n_cards) {
                                    ImGui::SetCursorScreenPos({cp.x, cp.y + ch});
                                    ImGui::Dummy({1, 8.0f * ui});
                                }
                            }
                        }
                    } else if (v.tab == menu::kTabAmiibo) {
                        // Top bar: Infinite Amiibo switch
                        ImGui::SetCursorPosX(pad);
                        ImVec2 bp = ImGui::GetCursorScreenPos();
                        float bh = 52.0f * ui;
                        ImDrawList* bdl = ImGui::GetWindowDrawList();
                        bdl->AddRectFilled(bp, {bp.x + content_w, bp.y + bh}, kColCard, 10.0f * ui);
                        bdl->AddRect(bp, {bp.x + content_w, bp.y + bh}, kColGoldSoft, 10.0f * ui, 0, 1.0f * ui);
                        bdl->AddText({bp.x + 14.0f * ui, bp.y + 8.0f * ui}, kColText, "解除每日同款 Amiibo 一次限制");
                        ImGui::SetWindowFontScale(font_scale * 0.80f);
                        bdl->AddText({bp.x + 14.0f * ui, bp.y + 30.0f * ui}, kColSubText, "游戏中先切换希卡之石 Amiibo 符文，再点选下方卡片");
                        ImGui::SetWindowFontScale(font_scale);
                        bool inf_a = g_inf_amiibo.load(std::memory_order_relaxed) != 0;
                        ImGui::SetCursorScreenPos({bp.x + content_w - 58.0f * ui, bp.y + (bh - 24.0f * ui) * 0.5f});
                        if (draw_toggle_pill("##inf_amiibo", inf_a, 44.0f * ui, 24.0f * ui, ui)) {
                            Settings s = settings::get();
                            s.inf_amiibo = inf_a ? 0 : 1;
                            settings::set(s);
                        }
                        ImGui::SetCursorScreenPos({bp.x, bp.y + bh});
                        ImGui::Dummy({1, 8.0f * ui});

                        const int acnt = amiibo::count();
                        const float col_gap = 10.0f * ui;
                        const float cw = (content_w - col_gap) * 0.5f;
                        const float ch = 64.0f * ui;
                        for (int i = 0; i < acnt; i++) {
                            const auto& pr = amiibo::preset(i);
                            int col = i % 2;
                            if (col == 0) ImGui::SetCursorPosX(pad);
                            else ImGui::SameLine(0, col_gap);

                            ImVec2 cp = ImGui::GetCursorScreenPos();
                            bool sel = (i == v.cursor);
                            if (sel && do_scroll_here) ImGui::SetScrollHereY(0.5f);

                            ImDrawList* cdl = ImGui::GetWindowDrawList();
                            cdl->AddRectFilled(cp, {cp.x + cw, cp.y + ch}, sel ? kColCardSel : kColCard, 10.0f * ui);
                            cdl->AddRect(cp, {cp.x + cw, cp.y + ch},
                                         sel ? kColGold : (pr.wolf_link_20 ? IM_COL32(200, 168, 88, 90) : IM_COL32(255, 255, 255, 24)),
                                         10.0f * ui, 0, sel ? 1.5f * ui : 1.0f * ui);
                            cdl->AddText({cp.x + 12.0f * ui, cp.y + 10.0f * ui}, pr.wolf_link_20 ? kColGold : kColText, pr.name);
                            ImGui::SetWindowFontScale(font_scale * 0.80f);
                            cdl->AddText({cp.x + 12.0f * ui, cp.y + 35.0f * ui}, kColSubText, pr.reward_hint);
                            ImGui::SetWindowFontScale(font_scale);

                            ImGui::PushID(900 + i);
                            ImGui::SetCursorScreenPos({cp.x + cw - 82.0f * ui, cp.y + (ch - 32.0f * ui) * 0.5f});
                            if (draw_pill_btn("##scan", "立即刷取", 70.0f * ui, 32.0f * ui,
                                              IM_COL32(60, 48, 22, 235), kColGold,
                                              IM_COL32(252, 226, 146, 255), ui)) {
                                menu::trigger_amiibo_card(i);
                            }
                            ImGui::PopID();

                            if (col == 1 || i + 1 == acnt) {
                                ImGui::SetCursorScreenPos({cp.x, cp.y + ch});
                                ImGui::Dummy({1, 8.0f * ui});
                            }
                        }
                    }

                    ImGui::Dummy({1, 8.0f * ui});
                }
                ImGui::EndChild();
            }
            ImGui::EndChild();
        }
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);

        const float panel_norm[4] = {win_x / W, win_y / H, (win_x + win_w) / W, (win_y + win_h) / H};
        menu::set_rects(panel_norm, close_rect_norm);
    }

    // 4. Floating Toast banner (drawn above panel/game)
    std::string toast_msg;
    float toast_alpha = 0.0f;
    if (cheats::get_active_toast(toast_msg, toast_alpha)) {
        ImDrawList* fdl = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        float fs = 16.0f * ui;
        ImVec2 tsz = font->CalcTextSizeA(fs, W * 0.8f, 0.0f, toast_msg.c_str());
        float bw = tsz.x + 32.0f * ui;
        float bh = tsz.y + 16.0f * ui;
        float bx = (W - bw) * 0.5f;
        float by = 22.0f * ui;
        uint8_t a240 = (uint8_t)(240.0f * toast_alpha);
        uint8_t a255 = (uint8_t)(255.0f * toast_alpha);
        fdl->AddRectFilled({bx, by}, {bx + bw, by + bh}, IM_COL32(16, 22, 32, a240), bh * 0.5f);
        fdl->AddRect({bx, by}, {bx + bw, by + bh}, IM_COL32(55, 198, 244, a255), bh * 0.5f, 0, 1.5f * ui);
        fdl->AddText(font, fs, {bx + 16.0f * ui, by + 8.0f * ui}, IM_COL32(236, 248, 255, a255), toast_msg.c_str());
    }

    // 5. Soft keyboard renders on top of everything
    swkbd_ui_render();
}
