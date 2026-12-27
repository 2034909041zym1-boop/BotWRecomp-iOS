#include "menu.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "../game/cheats.h"
#include "../misc/amiibo.h"
#include "../settings.h"
#include "soft_keyboard.h"

extern "C" void botw_menu_notify_pause_changed();
extern void log_write(const char* fmt, ...);
extern std::atomic<uint32_t> g_last_render_passes;
extern std::atomic<uint32_t> g_last_clears;
extern std::atomic<uint32_t> g_diag_inpass_copies;
extern std::atomic<uint32_t> g_diag_blit_fallbacks;
extern std::atomic<uint32_t> g_diag_clear_merged;
extern std::atomic<uint32_t> g_diag_clear_flushed;
extern std::atomic<uint32_t> g_diag_inline_bytes;
extern std::atomic<uint32_t> g_diag_pfv_promotes;
extern std::atomic<uint32_t> g_diag_pfv_inpass_blocks;

namespace menu {
namespace {

std::mutex g_mu;
std::atomic<bool> g_open{false};
int g_tab = kTabGfx;
int g_subtab = 0;  // 0..5 categories, 6 = custom actor id
int g_cursor[kTabCount] = {0, 0, 0, 0, 0};
int g_item_mod = 0;
int g_item_qty_idx = 1;  // default x50
std::atomic<bool> g_scroll_req{false};

float g_panel[4] = {0.05f, 0.07f, 0.95f, 0.93f};
float g_close[4] = {0.07f, 0.84f, 0.22f, 0.91f};
float g_px = -1, g_py = -1;
bool g_pdown = false;
bool g_pdown_latched = false;
float g_pdown_x = -1, g_pdown_y = -1;
float g_safe[4] = {0, 0, 0, 0};

constexpr int kFps[] = {30, 40, 45, 60};
constexpr float kScales[] = {0.6f, 0.75f, 0.8f, 0.9f, 1.0f, 1.25f, 1.5f, 0.0f, 2.0f};
int step_choice(int cur, const int* v, int n, int d) {
    int i = 0;
    for (int k = 1; k < n; k++)
        if (abs(v[k] - cur) < abs(v[i] - cur)) i = k;
    return v[(i + d + n) % n];
}

int qty_from_idx(int q) {
    if (q == 0) return 10;
    if (q == 2) return 99;
    return 50;
}

std::vector<Row> build_rows_for_tab(int tab, const Settings& s) {
    std::vector<Row> r;
    auto yn = [](int v) -> const char* { return v ? "开启" : "关闭"; };
    char buf[64];

    if (tab == kTabGfx) {
        int fps_idx = 3;
        for (int i = 0; i < 4; i++)
            if (kFps[i] == s.fps) fps_idx = i;
        snprintf(buf, sizeof(buf), "%d FPS", s.fps);
        Row row_fps{"帧率上限", buf, "控制游戏主逻辑与渲染目标帧率", Row::kSegmented, s.fps >= 60, false, fps_idx, 4,
                    {"30", "40", "45", "60"}};
        r.push_back(row_fps);

        if (s.scale <= 0.01f) snprintf(buf, sizeof(buf), "原生1:1");
        else if (std::fabs(s.scale - 0.75f) < 0.02f) snprintf(buf, sizeof(buf), "0.75x");
        else if (std::fabs(s.scale - 1.25f) < 0.02f) snprintf(buf, sizeof(buf), "1.25x");
        else snprintf(buf, sizeof(buf), "%.1fx", s.scale);
        r.push_back({"渲染分辨率", buf, "含原生1:1点对点及 0.6x~2.0x（全面屏已解锁）", Row::kStepper, false, true, 0, 0, {}});

        const char* mfx_names[] = {"自动", "始终", "关闭"};
        r.push_back({"MetalFX 超分", mfx_names[std::clamp(s.metalfx, 0, 2)], "低分辨率渲染时硬件锐化放大", Row::kSegmented,
                     s.metalfx != 2, false, std::clamp(s.metalfx, 0, 2), 3, {"自动", "始终", "关闭"}});

        r.push_back({"2x 帧生成", yn(s.frame_gen), "实验性光流插帧（仅全屏生效）", Row::kToggle, s.frame_gen != 0, false, 0, 0, {}});

        r.push_back({"清除远景雾", yn(s.clear_fog), "消除远山及火山区域的雾霾感", Row::kToggle, s.clear_fog != 0, false, 0, 0, {}});

        r.push_back({"草地 / 植被 LOD", s.grass_lod == 0 ? "原生" : s.grass_lod == 1 ? "低" : "极低",
                     "降低远景草丛密度以提升帧率", Row::kSegmented, s.grass_lod > 0, false,
                     std::clamp(s.grass_lod, 0, 2), 3, {"原生", "低", "极低"}});

        const char* disp_names[] = {"适应", "拉伸", "裁剪", "全面屏"};
        r.push_back({"画面比例", disp_names[std::clamp(s.display, 0, 3)],
                     "全面屏 Hor+ 适配刘海屏横屏", Row::kSegmented, s.display == 3, true,
                     std::clamp(s.display, 0, 3), 4, {"适应", "拉伸", "裁剪", "全面屏"}});

        const char* aa_names[] = {"关闭", "FXAA", "FXAA+CAS", "CAS 锐化"};
        r.push_back({"抗锯齿与锐化", aa_names[std::clamp(s.aa, 0, 3)], "画面后处理平滑或锐化", Row::kSegmented,
                     s.aa != 0, false, std::clamp(s.aa, 0, 3), 4, {"关闭", "FXAA", "双开", "CAS"}});

        const char* flt_names[] = {"线性", "双三次", "锐利", "邻近"};
        r.push_back({"缩放过滤", flt_names[std::clamp(s.filter, 0, 3)], "画面输出采样方式", Row::kSegmented,
                     s.filter != 3, false, std::clamp(s.filter, 0, 3), 4, {"线性", "双三次", "锐利", "邻近"}});

        r.push_back({"半分辨率阴影", yn(s.shadow_half), "阴影贴图减半，显著降低发热", Row::kToggle, s.shadow_half != 0, true, 0, 0, {}});

        r.push_back({"4x 各向异性过滤", s.aniso_4x ? "4x 限制" : "原生", "减少远景地面采样带宽消耗", Row::kToggle, s.aniso_4x != 0, true, 0, 0, {}});

        const char* hud_names[] = {"关闭", "简略", "详细"};
        r.push_back({"显示性能 HUD", hud_names[std::clamp(s.show_fps, 0, 2)], "角落显示 FPS、渲染分辨率与温控", Row::kSegmented,
                     s.show_fps != 0, false, std::clamp(s.show_fps, 0, 2), 3, {"关闭", "简略", "详细"}});

        r.push_back({"诊断: Pass内缓冲拷贝 (Opt1)", yn(s.opt_inpass_copy), "实时生效 · 排查画面/雾气闪烁时可先关此项对比", Row::kToggle, s.opt_inpass_copy != 0, false, 0, 0, {}});
        r.push_back({"诊断: 纹理无损压缩去PFV (Opt2)", yn(s.opt_omit_pfv), "新纹理生效 · 排查跨格式纹理/雾气异常（重进游戏全量生效）", Row::kToggle, s.opt_omit_pfv != 0, true, 0, 0, {}});
        r.push_back({"诊断: 延迟Clear合并 (Opt3)", yn(s.opt_defer_clear), "实时生效 · 排查残影/全屏闪烁/怪雾时可关此项对比", Row::kToggle, s.opt_defer_clear != 0, false, 0, 0, {}});
        r.push_back({"诊断: 小Uniform内联 (Opt4)", yn(s.opt_inline_bytes), "实时生效 · <=4KB 常量走 setBytes 减少缓冲分配", Row::kToggle, s.opt_inline_bytes != 0, false, 0, 0, {}});
        r.push_back({"记录诊断快照到日志", "打点记录", "遇到闪烁/怪雾时点此将当前开关与GPU计数写入日志", Row::kAction, false, false, 0, 0, {}});
    } else if (tab == kTabControls) {
        r.push_back({"开菜单暂停游戏", yn(s.pause_on_menu), "打开控制台时冻结角色与音效", Row::kToggle, s.pause_on_menu != 0, false, 0, 0, {}});

        snprintf(buf, sizeof(buf), "%d%%", s.volume);
        r.push_back({"主音量", buf, "调整游戏全局音频输出大小", Row::kStepper, false, false, 0, 0, {}});

        r.push_back({"体感陀螺仪", yn(s.gyro), "用于弓箭瞄准与神庙机关旋转", Row::kToggle, s.gyro != 0, false, 0, 0, {}});
        r.push_back({"手柄震动反馈", yn(s.rumble), "攻击、受击及环境互动震动", Row::kToggle, s.rumble != 0, false, 0, 0, {}});
        r.push_back({"按键确认布局", s.layout ? "Xbox (下方确认)" : "任天堂 (右侧确认)", "切换手柄与屏幕键位布局", Row::kToggle, s.layout != 0, false, 0, 0, {}});

        const char* tmodes[] = {"自动", "显示", "隐藏"};
        r.push_back({"屏幕虚拟按键", tmodes[std::clamp(s.touch, 0, 2)], "自动模式下连入手柄将自动隐藏", Row::kSegmented,
                     s.touch != 2, false, std::clamp(s.touch, 0, 2), 3, {"自动", "显示", "隐藏"}});
        r.push_back({"隐藏非核心按钮", yn(s.touch_hidden), "仅保留菜单呼出按钮", Row::kToggle, s.touch_hidden != 0, false, 0, 0, {}});
        r.push_back({"固定左摇杆位置", yn(s.stick_fixed), "关闭则在按压处动态生成摇杆中心", Row::kToggle, s.stick_fixed != 0, false, 0, 0, {}});

        snprintf(buf, sizeof(buf), "%.1fx", s.look_sens);
        r.push_back({"右半屏视角灵敏度", buf, "滑动屏幕旋转视角的速度倍率", Row::kStepper, false, false, 0, 0, {}});
        r.push_back({"视角滑动加速", yn(s.look_accel), "快速滑动时非线性放大转角", Row::kToggle, s.look_accel != 0, false, 0, 0, {}});

        snprintf(buf, sizeof(buf), "%d%%", s.touch_alpha);
        r.push_back({"虚拟按键透明度", buf, "调节屏幕虚拟按键的不透明度", Row::kStepper, false, false, 0, 0, {}});
        r.push_back({"快捷风弹按钮 (WB)", yn(s.macro_btns), "屏幕显示一键风弹触发宏按钮", Row::kToggle, s.macro_btns != 0, false, 0, 0, {}});
    } else if (tab == kTabCheats) {
        r.push_back({"武器无限耐久", yn(s.inf_durability), "武器/弓箭/盾牌与大师剑不损坏", Row::kToggle, s.inf_durability != 0, false, 0, 0, {}});
        r.push_back({"无限精力", yn(s.inf_stamina), "攀爬、冲刺与林克时间不扣精力", Row::kToggle, s.inf_stamina != 0, false, 0, 0, {}});
        r.push_back({"无限生命 / 无敌", yn(s.inf_hearts), "锁血至当前心心上限", Row::kToggle, s.inf_hearts != 0, false, 0, 0, {}});
        r.push_back({"无限箭矢", yn(s.inf_arrows), "射出各类箭矢时不减少库存", Row::kToggle, s.inf_arrows != 0, false, 0, 0, {}});
        r.push_back({"英杰技能无冷却", yn(s.inf_champions), "米法/达尔克尔/力巴尔/乌尔波扎无限次数", Row::kToggle, s.inf_champions != 0, false, 0, 0, {}});
        r.push_back({"雨天攀爬防滑", yn(s.rain_climb), "下雨湿滑岩壁绝不打滑坠落", Row::kToggle, s.rain_climb != 0, false, 0, 0, {}});
        r.push_back({"大师摩托强化", yn(s.master_cycle), "燃料无限且全地区(含沙漠)可召唤", Row::kToggle, s.master_cycle != 0, false, 0, 0, {}});
        r.push_back({"一击必杀", yn(s.one_hit_kill), "仅林克的近战与弓箭攻击伤害 99999", Row::kToggle, s.one_hit_kill != 0, false, 0, 0, {}});
        r.push_back({"月步飞行", yn(s.moon_jump), "长按跳跃键 X 持续凌空升起", Row::kToggle, s.moon_jump != 0, false, 0, 0, {}});

        r.push_back({"移动速度倍率", s.move_speed == 0 ? "1.0x" : s.move_speed == 1 ? "1.5x" : "2.0x",
                     "奔跑与滑翔伞水平移动加速", Row::kSegmented, s.move_speed > 0, false,
                     std::clamp(s.move_speed, 0, 2), 3, {"1.0x", "1.5x", "2.0x"}});
        r.push_back({"昼夜时间流逝", s.time_scale == 0 ? "1.0x" : s.time_scale == 1 ? "0.5x" : "0.25x",
                     "放缓游戏内昼夜交替速度", Row::kSegmented, s.time_scale > 0, false,
                     std::clamp(s.time_scale, 0, 2), 3, {"1.0x", "0.5x", "0.25x"}});

        // Quick actions appended at bottom (indices 11..16)
        r.push_back({"卢比 +1万", "+10,000", "立即增加一万卢比", Row::kAction, false, false, 0, 0, {}});
        r.push_back({"卢比拉满", "999,999", "直接设为最大卢比上限", Row::kAction, false, false, 0, 0, {}});
        r.push_back({"一键回满", "HP+精力", "瞬间恢复满血满精力", Row::kAction, false, false, 0, 0, {}});
        r.push_back({"克洛格果实 +50", "+50", "背包直接增加 50 个克洛格果实", Row::kAction, false, false, 0, 0, {}});
        r.push_back({"克服之证 +4", "+4", "背包直接增加 4 个克服之证", Row::kAction, false, false, 0, 0, {}});
        r.push_back({"强制晴天", "晴朗", "立即驱散雨雪暴风恢复晴天", Row::kAction, false, false, 0, 0, {}});
    }
    return r;
}

int item_count_for_tab(int tab, int subtab) {
    if (tab == kTabGfx) return 17;
    if (tab == kTabControls) return 12;
    if (tab == kTabCheats) return 17;
    if (tab == kTabItems) return subtab == 6 ? 1 : cheats::item_count_in_category(subtab);
    if (tab == kTabAmiibo) return amiibo::count();
    return 0;
}

void apply_row_edit(int tab, int index, int dir) {
    Settings s = settings::get();
    bool pause_changed = false;

    if (tab == kTabGfx) {
        switch (index) {
        case 0:
            if (dir >= 100) s.fps = kFps[std::clamp(dir - 100, 0, 3)];
            else s.fps = step_choice(s.fps, kFps, 4, dir == 0 ? 1 : dir);
            break;
        case 1: {
            constexpr int n = (int)(sizeof(kScales) / sizeof(kScales[0]));
            int idx = 4;  // default 1.0x
            if (s.scale <= 0.01f) {
                idx = 7;  // 0.0f = 原生1:1
            } else {
                float best = 1e9f;
                for (int k = 0; k < n; k++) {
                    if (kScales[k] <= 0.01f) continue;
                    float d = std::fabs(kScales[k] - s.scale);
                    if (d < best) { best = d; idx = k; }
                }
            }
            s.scale = kScales[(idx + (dir < 0 ? -1 : 1) + n) % n];
            break;
        }
        case 2: s.metalfx = (dir >= 100) ? std::clamp(dir - 100, 0, 2) : (s.metalfx + (dir == 0 ? 1 : dir) + 3) % 3; break;
        case 3: s.frame_gen = s.frame_gen ? 0 : 1; break;
        case 4: s.clear_fog = s.clear_fog ? 0 : 1; break;
        case 5: s.grass_lod = (dir >= 100) ? std::clamp(dir - 100, 0, 2) : (s.grass_lod + (dir == 0 ? 1 : dir) + 3) % 3; break;
        case 6: s.display = (dir >= 100) ? std::clamp(dir - 100, 0, 3) : (s.display + (dir == 0 ? 1 : dir) + 4) % 4; break;
        case 7: s.aa = (dir >= 100) ? std::clamp(dir - 100, 0, 3) : (s.aa + (dir == 0 ? 1 : dir) + 4) % 4; break;
        case 8: s.filter = (dir >= 100) ? std::clamp(dir - 100, 0, 3) : (s.filter + (dir == 0 ? 1 : dir) + 4) % 4; break;
        case 9: s.shadow_half = s.shadow_half ? 0 : 1; break;
        case 10: s.aniso_4x = s.aniso_4x ? 0 : 1; break;
        case 11: s.show_fps = (dir >= 100) ? std::clamp(dir - 100, 0, 2) : (s.show_fps + (dir == 0 ? 1 : dir) + 3) % 3; break;
        case 12:
            s.opt_inpass_copy = s.opt_inpass_copy ? 0 : 1;
            log_write("[diag] toggle opt1(inpass_copy)=%d opt=%d%d%d%d", s.opt_inpass_copy, s.opt_inpass_copy, s.opt_omit_pfv, s.opt_defer_clear, s.opt_inline_bytes);
            cheats::push_toast(s.opt_inpass_copy ? "Opt1 Pass内拷贝: 已开启" : "Opt1 Pass内拷贝: 已关闭(原版Blit)");
            break;
        case 13:
            s.opt_omit_pfv = s.opt_omit_pfv ? 0 : 1;
            log_write("[diag] toggle opt2(omit_pfv)=%d opt=%d%d%d%d", s.opt_omit_pfv, s.opt_inpass_copy, s.opt_omit_pfv, s.opt_defer_clear, s.opt_inline_bytes);
            cheats::push_toast(s.opt_omit_pfv ? "Opt2 无损压缩去PFV: 已开启(重进全量生效)" : "Opt2 无损压缩去PFV: 已关闭(重进全量生效)");
            break;
        case 14:
            s.opt_defer_clear = s.opt_defer_clear ? 0 : 1;
            log_write("[diag] toggle opt3(defer_clear)=%d opt=%d%d%d%d", s.opt_defer_clear, s.opt_inpass_copy, s.opt_omit_pfv, s.opt_defer_clear, s.opt_inline_bytes);
            cheats::push_toast(s.opt_defer_clear ? "Opt3 延迟Clear合并: 已开启" : "Opt3 延迟Clear合并: 已关闭(立即Clear)");
            break;
        case 15:
            s.opt_inline_bytes = s.opt_inline_bytes ? 0 : 1;
            log_write("[diag] toggle opt4(inline_bytes)=%d opt=%d%d%d%d", s.opt_inline_bytes, s.opt_inpass_copy, s.opt_omit_pfv, s.opt_defer_clear, s.opt_inline_bytes);
            cheats::push_toast(s.opt_inline_bytes ? "Opt4 小Uniform内联: 已开启" : "Opt4 小Uniform内联: 已关闭");
            break;
        case 16:
            log_write("[diag-mark] opt=%d%d%d%d passes=%u clears=%u inpass=%u blit=%u pfv=%u(inpass=%u) clrM=%u clrF=%u inline=%u",
                      s.opt_inpass_copy, s.opt_omit_pfv, s.opt_defer_clear, s.opt_inline_bytes,
                      g_last_render_passes.load(std::memory_order_relaxed),
                      g_last_clears.load(std::memory_order_relaxed),
                      g_diag_inpass_copies.load(std::memory_order_relaxed),
                      g_diag_blit_fallbacks.load(std::memory_order_relaxed),
                      g_diag_pfv_promotes.load(std::memory_order_relaxed),
                      g_diag_pfv_inpass_blocks.load(std::memory_order_relaxed),
                      g_diag_clear_merged.load(std::memory_order_relaxed),
                      g_diag_clear_flushed.load(std::memory_order_relaxed),
                      g_diag_inline_bytes.load(std::memory_order_relaxed));
            cheats::push_toast("已写入诊断快照到 runtime.log");
            return;
        default: break;
        }
    } else if (tab == kTabControls) {
        switch (index) {
        case 0: s.pause_on_menu = s.pause_on_menu ? 0 : 1; pause_changed = true; break;
        case 1: s.volume = std::clamp(s.volume + (dir < 0 ? -10 : 10), 0, 100); break;
        case 2: s.gyro = s.gyro ? 0 : 1; break;
        case 3: s.rumble = s.rumble ? 0 : 1; break;
        case 4: s.layout = s.layout ? 0 : 1; break;
        case 5: s.touch = (dir >= 100) ? std::clamp(dir - 100, 0, 2) : (s.touch + (dir == 0 ? 1 : dir) + 3) % 3; break;
        case 6: s.touch_hidden = s.touch_hidden ? 0 : 1; break;
        case 7: s.stick_fixed = s.stick_fixed ? 0 : 1; break;
        case 8: {
            int p = std::clamp((int)(s.look_sens * 10.f + 0.5f) + (dir < 0 ? -2 : 2), 6, 50);
            s.look_sens = p / 10.f;
            break;
        }
        case 9: s.look_accel = s.look_accel ? 0 : 1; break;
        case 10: s.touch_alpha = std::clamp(s.touch_alpha + (dir < 0 ? -15 : 15), 25, 100); break;
        case 11: s.macro_btns = s.macro_btns ? 0 : 1; break;
        default: break;
        }
    } else if (tab == kTabCheats) {
        switch (index) {
        case 0: s.inf_durability = s.inf_durability ? 0 : 1; break;
        case 1: s.inf_stamina = s.inf_stamina ? 0 : 1; break;
        case 2: s.inf_hearts = s.inf_hearts ? 0 : 1; break;
        case 3: s.inf_arrows = s.inf_arrows ? 0 : 1; break;
        case 4: s.inf_champions = s.inf_champions ? 0 : 1; break;
        case 5: s.rain_climb = s.rain_climb ? 0 : 1; break;
        case 6: s.master_cycle = s.master_cycle ? 0 : 1; break;
        case 7: s.one_hit_kill = s.one_hit_kill ? 0 : 1; break;
        case 8: s.moon_jump = s.moon_jump ? 0 : 1; break;
        case 9: s.move_speed = (dir >= 100) ? std::clamp(dir - 100, 0, 2) : (s.move_speed + (dir == 0 ? 1 : dir) + 3) % 3; break;
        case 10: s.time_scale = (dir >= 100) ? std::clamp(dir - 100, 0, 2) : (s.time_scale + (dir == 0 ? 1 : dir) + 3) % 3; break;
        case 11: cheats::queue_add_rupees(10000, false); return;
        case 12: cheats::queue_add_rupees(0, true); return;
        case 13: cheats::queue_full_heal(); return;
        case 14: cheats::queue_add_korok(50); return;
        case 15: cheats::queue_add_spirit_orbs(4); return;
        case 16: cheats::queue_clear_weather(); return;
        default: break;
        }
    }
    settings::set(s);
    if (pause_changed) botw_menu_notify_pause_changed();
}

}  // namespace

void toggle() {
    {
        std::lock_guard<std::mutex> l(g_mu);
        bool next = !g_open.load(std::memory_order_relaxed);
        g_open.store(next, std::memory_order_release);
        g_pdown_latched = false;
        if (!next) g_pdown = false;
    }
    botw_menu_notify_pause_changed();
}

void close() {
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_open.store(false, std::memory_order_release);
        g_pdown = false;
        g_pdown_latched = false;
    }
    botw_menu_notify_pause_changed();
}

