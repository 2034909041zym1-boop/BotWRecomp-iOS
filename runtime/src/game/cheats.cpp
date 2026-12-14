// Built-in Cheat Engine & Real-Time Item Spawner for BotWRecomp.
// All BOTW_HOOK addresses are verified against U-King.rpx (v208) .text.
#include "cheats.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../hle.h"
#include "../input/input.h"
#include "../log.h"
#include "hooks.h"

extern std::atomic<int> g_cheat_durability;
extern std::atomic<int> g_cheat_stamina;
extern std::atomic<int> g_cheat_hearts;
extern std::atomic<int> g_cheat_arrows;
extern std::atomic<int> g_cheat_champions;
extern std::atomic<int> g_cheat_rain_climb;
extern std::atomic<int> g_cheat_master_cycle;
extern std::atomic<int> g_cheat_speed;
extern std::atomic<int> g_cheat_moon_jump;
extern std::atomic<int> g_cheat_one_hit;
extern std::atomic<int> g_time_scale;
extern std::atomic<int> g_inf_amiibo;

extern "C" void botw_menu_request_step(int frames);
extern "C" void botw_menu_consume_step();

namespace cheats {
std::atomic<int> g_clear_weather_frames{0};

uint32_t player_ptr() {
    uint32_t ps = mem::r32(kPlayerStatusPtr);
    if (!ps) return 0;
    return mem::r32(ps + 48);
}

namespace {

constexpr uint32_t kSafeStringVtable = 0x10263910u;
constexpr uint32_t kPauseMenuDataMgrPtr = 0x10469978u;
constexpr uint32_t kPauseMenuItemGetFn = 0x02eb53e4u;
constexpr uint32_t kPauseMenuUpdateFn = 0x02eb5d38u;
constexpr uint32_t kGdtMgrPtr = 0x1046d5b0u;
constexpr uint32_t kTriggerParamGetS32Fn = 0x0322b4d0u;
constexpr uint32_t kSetCurrentRupeeFn = 0x02e17f58u;
constexpr uint32_t kPlayerStatusPtr = 0x10463f38u;

const ItemEntry kCatalog[] = {
    // 0: 武器
    {"大师之剑",       "Weapon_Sword_070",  0, 4000, true},
    {"近卫之剑",       "Weapon_Sword_047",  0, 3000, true},
    {"兽神剑",         "Weapon_Sword_018",  0, 5000, true},
    {"古代兵装·剑",    "Weapon_Sword_023",  0, 5400, true},
    {"七宝匕首",       "Weapon_Sword_052",  0, 6000, true},
    {"女神的白刃剑",   "Weapon_Sword_057",  0, 4500, true},
    {"近卫双手剑",     "Weapon_Lsword_047", 0, 3000, true},
    {"兽神大剑",       "Weapon_Lsword_018", 0, 5000, true},
    {"鬼神大剑",       "Weapon_Lsword_060", 0, 4500, true},
    {"古代兵装·大剑",  "Weapon_Lsword_023", 0, 5000, true},
    {"光鳞之枪",       "Weapon_Spear_050",  0, 7000, true},
    {"兽神枪",         "Weapon_Spear_018",  0, 4500, true},
    // 1: 弓箭
    {"光之弓箭",       "Weapon_Bow_071",    1, 10000, true},
    {"黄昏之光弓",     "Weapon_Bow_072",    1, 10000, true},
    {"兽神弓",         "Weapon_Bow_032",    1, 4500,  true},
    {"古代兵装·弓",    "Weapon_Bow_023",    1, 12000, true},
    {"大鹫弓",         "Weapon_Bow_028",    1, 6000,  true},
    {"一心之弓",       "Weapon_Bow_029",    1, 4500,  true},
    {"近卫之弓",       "Weapon_Bow_033",    1, 3000,  true},
    // 2: 盾牌
    {"海利亚盾",       "Weapon_Shield_030", 2, 80000, true},
    {"古代兵装·盾",    "Weapon_Shield_038", 2, 3200,  true},
    {"兽神盾",         "Weapon_Shield_018", 2, 2000,  true},
    {"七宝盾",         "Weapon_Shield_037", 2, 6000,  true},
    {"近卫盾",         "Weapon_Shield_033", 2, 1600,  true},
    // 3: 箭矢
    {"木箭",           "NormalArrow",       3, 50, false},
    {"火箭",           "FireArrow",         3, 50, false},
    {"冰箭",           "IceArrow",          3, 50, false},
    {"电箭",           "ElectricArrow",     3, 50, false},
    {"炸弹箭",         "BombArrow_A",       3, 50, false},
    {"古代兵装·箭",    "AncientArrow",      3, 50, false},
    // 4: 防具
    {"英杰服",         "Armor_116_Upper",   4, 1, false},
    {"克洛格的面具",   "Armor_176_Head",    4, 1, false},
    {"魔吉拉的面具",   "Armor_172_Head",    4, 1, false},
    {"蛮族头盔",       "Armor_048_Head",    4, 1, false},
    {"蛮族服",         "Armor_048_Upper",   4, 1, false},
    {"蛮族短裤",       "Armor_048_Lower",   4, 1, false},
    {"潜行面罩",       "Armor_012_Head",    4, 1, false},
    {"潜行紧身服",     "Armor_012_Upper",   4, 1, false},
    {"潜行紧身裤",     "Armor_012_Lower",   4, 1, false},
    {"攀登头巾",       "Armor_014_Head",    4, 1, false},
    {"攀登护手",       "Armor_014_Upper",   4, 1, false},
    {"攀登鞋",         "Armor_014_Lower",   4, 1, false},
    {"古代兵装·头盔",  "Armor_021_Head",    4, 1, false},
    {"古代兵装·上身铠","Armor_021_Upper",   4, 1, false},
    {"古代兵装·下身铠","Armor_021_Lower",   4, 1, false},
    {"鬼神帽子",       "Armor_225_Head",    4, 1, false},
    {"鬼神服",         "Armor_225_Upper",   4, 1, false},
    {"鬼神靴",         "Armor_225_Lower",   4, 1, false},
    // 5: 素材与食物
    {"生命榴莲",       "Item_Fruit_D",      5, 20, false},
    {"生命大萝卜",     "Item_PlantGet_C",   5, 20, false},
    {"潜行草",         "Item_PlantGet_I",   5, 20, false},
    {"钻石",           "Item_Ore_A",        5, 20, false},
    {"星星碎片",       "Item_Ore_J",        5, 20, false},
    {"巨大的古代核心", "Item_Enemy_31",     5, 20, false},
    {"古代核心",       "Item_Enemy_30",     5, 20, false},
    {"怪物精华",       "Item_Material_08",  5, 20, false},
    {"精灵",           "Animal_Insect_F",   5, 10, false},
    {"烤生命榴莲",     "Item_Roast_09",     5, 10, false},
    {"烤苹果",         "Item_Roast_03",     5, 20, false},
};

struct PendingAction {
    enum Kind { SpawnItem, AddRupees, FullHeal, ClearWeather } kind;
    std::string label;
    std::string actor_id;
    int value = 0;
    uint32_t mod_flags = 0;
    int32_t mod_val = 0;
    bool set_max = false;
};

std::mutex g_act_mu;
std::vector<PendingAction> g_actions;

std::mutex g_toast_mu;
std::string g_toast_msg;
uint64_t g_toast_until_ms = 0;

void write_safe_string(uint32_t ss_addr, uint32_t str_addr, const char* text) {
    strcpy((char*)mem::host(str_addr), text);
    mem::w32(ss_addr + 0x00, str_addr);
    mem::w32(ss_addr + 0x04, kSafeStringVtable);
}

}  // namespace

int item_count() { return (int)(sizeof(kCatalog) / sizeof(kCatalog[0])); }

const ItemEntry& item_at(int idx) {
    if (idx < 0 || idx >= item_count()) idx = 0;
    return kCatalog[idx];
}

int item_count_in_category(int category) {
    int n = 0;
    for (int i = 0; i < item_count(); i++)
        if (kCatalog[i].category == category) n++;
    return n;
}

int item_index_in_category(int category, int pos) {
    int cur = 0;
    for (int i = 0; i < item_count(); i++) {
        if (kCatalog[i].category == category) {
            if (cur == pos) return i;
            cur++;
        }
    }
    return -1;
}

const char* modifier_label(int mod_idx) {
    switch (mod_idx) {
    case 1: return "攻击+";
    case 2: return "耐久+";
    case 3: return "五连发";
    default: return "无词条";
    }
}

void push_toast(const std::string& msg) {
    std::lock_guard<std::mutex> l(g_toast_mu);
    g_toast_msg = msg;
    g_toast_until_ms = SDL_GetTicks() + 2400;
}

bool get_active_toast(std::string& out_msg, float& out_alpha) {
    std::lock_guard<std::mutex> l(g_toast_mu);
    uint64_t now = SDL_GetTicks();
    if (g_toast_msg.empty() || now >= g_toast_until_ms) return false;
    uint64_t rem = g_toast_until_ms - now;
    out_msg = g_toast_msg;
    out_alpha = rem < 400 ? (float)rem / 400.0f : 1.0f;
    return true;
}

void queue_spawn_item(const char* label, const char* actor_id, int value, int category, int mod_idx) {
    if (!actor_id || !actor_id[0]) return;
    uint32_t m_flags = 0;
    int32_t m_val = 0;
    const char* mod_txt = "";
    if (category <= 2 && mod_idx > 0) {
        if (mod_idx == 1) {
            m_flags = (category == 2) ? 0x80000100u : 0x80000001u;
            m_val = 25;
            mod_txt = (category == 2) ? " (防御+)" : " (攻击+)";
        } else if (mod_idx == 2) {
            m_flags = 0x80000002u;
            m_val = 20;
            mod_txt = " (耐久+)";
        } else if (mod_idx == 3) {
            if (category == 1) {
                m_flags = 0x80000010u;
                m_val = 5;
                mod_txt = " (5连发)";
            } else {
                m_flags = (category == 2) ? 0x80000100u : 0x80000001u;
                m_val = 25;
                mod_txt = (category == 2) ? " (防御+)" : " (攻击+)";
            }
        }
    }
    PendingAction a;
    a.kind = PendingAction::SpawnItem;
    a.label = std::string(label && label[0] ? label : actor_id) + mod_txt;
    a.actor_id = actor_id;
    a.value = value;
    a.mod_flags = m_flags;
    a.mod_val = m_val;
    {
        std::lock_guard<std::mutex> l(g_act_mu);
        g_actions.push_back(std::move(a));
    }
    botw_menu_request_step(3);
    push_toast(std::string("已添加 ") + (label && label[0] ? label : actor_id) + mod_txt);
}

void queue_add_rupees(int delta, bool set_max) {
    PendingAction a;
    a.kind = PendingAction::AddRupees;
    a.value = delta;
    a.set_max = set_max;
    {
        std::lock_guard<std::mutex> l(g_act_mu);
        g_actions.push_back(std::move(a));
    }
    botw_menu_request_step(3);
    push_toast(set_max ? "卢比已设为 999,999" : "卢比 +10,000");
}

void queue_full_heal() {
    PendingAction a;
    a.kind = PendingAction::FullHeal;
    {
        std::lock_guard<std::mutex> l(g_act_mu);
        g_actions.push_back(std::move(a));
    }
    botw_menu_request_step(2);
    push_toast("生命与精力已回满");
}

void queue_add_korok(int delta) {
    queue_spawn_item("克洛格的果实", "Obj_KorokNuts", delta, 5, 0);
}

void queue_add_spirit_orbs(int delta) {
    queue_spawn_item("克服之证", "Obj_DungeonClearSeal", delta, 5, 0);
}

void queue_clear_weather() {
    PendingAction a;
    a.kind = PendingAction::ClearWeather;
    {
        std::lock_guard<std::mutex> l(g_act_mu);
        g_actions.push_back(std::move(a));
    }
    botw_menu_request_step(4);
    push_toast("已切换为晴朗天气");
}

void on_main_frame(PPCContext* c) {
    botw_menu_consume_step();

    std::vector<PendingAction> todo;
    {
        std::lock_guard<std::mutex> l(g_act_mu);
        if (g_actions.empty()) return;
        todo.swap(g_actions);
    }

    uint32_t pmdm = mem::r32(kPauseMenuDataMgrPtr);
    if (!pmdm) {
        push_toast("请先进入游戏世界再操作");
        return;
    }

    uint32_t orig_sp = c->r[1];
    uint32_t scratch = (orig_sp - 0x240u) & ~0xFu;
    c->r[1] = scratch - 0x40u;

    for (const auto& a : todo) {
        if (a.kind == PendingAction::SpawnItem) {
            uint32_t str_addr = scratch;
            uint32_t ss_addr = scratch + 0x90;
            uint32_t mod_addr = 0;
            write_safe_string(ss_addr, str_addr, a.actor_id.c_str());
            if (a.mod_flags != 0) {
                mod_addr = scratch + 0xA0;
                mem::w32(mod_addr + 0x00, a.mod_flags);
                mem::w32(mod_addr + 0x04, (uint32_t)a.mod_val);
            }
            guest_call(c, kPauseMenuItemGetFn, {pmdm, ss_addr, (uint32_t)a.value, mod_addr});
            guest_call(c, kPauseMenuUpdateFn, {pmdm});
            LOG("cheats: itemGet(%s, %d, 0x%x)", a.actor_id.c_str(), a.value, a.mod_flags);
        } else if (a.kind == PendingAction::AddRupees) {
            int32_t next = 999999;
            if (!a.set_max) {
                int32_t cur = 0;
                uint32_t gdt = mem::r32(kGdtMgrPtr);
                uint32_t tp_holder = gdt ? mem::r32(gdt + 0x710) : 0;
                uint32_t tp = tp_holder ? mem::r32(tp_holder) : 0;
                if (tp) {
                    uint32_t str_addr = scratch;
                    uint32_t ss_addr = scratch + 0x90;
                    uint32_t out_addr = scratch + 0xB0;
                    write_safe_string(ss_addr, str_addr, "CurrentRupee");
                    mem::w32(out_addr, 0);
                    guest_call(c, kTriggerParamGetS32Fn, {tp, out_addr, ss_addr, 0, 1});
                    cur = (int32_t)mem::r32(out_addr);
                }
                next = std::min<int32_t>(999999, cur + a.value);
            }
            guest_call(c, kSetCurrentRupeeFn, {(uint32_t)next, 0});
            LOG("cheats: rupee -> %d", next);
        } else if (a.kind == PendingAction::FullHeal) {
            uint32_t ps = mem::r32(kPlayerStatusPtr);
            uint32_t player = ps ? mem::r32(ps + 48) : 0;
            if (ps && player) {
                int32_t max_life = (int32_t)mem::rf32(ps + 100);
                float max_stam = mem::rf32(ps + 104);
                if (max_life > 0) mem::w32(player + 4896, (uint32_t)max_life);
                if (max_stam > 0.0f) mem::wf32(player + 4900, max_stam);
            }
        } else if (a.kind == PendingAction::ClearWeather) {
            g_clear_weather_frames.store(180, std::memory_order_relaxed);
        }
    }

    c->r[1] = orig_sp;
}

}  // namespace cheats

