// On-screen keyboard for nn_swkbd & custom Actor ID input, drawn by the ImGui overlay pass.
// Supports both gamepad navigation and direct touch taps in drawable coordinates.
#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <imgui.h>

#include "../src/host/soft_keyboard.h"
#include "../src/input/input.h"

namespace {

constexpr int kCols = 10;
constexpr int kRows = 5;
constexpr int kMaxText = 127;

// Special codes: '\x01' = SHIFT, '\x02' = CANCEL, '\b' = DEL, '\n' = OK
const char kKeysLower[kRows][kCols] = {
    {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'},
    {'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p'},
    {'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', '_'},
    {'\x01', 'z', 'x', 'c', 'v', 'b', 'n', 'm', '-', '\b'},
    {'\x02', ' ', '\n', 0, 0, 0, 0, 0, 0, 0},
};

const char kKeysUpper[kRows][kCols] = {
    {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'},
    {'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P'},
    {'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', '_'},
    {'\x01', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '-', '\b'},
    {'\x02', ' ', '\n', 0, 0, 0, 0, 0, 0, 0},
};

std::mutex g_mu;
char g_text[kMaxText + 1];
uint32_t g_maxLen = 40;
int g_row = 1;
int g_col = 0;
int g_result = 0;
bool g_shown = false;
bool g_shift = false;
uint32_t g_prevButtons = 0;
int g_prevDx = 0;
int g_prevDy = 0;

struct KeyRect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    char ch = 0;
};
KeyRect g_rects[kRows][kCols];
bool g_pointerDown = false;

char key_at(int r, int c) {
    return g_shift ? kKeysUpper[r][c] : kKeysLower[r][c];
}

void append(char ch) {
    const size_t n = strlen(g_text);
    if (n >= g_maxLen || n + 1 >= sizeof(g_text)) return;
    g_text[n] = ch;
    g_text[n + 1] = 0;
}

void backspace() {
    const size_t n = strlen(g_text);
    if (n) g_text[n - 1] = 0;
}

void activate_key(char k) {
    if (k == '\b') backspace();
    else if (k == '\n') {
        g_result = 1;
        g_shown = false;
    } else if (k == '\x01') {
        g_shift = !g_shift;
    } else if (k == '\x02') {
        g_result = -1;
        g_shown = false;
    } else if (k) {
        append(k);
    }
}

void move_to_valid(int dr, int dc) {
    int r = g_row, c = g_col;
    for (int i = 0; i < kRows * kCols; i++) {
        r = (r + dr + kRows) % kRows;
        c = (c + dc + kCols) % kCols;
        if (key_at(r, c)) {
            g_row = r;
            g_col = c;
            return;
        }
    }
}

}  // namespace

void swkbd_ui_precreate(void) {}
void swkbd_ui_pump(void) {}

void swkbd_ui_show(const char* initial, int max_len) {
    std::lock_guard<std::mutex> l(g_mu);
    g_maxLen = max_len > 0 ? (uint32_t)max_len : 40;
    if (g_maxLen > kMaxText) g_maxLen = kMaxText;
    strncpy(g_text, initial ? initial : "", sizeof(g_text) - 1);
    g_text[sizeof(g_text) - 1] = 0;
    g_result = 0;
    g_row = 1;
    g_col = 0;
    g_shift = false;
    g_prevButtons = 0;
    g_prevDx = g_prevDy = 0;
    g_pointerDown = false;
    memset(g_rects, 0, sizeof(g_rects));
    g_shown = true;
}

void swkbd_ui_hide(void) {
    std::lock_guard<std::mutex> l(g_mu);
    g_shown = false;
}

void swkbd_ui_input(uint32_t buttons, float lx, float ly) {
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_shown) return;
    const uint32_t pressed = buttons & ~g_prevButtons;
    g_prevButtons = buttons;

    const float dz = 0.55f;
    int dy = 0, dx = 0;
    if (buttons & input::BTN_UP) dy = -1;
    else if (buttons & input::BTN_DOWN) dy = +1;
    if (buttons & input::BTN_LEFT) dx = -1;
    else if (buttons & input::BTN_RIGHT) dx = +1;
    if (!dy) dy = ly > dz ? -1 : ly < -dz ? +1 : 0;
    if (!dx) dx = lx > dz ? +1 : lx < -dz ? -1 : 0;
    if (dy && dy != g_prevDy) move_to_valid(dy, 0);
    if (dx && dx != g_prevDx) move_to_valid(0, dx);
    g_prevDy = dy;
    g_prevDx = dx;

    if (pressed & input::BTN_X) g_shift = !g_shift;
    if (pressed & input::BTN_B) backspace();
    if (pressed & input::BTN_MINUS) {
        g_result = -1;
        g_shown = false;
        return;
    }
    if (pressed & input::BTN_PLUS) {
        g_result = 1;
        g_shown = false;
        return;
    }
    if (pressed & input::BTN_A) activate_key(key_at(g_row, g_col));
}