bool is_open() {
    return g_open.load(std::memory_order_acquire);
}

void move(int delta) {
    std::lock_guard<std::mutex> l(g_mu);
    int n = item_count_for_tab(g_tab, g_subtab);
    if (n <= 0) return;
    int step = (g_tab == kTabItems || g_tab == kTabAmiibo) ? delta * 2 : delta;
    g_cursor[g_tab] = (g_cursor[g_tab] + step % n + n) % n;
    g_scroll_req.store(true, std::memory_order_relaxed);
}

void change(int delta) {
    int t = 0, cur = 0;
    {
        std::lock_guard<std::mutex> l(g_mu);
        t = g_tab;
        if (t == kTabItems || t == kTabAmiibo) {
            int n = item_count_for_tab(t, g_subtab);
            if (n > 0) g_cursor[t] = (g_cursor[t] + delta + n) % n;
            g_scroll_req.store(true, std::memory_order_relaxed);
            return;
        }
        cur = g_cursor[t];
    }
    apply_row_edit(t, cur, delta);
}

void activate() {
    int t = 0, st = 0, cur = 0;
    {
        std::lock_guard<std::mutex> l(g_mu);
        t = g_tab;
        st = g_subtab;
        cur = g_cursor[t];
    }
    if (t == kTabItems) {
        if (st == 6) open_custom_item_keyboard();
        else trigger_item_card(cur);
    } else if (t == kTabAmiibo) {
        trigger_amiibo_card(cur);
    } else {
        apply_row_edit(t, cur, 0);
    }
}

