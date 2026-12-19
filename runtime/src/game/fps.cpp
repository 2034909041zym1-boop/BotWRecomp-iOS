// 60 fps (--fps 60). Finding and approach credit: Cemu's FPS++ pack (Xalphenos, rajkosto, epigramx,
// Crementif, leoetlino, Pig, Exzap); this is an independent host-side implementation of the same idea.
//
// - Pacing: every frame the GPU waits (GX2SetGPUFence) until the vblank counter, bumped by the game's
//   vsync callback, reaches last frame + interval. The interval is 2 vblanks (30 fps); use 1.
// - Speed: the engine's frame delta (VFR) and UI step assume the interval. Replace them with the
//   measured frame time in 1/30 s units (g_delta: 1.0 at 30 fps, 0.5 at 60), averaged over a few frames.
// - A few systems use hardcoded 30 fps constants; scale those by g_delta too.
// - Some cutscenes are known to crash above 30 fps; hold those at 30.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <thread>

#include "hooks.h"
#include "cheats.h"

namespace {
constexpr int kAvgFrames = 8;
constexpr double kTicksPerSecond = 62156250.0;  // OSGetSystemTime
std::atomic<float> g_delta{1.0f};                // frame time in 1/30 s units (read from audio/game threads)
double g_dt[kAvgFrames];
int g_dt_n = 0;
bool g_cap30 = false;      // a cutscene that must run at 30 fps is playing
uint32_t g_cap_event = 0;  // its event id
// Guard cold-boot / initial world load at 30 fps so BotW's one-time boot lighting/water state initializes cleanly.
// Every target (30/40/45/60) uses the unlocked pacing path once the world is ready. The stock 30 fps path
// waits for whole vblanks, so a frame slower than 33.3 ms snaps down to 20 / 15 fps (60/3, 60/4) instead of
// degrading smoothly like the 60 fps path does. Sleep-based pacing in the vblank hook caps the rate instead.
bool fps60() { return g_boot_world_ready.load(std::memory_order_acquire); }

void data_patches() {
    mem::wf32(0x100775ac, -999.0f);  // Thunderblight Ganon gets thrown off the arena at high fps
    // Note: do NOT overwrite 0x1031e2c0 (1.0f) to 2.0f. BOTW_HOOK(0x037dc360) already supplies g_delta there,
    // and 0x1031e2c0 is shared in .rodata by audio gain paths (0x037dbdfc / 0x037dd4f4) where 2.0f causes +6 dB clipping.
}
}  // namespace

// ---- pacing --------------------------------------------------------------------------------------

// lwz r0, 904(r31): frame interval in vblanks, used for the GX2SetGPUFence value
BOTW_HOOK(0x031faae8) {
    if (fps60()) c->r[0] = g_cap30 ? 2 : 1;
}

// The framework's waitForVBlank (0x031facc4) loops { GX2WaitForVsync; GX2GetSwapStatus } until every
// swap has flipped, so a frame that misses a vblank waits for the next one (30 fps). At 60 fps pace
// with the GPU fence only, so slow frames show at e.g. 45 fps instead of dropping to 30.
BOTW_HOOK(0x031faccc) {  // stwu r1, -32(r1) on entry
    if (g_boot_world_ready.load(std::memory_order_acquire) && !g_cap30) {
        g_skip_vsync_wait = true;
        if (g_target_fps > 0 && g_target_fps <= 60) {
            static int s_last_fps = 0;
            static auto s_next = std::chrono::steady_clock::now();
            auto now = std::chrono::steady_clock::now();
            if (s_last_fps != g_target_fps) {
                s_last_fps = g_target_fps;
                s_next = now;
            }
            const auto period = std::chrono::nanoseconds(1000000000LL / g_target_fps);
            if (now < s_next) {
                std::this_thread::sleep_until(s_next);
                s_next += period;
            } else if (now - s_next < period / 4) {
                s_next += period;
            } else {
                s_next = now + period;
            }
        }
    }
}
BOTW_HOOK(0x031facec) {  // lwz r0, 8(r1): swap count, compared against the flip count in r12 next
    if (g_boot_world_ready.load(std::memory_order_acquire) && !g_cap30) c->r[12] = c->r[0];
}

// stw r0, 120(r30) in the framework's frame function: r0:r12 = OSGetSystemTime ticks since last frame
BOTW_HOOK(0x031fa97c) {
    cheats::on_main_frame(c);
    if (!fps60()) {
        g_dt_n = 0;
        return;
    }
    if (g_dt_n == 0) data_patches();
    uint64_t ticks = ((uint64_t)c->r[0] << 32) | c->r[12];
    // Clamp individual frame delta to <= 1/20 s so a stall or background pause does not skew the next 8 frames.
    g_dt[g_dt_n++ % kAvgFrames] = std::min(ticks / kTicksPerSecond, 0.05);
    int n = std::min(g_dt_n, kAvgFrames);
    double sum = 0;
    for (int k = 0; k < n; k++) sum += g_dt[k];
    // never faster than 60 fps or slower than 20 fps (below that the game slows down, as on hardware)
    g_delta.store((float)std::clamp(sum / n * 30.0, 0.5, 1.5), std::memory_order_relaxed);
}

// ---- game speed ----------------------------------------------------------------------------------