// ---- Gameplay Cheat Hooks (all verified against U-King.rpx) -------------------------------------

// 1. Infinite Durability (weapons, bows, shields & Master Sword)
BOTW_HOOK(0x024acbf4) {
    if (g_cheat_durability.load(std::memory_order_relaxed))
        c->f[31] = 0.0;
}

// 2. Infinite Stamina
BOTW_HOOK(0x02d90cc0) {
    if (g_cheat_stamina.load(std::memory_order_relaxed) && c->f[29] < c->f[1])
        c->f[29] = c->f[1];
}

// 3. Infinite Hearts / Invincibility
BOTW_HOOK(0x02d452b0) {
    if (g_cheat_hearts.load(std::memory_order_relaxed)) {
        int32_t max_hp = (int32_t)c->r[3];
        if ((int32_t)c->r[31] < max_hp) c->r[31] = (uint32_t)max_hp;
        if (c->r[28]) mem::w32(c->r[28], (uint32_t)max_hp);
    }
}

// 4. Infinite Arrows
BOTW_HOOK(0x02eb6758) {
    if (g_cheat_arrows.load(std::memory_order_relaxed))
        c->r[0] += c->r[24];
}

// 5. Champion Abilities (Mipha, Daruk, Revali, Urbosa)
BOTW_HOOK(0x02d91dbc) {
    if (g_cheat_champions.load(std::memory_order_relaxed))
        c->f[0] = (float)(c->f[13] * c->f[12]);
}
BOTW_HOOK(0x02d74490) {
    if (g_cheat_champions.load(std::memory_order_relaxed))
        c->r[0] = c->r[11];
}
BOTW_HOOK(0x02ce0328) {
    if (g_cheat_champions.load(std::memory_order_relaxed))
        c->r[5] += 1;
}
BOTW_HOOK(0x02d741c8) {
    if (g_cheat_champions.load(std::memory_order_relaxed)) {
        c->r[11] += 1;
        int32_t v = (int32_t)c->r[11];
        c->cr0 = (v < 0 ? 8u : (v > 0 ? 4u : 2u)) | (c->xer >> 31);
    }
}