int tab() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_tab;
}

void set_tab(int t) {
    std::lock_guard<std::mutex> l(g_mu);
    g_tab = std::clamp(t, 0, kTabCount - 1);
    int n = item_count_for_tab(g_tab, g_subtab);
    if (n > 0 && g_cursor[g_tab] >= n) g_cursor[g_tab] = 0;
    g_scroll_req.store(true, std::memory_order_relaxed);
}

void switch_tab(int delta) {
    std::lock_guard<std::mutex> l(g_mu);
    g_tab = (g_tab + delta + kTabCount) % kTabCount;
    int n = item_count_for_tab(g_tab, g_subtab);
    if (n > 0 && g_cursor[g_tab] >= n) g_cursor[g_tab] = 0;
    g_scroll_req.store(true, std::memory_order_relaxed);
}

int subtab() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_subtab;
}

void set_subtab(int st) {
    std::lock_guard<std::mutex> l(g_mu);
    g_subtab = std::clamp(st, 0, 6);
    g_cursor[kTabItems] = 0;
    g_scroll_req.store(true, std::memory_order_relaxed);
}

void switch_subtab(int delta) {
    std::lock_guard<std::mutex> l(g_mu);
    if (g_tab == kTabItems) {
        g_subtab = (g_subtab + delta + 7) % 7;
        g_cursor[kTabItems] = 0;
    } else {
        g_tab = (g_tab + delta + kTabCount) % kTabCount;
    }
    g_scroll_req.store(true, std::memory_order_relaxed);
}

