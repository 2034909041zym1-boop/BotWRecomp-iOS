#include "settings.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "audio/output.h"
#include "host/touch.h"
#include "host/window.h"
#include "latte/latte.h"
#include "log.h"
#include "os.h"

int g_shadow_half = 0;
int g_aniso_4x = 0;
std::atomic<int> g_grass_lod{0};
std::atomic<int> g_metalfx_mode{0};
std::atomic<int> g_cheat_durability{0};
std::atomic<int> g_cheat_stamina{0};
std::atomic<int> g_cheat_hearts{0};
std::atomic<int> g_cheat_arrows{0};
std::atomic<int> g_cheat_champions{0};
std::atomic<int> g_cheat_rain_climb{0};
std::atomic<int> g_cheat_master_cycle{0};
std::atomic<int> g_cheat_speed{0};
std::atomic<int> g_cheat_moon_jump{0};
std::atomic<int> g_cheat_one_hit{0};
std::atomic<int> g_time_scale{0};
std::atomic<int> g_clear_fog{0};
std::atomic<int> g_pause_on_menu{1};
std::atomic<int> g_inf_amiibo{1};
std::atomic<int> g_amiibo_index{0};
std::atomic<int> g_opt_inpass_copy{1};
std::atomic<int> g_opt_omit_pfv{1};
std::atomic<int> g_opt_defer_clear{1};
std::atomic<int> g_opt_inline_bytes{1};

namespace settings {
namespace {
std::mutex g_lock;
Settings g_s;
std::string g_path;

void save_locked() {
    if (g_path.empty()) return;
    FILE* f = fopen(g_path.c_str(), "w");
    if (!f) return;
    fprintf(f, "# BotWRecomp settings (also editable from the in-game menu: touchpad, L3+R3 or F1)\n");
    fprintf(f, "fps=%d\nscale=%g\ndisplay=%d\nfilter=%d\naa=%d\ngyro=%d\nrumble=%d\nlayout=%d\nshow_fps=%d\nvolume=%d\ntouch=%d\ntouch_hidden=%d\nstick_fixed=%d\nlook_sens=%g\nlook_accel=%d\ntouch_alpha=%d\nmacro_btns=%d\nframe_gen=%d\nshadow_half=%d\naniso_4x=%d\ngrass_lod=%d\nmetalfx=%d\n"
               "inf_durability=%d\ninf_stamina=%d\ninf_hearts=%d\ninf_arrows=%d\ninf_champions=%d\nrain_climb=%d\nmaster_cycle=%d\nmove_speed=%d\nmoon_jump=%d\none_hit_kill=%d\ntime_scale=%d\nclear_fog=%d\npause_on_menu=%d\ninf_amiibo=%d\namiibo_index=%d\n"
               "opt_inpass_copy=%d\nopt_omit_pfv=%d\nopt_defer_clear=%d\nopt_inline_bytes=%d\n",
            g_s.fps,
            g_s.scale, g_s.display, g_s.filter, g_s.aa, g_s.gyro, g_s.rumble, g_s.layout, g_s.show_fps, g_s.volume, g_s.touch, g_s.touch_hidden,
            g_s.stick_fixed, g_s.look_sens, g_s.look_accel, g_s.touch_alpha, g_s.macro_btns, g_s.frame_gen, g_s.shadow_half, g_s.aniso_4x, g_s.grass_lod, g_s.metalfx,
            g_s.inf_durability, g_s.inf_stamina, g_s.inf_hearts, g_s.inf_arrows, g_s.inf_champions, g_s.rain_climb, g_s.master_cycle,
            g_s.move_speed, g_s.moon_jump, g_s.one_hit_kill, g_s.time_scale, g_s.clear_fog, g_s.pause_on_menu, g_s.inf_amiibo, g_s.amiibo_index,
            g_s.opt_inpass_copy, g_s.opt_omit_pfv, g_s.opt_defer_clear, g_s.opt_inline_bytes);
    fclose(f);
}
}  // namespace

Settings get() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_s;
}

void apply() {
    Settings s = get();
    g_target_fps = s.fps;
    latte::set_display_mode(s.display);
    latte::set_output_filter(s.filter);
    latte::set_aa_mode(s.aa);
    latte::set_frame_gen(s.frame_gen);
    window::set_gyro(s.gyro);
    window::set_rumble(s.rumble);
    window::set_layout(s.layout);
    audio::set_volume(s.volume / 100.0f);
    touch::set_mode(s.touch);
    touch::set_hidden(s.touch_hidden);
    touch::set_stick_fixed(s.stick_fixed != 0);
    touch::set_look_params(s.look_sens, s.look_accel != 0);
    touch::set_alpha(s.touch_alpha / 100.0f);
    touch::set_macro_buttons(s.macro_btns != 0);
    g_shadow_half = s.shadow_half;
    g_aniso_4x = s.aniso_4x;
    g_grass_lod.store(s.grass_lod, std::memory_order_relaxed);
    g_metalfx_mode.store(s.metalfx, std::memory_order_relaxed);
    g_cheat_durability.store(s.inf_durability, std::memory_order_relaxed);
    g_cheat_stamina.store(s.inf_stamina, std::memory_order_relaxed);
    g_cheat_hearts.store(s.inf_hearts, std::memory_order_relaxed);
    g_cheat_arrows.store(s.inf_arrows, std::memory_order_relaxed);
    g_cheat_champions.store(s.inf_champions, std::memory_order_relaxed);
    g_cheat_rain_climb.store(s.rain_climb, std::memory_order_relaxed);
    g_cheat_master_cycle.store(s.master_cycle, std::memory_order_relaxed);
    g_cheat_speed.store(s.move_speed, std::memory_order_relaxed);
    g_cheat_moon_jump.store(s.moon_jump, std::memory_order_relaxed);
    g_cheat_one_hit.store(s.one_hit_kill, std::memory_order_relaxed);
    g_time_scale.store(s.time_scale, std::memory_order_relaxed);
    g_clear_fog.store(s.clear_fog, std::memory_order_relaxed);
    g_pause_on_menu.store(s.pause_on_menu, std::memory_order_relaxed);
    g_inf_amiibo.store(s.inf_amiibo, std::memory_order_relaxed);
    g_amiibo_index.store(s.amiibo_index, std::memory_order_relaxed);
    g_opt_inpass_copy.store(s.opt_inpass_copy, std::memory_order_relaxed);
    g_opt_omit_pfv.store(s.opt_omit_pfv, std::memory_order_relaxed);
    g_opt_defer_clear.store(s.opt_defer_clear, std::memory_order_relaxed);
    g_opt_inline_bytes.store(s.opt_inline_bytes, std::memory_order_relaxed);
}

