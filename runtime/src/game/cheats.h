#pragma once
#include <stdint.h>
#include <string>

struct PPCContext;

namespace cheats {

struct ItemEntry {
    const char* name;
    const char* actor_id;
    int category;     // 0=武器, 1=弓箭, 2=盾牌, 3=箭矢, 4=防具, 5=素材与食物
    int default_val;  // weapons/bows/shields: durability*100; armor: 1; arrows/materials: qty
    bool is_weapon;   // eligible for modifier (AttackUp / DurabilityUp / FiveShot)
};

// Catalog & modifiers for the UI
int item_count();
const ItemEntry& item_at(int idx);
int item_count_in_category(int category);
int item_index_in_category(int category, int pos);

// Modifier preset indices: 0=无词条, 1=攻击力大提升, 2=耐久力大提升, 3=五连发(弓)
const char* modifier_label(int mod_idx);

// Thread-safe action queues called from UI / gamepad (executed on main guest frame)
void queue_spawn_item(const char* label, const char* actor_id, int value, int category, int mod_idx);
void queue_add_rupees(int delta, bool set_max);
void queue_full_heal();
void queue_add_korok(int delta);
void queue_add_spirit_orbs(int delta);
void queue_clear_weather();

// Toast notification banner (UTF-8 string + remaining seconds)
void push_toast(const std::string& msg);
bool get_active_toast(std::string& out_msg, float& out_alpha);

// Called from fps.cpp BOTW_HOOK(0x031fa97c) on every guest frame
void on_main_frame(PPCContext* c);

}  // namespace cheats