int item_mod() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_item_mod;
}
void set_item_mod(int m) {
    std::lock_guard<std::mutex> l(g_mu);
    g_item_mod = std::clamp(m, 0, 3);
}
int item_qty_idx() {
    std::lock_guard<std::mutex> l(g_mu);
    return g_item_qty_idx;
}
void set_item_qty_idx(int q) {
    std::lock_guard<std::mutex> l(g_mu);
    g_item_qty_idx = std::clamp(q, 0, 2);
}
int item_qty_value() {
    std::lock_guard<std::mutex> l(g_mu);
    return qty_from_idx(g_item_qty_idx);
}

void apply_gfx_preset(int preset_idx) {
    Settings s = settings::get();
    if (preset_idx == 0) {  // 省电续航
        s.fps = 30;
        s.scale = 0.8f;
        s.metalfx = 0;
        s.frame_gen = 0;
        s.grass_lod = 1;
        cheats::push_toast("已应用预设：省电续航 (30帧)");
    } else if (preset_idx == 1) {  // 均衡体验
        s.fps = 60;
        s.scale = 1.0f;
        s.metalfx = 0;
        s.frame_gen = 1;
        s.shadow_half = 1;
        s.aniso_4x = 1;
        s.grass_lod = 1;
        s.aa = 1;
        cheats::push_toast("已应用预设：均衡畅玩 (1.0x+插帧)");
    } else {  // 极清画质
        s.fps = 60;
        s.scale = 1.0f;
        s.metalfx = 1;
        s.clear_fog = 1;
        s.grass_lod = 0;
        s.aa = 2;
        cheats::push_toast("已应用预设：极清通透画质");
    }
    settings::set(s);
}