void set(const Settings& s, bool save) {
    {
        std::lock_guard<std::mutex> l(g_lock);
        g_s = s;
        if (save) save_locked();
    }
    apply();
}

void load(const std::string& path) {
    {
        std::lock_guard<std::mutex> l(g_lock);
        g_path = path;
        if (FILE* f = fopen(path.c_str(), "r")) {
            char line[256];
            while (fgets(line, sizeof line, f)) {
                char* eq = strchr(line, '=');
                if (line[0] == '#' || !eq) continue;
                *eq = 0;
                const char* v = eq + 1;
                if (!strcmp(line, "fps")) {
                    int f = atoi(v);
                    g_s.fps = (f >= 60) ? 60 : (f >= 45 ? 45 : (f >= 40 ? 40 : 30));
                }
                else if (!strcmp(line, "scale")) g_s.scale = (float)atof(v);
                else if (!strcmp(line, "display")) g_s.display = atoi(v);
                else if (!strcmp(line, "filter")) g_s.filter = atoi(v);
                else if (!strcmp(line, "aa")) g_s.aa = atoi(v);
                else if (!strcmp(line, "gyro")) g_s.gyro = atoi(v) != 0;
                else if (!strcmp(line, "rumble")) g_s.rumble = atoi(v) != 0;
                else if (!strcmp(line, "layout")) g_s.layout = atoi(v);
                else if (!strcmp(line, "show_fps")) g_s.show_fps = std::clamp(atoi(v), 0, 2);
                else if (!strcmp(line, "volume")) g_s.volume = atoi(v);
                else if (!strcmp(line, "touch")) g_s.touch = atoi(v);
                else if (!strcmp(line, "touch_hidden")) g_s.touch_hidden = atoi(v) != 0;
                else if (!strcmp(line, "stick_fixed")) g_s.stick_fixed = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "look_sens")) g_s.look_sens = std::clamp((float)atof(v), 0.5f, 6.0f);
                else if (!strcmp(line, "look_accel")) g_s.look_accel = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "touch_alpha")) g_s.touch_alpha = std::clamp(atoi(v), 25, 100);
                else if (!strcmp(line, "macro_btns")) g_s.macro_btns = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "frame_gen")) g_s.frame_gen = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "shadow_half")) g_s.shadow_half = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "aniso_4x")) g_s.aniso_4x = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "grass_lod")) g_s.grass_lod = std::clamp(atoi(v), 0, 2);
                else if (!strcmp(line, "metalfx")) g_s.metalfx = std::clamp(atoi(v), 0, 2);
                else if (!strcmp(line, "inf_durability")) g_s.inf_durability = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "inf_stamina")) g_s.inf_stamina = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "inf_hearts")) g_s.inf_hearts = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "inf_arrows")) g_s.inf_arrows = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "inf_champions")) g_s.inf_champions = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "rain_climb")) g_s.rain_climb = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "master_cycle")) g_s.master_cycle = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "move_speed")) g_s.move_speed = std::clamp(atoi(v), 0, 2);
                else if (!strcmp(line, "moon_jump")) g_s.moon_jump = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "one_hit_kill")) g_s.one_hit_kill = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "time_scale")) g_s.time_scale = std::clamp(atoi(v), 0, 2);
                else if (!strcmp(line, "clear_fog")) g_s.clear_fog = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "pause_on_menu")) g_s.pause_on_menu = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "inf_amiibo")) g_s.inf_amiibo = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "amiibo_index")) g_s.amiibo_index = std::clamp(atoi(v), 0, 13);
                else if (!strcmp(line, "opt_inpass_copy")) g_s.opt_inpass_copy = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "opt_omit_pfv")) g_s.opt_omit_pfv = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "opt_defer_clear")) g_s.opt_defer_clear = atoi(v) != 0 ? 1 : 0;
                else if (!strcmp(line, "opt_inline_bytes")) g_s.opt_inline_bytes = atoi(v) != 0 ? 1 : 0;
            }
            fclose(f);
            LOG("settings: %s", path.c_str());
        }
        auto slash = path.find_last_of("/\\");
        std::string wb_path = (slash == std::string::npos) ? "wb_macro.ini" : path.substr(0, slash + 1) + "wb_macro.ini";
        touch::set_wb_config_path(wb_path);
    }
    apply();
}
}  // namespace settings