// 6. Rain Climbing No-Slip
BOTW_HOOK(0x02d8214c) {
    if (g_cheat_rain_climb.load(std::memory_order_relaxed))
        c->r[3] = 0;
}

// 7. Master Cycle Zero (infinite fuel + summon in all regions)
BOTW_HOOK(0x020957dc) {
    if (g_cheat_master_cycle.load(std::memory_order_relaxed))
        c->f[12] = c->f[0];
}
BOTW_HOOK(0x02a32a30) {
    if (g_cheat_master_cycle.load(std::memory_order_relaxed))
        c->r[3] = 1;
}

// 8. Infinite Amiibo (bypass daily per-figure limit)
BOTW_HOOK(0x029e949c) {
    if (g_inf_amiibo.load(std::memory_order_relaxed))
        c->r[29] = c->r[11];
}

// 9. Day Time Speed (0=1.0x, 1=0.5x, 2=0.25x)
BOTW_HOOK(0x0365ff78) {
    int mode = g_time_scale.load(std::memory_order_relaxed);
    if (mode == 1) c->f[7] *= 0.5;
    else if (mode == 2) c->f[7] *= 0.25;
}
BOTW_HOOK(0x03660154) {
    int mode = g_time_scale.load(std::memory_order_relaxed);
    if (mode == 1) c->f[9] *= 0.5;
    else if (mode == 2) c->f[9] *= 0.25;
}