void click(int index, int dir) {
    int t = 0;
    {
        std::lock_guard<std::mutex> l(g_mu);
        t = g_tab;
        g_cursor[t] = index;
    }
    apply_row_edit(t, index, dir);
}

void trigger_item_card(int card_pos) {
    int st = 0, mod = 0, q = 50;
    {
        std::lock_guard<std::mutex> l(g_mu);
        st = g_subtab;
        mod = g_item_mod;
        q = qty_from_idx(g_item_qty_idx);
        g_cursor[kTabItems] = card_pos;
    }
    int catalog_idx = cheats::item_index_in_category(st, card_pos);
    if (catalog_idx < 0) return;
    const auto& it = cheats::item_at(catalog_idx);
    int val = (st == 3 || st == 5) ? q : it.default_val;
    cheats::queue_spawn_item(it.name, it.actor_id, val, it.category, it.is_weapon ? mod : 0);
}

void trigger_amiibo_card(int amiibo_idx) {
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_cursor[kTabAmiibo] = amiibo_idx;
    }
    Settings s = settings::get();
    s.amiibo_index = std::clamp(amiibo_idx, 0, amiibo::count() - 1);
    settings::set(s);
    amiibo::trigger_scan(s.amiibo_index);
    cheats::push_toast(std::string("已模拟刷取: ") + amiibo::preset(s.amiibo_index).name + "（关闭菜单即可掉落）");
}

