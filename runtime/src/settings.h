// User settings: changed from the in-game menu (host/menu.cpp) and kept in settings.ini in the user
// folder. Command-line flags override them for one run.
#pragma once
#include <TargetConditionals.h>

#include <string>

struct Settings {
#if TARGET_OS_IOS
    int fps = 30;          // 30 or 60 (native 30 fps keeps A18 Pro cool and steady)
    float scale = 1;       // render scale (phones: native 720p); 0 = fit the display; applies at the next launch
    int display = 1;       // 0 fit (letterbox), 1 stretch, 2 fill (crop), 3 wide (hor+, next launch)
#else
    int fps = 60;          // 30 or 60
    float scale = 0;       // render scale; 0 = fit the display (takes effect at the next launch)
    int display = 0;       // 0 fit (letterbox), 1 stretch, 2 fill (crop), 3 wide (hor+, next launch)
#endif
    int filter = 1;        // output scaling: 0 bilinear, 1 bicubic, 2 hermite, 3 nearest
    int aa = 2;            // post-process AA: 0 off, 1 FXAA, 2 FXAA + CAS sharpen
    bool gyro = true;      // controller gyro -> GamePad motion
    bool rumble = true;
    int layout = 0;        // 0 Nintendo positions (A = right face button), 1 labels (A = bottom face button)
    int show_fps = 0;      // 0 off, 1 FPS only, 2 FPS + thermal state
    int volume = 100;      // percent
    int touch = 0;         // on-screen controls: 0 auto (while no controller), 1 on, 2 off
    bool touch_hidden = false;  // collapsed to the show/hide button (that button toggles it)
    int stick_fixed = 1;   // 1 = fixed left stick base, 0 = floating (follows thumb)
    float look_sens = 1.6f;// right-half camera drag sensitivity multiplier
    int look_accel = 1;    // 1 = mild non-linear camera acceleration, 0 = linear
    int touch_alpha = 75;  // virtual button opacity percent (25..100)
    int macro_btns = 1;    // 1 = show quick windbomb macro button (WB), 0 = hide
    int frame_gen = 0;     // 0 = off, 1 = 2x optical flow frame generation (experimental)
    int shadow_half = 0;   // 0 = native 1024x1024 shadows, 1 = 512x512 half-res shadows (restart)
    int aniso_4x = 0;      // 0 = native (up to 16x), 1 = cap anisotropic filtering at 4x (restart)
    int grass_lod = 0;     // 0 = native, 1 = low grass/tree LOD, 2 = very low grass/tree LOD (live)
    int metalfx = 0;       // 0 = auto (<1x scale), 1 = always on (including 1x -> screen), 2 = off
    // Gameplay cheats & QoL (persisted across restarts)
    int inf_durability = 0; // 1 = unbreakable weapons/bows/shields & Master Sword
    int inf_stamina = 0;    // 1 = infinite stamina
    int inf_hearts = 0;     // 1 = infinite hearts / invincibility
    int inf_arrows = 0;     // 1 = infinite arrows
    int inf_champions = 0;  // 1 = instant champion ability cooldown / infinite uses
    int rain_climb = 0;     // 1 = no slip while climbing in rain
    int master_cycle = 0;   // 1 = infinite fuel + spawn in all regions
    int move_speed = 0;     // 0 = 1.0x, 1 = 1.5x, 2 = 2.0x
    int moon_jump = 0;      // 1 = hold X (Jump) to fly upward
    int one_hit_kill = 0;   // 1 = player attacks deal 99999 damage
    int time_scale = 0;     // 0 = 1.0x, 1 = 0.5x, 2 = 0.25x
    int clear_fog = 0;      // 1 = remove distant fog haze (live)
    int pause_on_menu = 1;  // 1 = pause game simulation & audio when overlay menu opens
    int inf_amiibo = 1;     // 1 = bypass daily Amiibo limit
    int amiibo_index = 0;   // selected virtual Amiibo preset (0..13)
    // Metal Batch 1 optimization diagnostic switches (1 = on, 0 = off)
    int opt_inpass_copy = 1;
    int opt_omit_pfv = 1;
    int opt_defer_clear = 1;
    int opt_inline_bytes = 1;
};

namespace settings {
Settings get();
void set(const Settings& s, bool save = true);  // apply to the running game (and save to settings.ini)
void load(const std::string& path);  // and apply; missing file = defaults
void apply();                         // push the current values into the runtime
}  // namespace settings