// 10. Force Clear Weather (brief override window)
BOTW_HOOK(0x03668fc4) {
    int n = cheats::g_clear_weather_frames.load(std::memory_order_relaxed);
    if (n > 0) {
        cheats::g_clear_weather_frames.store(n - 1, std::memory_order_relaxed);
        c->r[26] = 0;
    }
}
BOTW_HOOK(0x03668fd8) {
    if (cheats::g_clear_weather_frames.load(std::memory_order_relaxed) > 0)
        c->f[7] = 0.0;
}

// 11. Movement Speed & Moon Jump (Player::move -> CharacterController::move, r5 = &Player->mVelocity)
static void apply_move_mods(PPCContext* c) {
    uint32_t vel_ptr = c->r[5];
    if (!vel_ptr) return;
    int spd = g_cheat_speed.load(std::memory_order_relaxed);
    if (spd > 0) {
        float vx = mem::rf32(vel_ptr + 0);
        float vz = mem::rf32(vel_ptr + 8);
        float mag = sqrtf(vx * vx + vz * vz);
        if (std::isfinite(mag) && mag > 0.001f && mag < 40.0f) {
            float mult = (spd == 1) ? 1.5f : 2.0f;
            mem::wf32(vel_ptr + 0, vx * mult);
            mem::wf32(vel_ptr + 8, vz * mult);
        }
    }
    if (g_cheat_moon_jump.load(std::memory_order_relaxed) && (input::current_buttons() & input::BTN_X)) {
        float vy = mem::rf32(vel_ptr + 4);
        if (std::isfinite(vy) && vy < 9.5f)
            mem::wf32(vel_ptr + 4, 9.5f);
    }
}
BOTW_HOOK(0x02d5ef28) { apply_move_mods(c); }
BOTW_HOOK(0x02d5ef78) { apply_move_mods(c); }

// 12. One-Hit Kill (restricted to attacks owned by Player)
static bool is_player_attack(PPCContext* c) {
    if (c->r[1] && mem::r32(c->r[1] + 12) != 0) return true;
    uint32_t pl = cheats::player_ptr();
    return pl != 0 && c->r[5] == pl;
}
BOTW_HOOK(0x022004ac) {
    if (g_cheat_one_hit.load(std::memory_order_relaxed) && is_player_attack(c))
        c->r[4] = 99999u;
}
BOTW_HOOK(0x02211c64) {
    if (g_cheat_one_hit.load(std::memory_order_relaxed) && is_player_attack(c))
        c->r[4] = 99999u;
}