void open_custom_item_keyboard() {
    swkbd_ui_show("Weapon_Sword_070", 48);
}

bool consume_scroll_request() {
    return g_scroll_req.exchange(false, std::memory_order_relaxed);
}

View view() {
    std::lock_guard<std::mutex> l(g_mu);
    Settings s = settings::get();
    View v;
    v.open = g_open.load(std::memory_order_acquire);
    v.tab = g_tab;
    v.subtab = g_subtab;
    v.cursor = g_cursor[g_tab];
    v.item_mod = g_item_mod;
    v.item_qty_idx = g_item_qty_idx;
    v.rows = build_rows_for_tab(g_tab, s);
    return v;
}

void set_rects(const float panel[4], const float close_btn[4]) {
    std::lock_guard<std::mutex> l(g_mu);
    memcpy(g_panel, panel, sizeof(g_panel));
    memcpy(g_close, close_btn, sizeof(g_close));
}
void rects(float panel[4], float close_btn[4]) {
    std::lock_guard<std::mutex> l(g_mu);
    memcpy(panel, g_panel, sizeof(g_panel));
    memcpy(close_btn, g_close, sizeof(g_close));
}
bool touch_close(float nx, float ny) {
    bool closed = false;
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (!g_open.load(std::memory_order_relaxed)) return false;
        bool outside = nx < g_panel[0] || nx > g_panel[2] || ny < g_panel[1] || ny > g_panel[3];
        bool on_x = nx >= g_close[0] && nx <= g_close[2] && ny >= g_close[1] && ny <= g_close[3];
        if (!outside && !on_x) return false;
        g_open.store(false, std::memory_order_release);
        g_pdown = false;
        g_pdown_latched = false;
        closed = true;
    }
    if (closed) botw_menu_notify_pause_changed();
    return closed;
}

void pointer(float x, float y, bool down) {
    std::lock_guard<std::mutex> l(g_mu);
    if (down && !g_pdown) {
        g_pdown_latched = true;
        g_pdown_x = x;
        g_pdown_y = y;
    }
    g_px = x;
    g_py = y;
    g_pdown = down;
}
void pointer_state(float* x, float* y, bool* down) {
    std::lock_guard<std::mutex> l(g_mu);
    if (g_pdown_latched && !g_pdown) {
        g_pdown_latched = false;
        *x = g_pdown_x;
        *y = g_pdown_y;
        *down = true;
        return;
    }
    if (g_pdown) g_pdown_latched = false;
    *x = g_px;
    *y = g_py;
    *down = g_pdown;
}
void set_safe_area(float l, float t, float r, float b) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_safe[0] = l, g_safe[1] = t, g_safe[2] = r, g_safe[3] = b;
}
void safe_area(float* l, float* t, float* r, float* b) {
    std::lock_guard<std::mutex> lk(g_mu);
    *l = g_safe[0], *t = g_safe[1], *r = g_safe[2], *b = g_safe[3];
}

}  // namespace menu