// VFR delta: fdivs f0, f12, f13 (interval / base) before it is stored to +28 and +40
BOTW_HOOK(0x03793378) {
    if (fps60()) c->f[0] = g_delta.load(std::memory_order_relaxed);
}
// VFR delta when the interval did not change: lfs f0, 28(r30) (cached value)
// The game only recomputes the delta when its own interval changes, and that stays 2 vblanks, so after
// switching 60 -> 30 fps in the settings menu the cached 60 fps delta would stick (half speed): restore
// the 30 fps value (interval 2 / base 2 = 1.0) once.
static bool g_delta_cached = false;
BOTW_HOOK(0x0379339c) {
    if (!fps60()) {
        if (g_delta_cached) {
            g_delta_cached = false;
            c->f[0] = 1.0;
            mem::wf32(c->r[30] + 28, 1.0f);
        }
        return;
    }
    g_delta_cached = true;
    const float d = g_delta.load(std::memory_order_relaxed);
    c->f[0] = d;
    mem::wf32(c->r[30] + 28, d);
}
// UI (layout animation) step: fmuls f0, f13, f0 = interval * 0.5
BOTW_HOOK(0x03415c2c) {
    if (fps60()) c->f[0] = g_delta.load(std::memory_order_relaxed);
}

// ---- hardcoded 30 fps constants (each hook follows the lfs that loads it) --------------------------

BOTW_HOOK(0x02d90d30) {  // stamina regen: 30.0
    if (fps60()) c->f[11] = 30.0 / g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x02d90d8c) {  // stamina regen: 30.0
    if (fps60()) c->f[11] = 30.0 / g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x037dc360) {  // audio looping: 1.0
    if (fps60()) c->f[13] = g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x02f62b40) {  // map scrolling: 1.0
    if (fps60()) c->f[0] = g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x020e551c) {  // arrow speed: 30.0 (inverse)
    if (fps60()) c->f[11] = 30.0 * g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x020e731c) {  // arrow speed: 30.0 (inverse)
    if (fps60()) c->f[13] = 30.0 * g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x020e3eb8) {  // arrow bounce / distance: 0.5
    if (fps60()) c->f[13] = 0.5 / g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x020e5398) {  // distance arrows fly straight: 0.5
    if (fps60()) c->f[13] = 0.5 / g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x033609e0) {  // shield surfing: 1.0
    if (fps60()) c->f[0] = g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x02b951f0) {  // vertical sensitivity while using runes: 1.5
    if (fps60()) c->f[11] = 1.5 * g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x02b95240) {  // vertical gyro sensitivity while using runes: 30.0
    if (fps60()) c->f[9] = 30.0 / g_delta.load(std::memory_order_relaxed);
}
BOTW_HOOK(0x02c6b8f4) {  // flurry rush dash distance (compared against 1.0 next)
    if (fps60()) c->f[13] = (float)(c->f[13] / g_delta.load(std::memory_order_relaxed));
}
BOTW_HOOK(0x02d5f760) {  // stamina drain during arrow time
    if (fps60()) c->f[1] = (float)(c->f[1] * g_delta.load(std::memory_order_relaxed));
}
BOTW_HOOK(0x0209ffc0) {  // Master Cycle Zero boost speed: 0.9
    if (fps60()) c->f[0] = (float)(c->f[0] * g_delta.load(std::memory_order_relaxed));
}

// ---- cutscenes that must run at 30 fps -------------------------------------------------------------

// evt::EventFlowBase ctor, lwz r12, 8(r29): name of the event being created; r9 = its id
BOTW_HOOK(0x031d2d2c) {
    if (!fps60() || !c->r[12]) return;
    const char* n = mem::str(c->r[12]);
    if (strncmp(n + 1, "emo", 3) != 0) return;  // "Demo123_4"
    int id = (n[4] - '0') * 1000 + (n[5] - '0') * 100 + (n[6] - '0') * 10 + (n[8] - '0');
    bool cap = id == 3480 || id == 3481     // Rito Village bridge crash
               || id == 1620 || id == 1630 || id == 3340  // end of Vah Ruta crash
               || id == 1690                // intro: Zelda's voice on the black screen
               || (id >= 1100 && id <= 1250 && id % 10 == 0);  // divine beast enter / exit
    if (cap) {
        g_cap30 = true;
        g_cap_event = c->r[9];
    }
}
// evt::EventFlowBase dtor, lwz r11, 636(r30)
BOTW_HOOK(0x031d3798) {
    if (g_cap30 && mem::r32(c->r[30] + 0x274) == g_cap_event) g_cap30 = false;
}

namespace touch {
float camera_speed_mult();
}
// Dynamic touch camera speed boost: 0x02e5c254 returns StickSensitivity float in f1; 0x02e5c2b4 is lwz r0, 0x1c(r1) before blr.
BOTW_HOOK(0x02e5c2b4) {
    c->f[1] *= touch::camera_speed_mult();
}
// Pitch (up/down) camera paths only call 0x02e5f0a4 (not 0x02e5c254) and multiply into f23 right after; scale them equally.
BOTW_HOOK(0x02be8e20) { c->f[23] *= touch::camera_speed_mult(); }
BOTW_HOOK(0x02be8e90) { c->f[23] *= touch::camera_speed_mult(); }
BOTW_HOOK(0x02bf5dac) { c->f[23] *= touch::camera_speed_mult(); }
BOTW_HOOK(0x02bf5e18) { c->f[23] *= touch::camera_speed_mult(); }
