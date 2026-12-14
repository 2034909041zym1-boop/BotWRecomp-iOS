// In-game Sheikah Slate Control Center state & navigation (rendered by cemu_shims/overlay_menu.cpp).
#pragma once
#include <string>
#include <vector>

namespace menu {

enum Tab : int {
    kTabGfx = 0,
    kTabControls = 1,
    kTabCheats = 2,
    kTabItems = 3,
    kTabAmiibo = 4,
    kTabCount = 5,
};

struct Row {
    enum Kind { kToggle = 0, kStepper = 1, kSegmented = 2, kAction = 3 };
    std::string label;
    std::string value;
    std::string hint;
    Kind kind = kStepper;
    bool active = false;
    bool restart_badge = false;
    int seg_idx = 0;
    int seg_count = 0;
    const char* seg_labels[4] = {};
};

struct View {
    bool open = false;
    int tab = 0;
    int subtab = 0;
    int cursor = 0;
    int item_mod = 0;
    int item_qty_idx = 1;  // 0=x10, 1=x50, 2=x99
    std::vector<Row> rows;
};

void toggle();
void close();
bool is_open();

void move(int delta);    // gamepad D-pad/stick vertical movement
void change(int delta);  // gamepad D-pad/stick horizontal change / value step
void activate();         // gamepad A: toggle, run action, spawn item, or trigger Amiibo

int tab();
void set_tab(int t);
void switch_tab(int delta);

int subtab();
void set_subtab(int st);
void switch_subtab(int delta);

int item_mod();
void set_item_mod(int m);
int item_qty_idx();
void set_item_qty_idx(int q);
int item_qty_value();

void apply_gfx_preset(int preset_idx);  // 0=省电, 1=均衡, 2=极清画质
void click(int index, int dir);         // click row or segment/stepper (dir=-1/0/+1, or seg index)
void trigger_item_card(int card_pos);
void trigger_amiibo_card(int amiibo_idx);
void open_custom_item_keyboard();

bool consume_scroll_request();
View view();

// Panel & close button rects in normalized screen coordinates (0..1) for touch_close
void set_rects(const float panel[4], const float close_btn[4]);
void rects(float panel[4], float close_btn[4]);
bool touch_close(float nx, float ny);

void pointer(float x, float y, bool down);
void pointer_state(float* x, float* y, bool* down);

// Safe-area insets in drawable pixels
void set_safe_area(float left, float top, float right, float bottom);
void safe_area(float* left, float* top, float* right, float* bottom);

}  // namespace menu