void swkbd_ui_pointer(float x, float y, bool down) {
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_shown) return;
    if (down && !g_pointerDown) {
        g_pointerDown = true;
        for (int r = 0; r < kRows; r++) {
            for (int c = 0; c < kCols; c++) {
                const auto& kr = g_rects[r][c];
                if (!kr.ch) continue;
                if (x >= kr.x0 && x <= kr.x1 && y >= kr.y0 && y <= kr.y1) {
                    g_row = r;
                    g_col = c;
                    activate_key(kr.ch);
                    return;
                }
            }
        }
    } else if (!down) {
        g_pointerDown = false;
    }
}

void swkbd_ui_render(void) {
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_shown) return;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImGuiIO& io = ImGui::GetIO();
    const float W = io.DisplaySize.x;
    const float H = io.DisplaySize.y;
    if (W <= 0 || H <= 0) return;

    const float ui = std::max(1.0f, H / 540.0f);
    const float top = H * 0.36f;
    const float pad = 5.0f * ui;
    const float grid_w = std::min(W * 0.94f, 820.0f * ui);
    const float grid_h = (H - top) * 0.88f;
    const float cell_w = (grid_w - pad * (kCols + 1)) / kCols;
    const float cell_h = (grid_h - pad * (kRows + 1)) / kRows;
    const float x0 = (W - grid_w) * 0.5f;
    const float y0 = top + (H - top - grid_h) * 0.5f;

    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, 145));
    dl->AddRectFilled(ImVec2(x0 - 8.0f * ui, top - 62.0f * ui), ImVec2(x0 + grid_w + 8.0f * ui, H - 6.0f * ui),
                      IM_COL32(16, 20, 28, 244), 12.0f * ui);
    dl->AddRect(ImVec2(x0 - 8.0f * ui, top - 62.0f * ui), ImVec2(x0 + grid_w + 8.0f * ui, H - 6.0f * ui),
                IM_COL32(200, 168, 88, 180), 12.0f * ui, 0, 1.5f * ui);

    ImFont* font = ImGui::GetFont();
    const float fs = std::min(cell_h * 0.48f, 22.0f * ui);

    for (int r = 0; r < kRows; r++) {
        for (int c = 0; c < kCols; c++) {
            const char k = key_at(r, c);
            g_rects[r][c] = KeyRect{};
            if (!k) continue;
            float w = cell_w;
            if (r == 4 && c == 1) w = cell_w * 4.0f + pad * 3.0f;  // wide SPACE
            else if (r == 4 && c == 2) w = cell_w * 3.0f + pad * 2.0f;  // wide OK
            float cx = x0 + pad + c * (cell_w + pad);
            if (r == 4 && c == 2) cx = x0 + pad + 5 * (cell_w + pad);
            const ImVec2 a(cx, y0 + pad + r * (cell_h + pad));
            const ImVec2 b(a.x + w, a.y + cell_h);
            g_rects[r][c] = KeyRect{a.x, a.y, b.x, b.y, k};

            const bool sel = (r == g_row && c == g_col);
            const bool active_shift = (k == '\x01' && g_shift);
            ImU32 bg = sel ? IM_COL32(214, 172, 70, 240)
                     : active_shift ? IM_COL32(55, 198, 244, 120)
                     : (k == '\n') ? IM_COL32(55, 198, 244, 72)
                     : IM_COL32(255, 255, 255, 28);
            ImU32 border = sel ? IM_COL32(255, 232, 165, 255)
                         : (k == '\n') ? IM_COL32(55, 198, 244, 210)
                         : IM_COL32(255, 255, 255, 65);
            dl->AddRectFilled(a, b, bg, 8.0f * ui);
            dl->AddRect(a, b, border, 8.0f * ui, 0, 1.5f * ui);

            char single[2] = {k, 0};
            const char* label = k == '\b' ? "DEL"
                              : k == '\n' ? "OK"
                              : k == ' ' ? "SPACE"
                              : k == '\x01' ? (g_shift ? "大写" : "大小写")
                              : k == '\x02' ? "取消"
                              : single;
            const ImVec2 tsz = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
            dl->AddText(font, fs, ImVec2(a.x + (w - tsz.x) * 0.5f, a.y + (cell_h - tsz.y) * 0.5f),
                        sel ? IM_COL32(24, 18, 6, 255) : IM_COL32(242, 245, 248, 245), label);
        }
    }

    char line[kMaxText + 8];
    snprintf(line, sizeof(line), "%s_", g_text);
    dl->AddText(font, 26.0f * ui, ImVec2(x0 + pad, top - 50.0f * ui), IM_COL32(255, 255, 255, 255), line);
    dl->AddText(font, 14.0f * ui, ImVec2(x0 + pad, top - 20.0f * ui), IM_COL32(190, 200, 214, 190),
                "触屏直接点选 · 手柄A确认 / X大小写 / B退格 / +完成");
}

int swkbd_ui_active(void) {
    std::lock_guard<std::mutex> l(g_mu);
    return g_shown ? 1 : 0;
}

int swkbd_ui_poll(void) {
    std::lock_guard<std::mutex> l(g_mu);
    return g_result;
}

void swkbd_ui_reset_result(void) {
    std::lock_guard<std::mutex> l(g_mu);
    g_result = 0;
}

void swkbd_ui_text(char* out, int cap) {
    if (!out || cap <= 0) return;
    std::lock_guard<std::mutex> l(g_mu);
    strncpy(out, g_text, (size_t)cap - 1);
    out[cap - 1] = 0;
}
