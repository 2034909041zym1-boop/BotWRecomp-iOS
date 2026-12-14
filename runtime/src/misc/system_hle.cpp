// proc_ui, sysapp, nn_act, nn_boss, nn_nfp, nn_aoc: the app is always in the foreground, one local
// account (slot 1), no network services, no amiibo, no DLC.
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <sys/stat.h>

#include "../hle.h"
#include "../os.h"
#include "../coreinit/sync.h"
#include "amiibo.h"

// ---- proc_ui -------------------------------------------------------------------------------------
HLE_EXPORT(proc_ui, ProcUIInit) {}
HLE_EXPORT(proc_ui, ProcUIShutdown) {}
HLE_EXPORT(proc_ui, ProcUIRegisterCallback) {}
HLE_EXPORT(proc_ui, ProcUIDrawDoneRelease) {}
// ProcUIStatus ProcUIProcessMessages(bool block): 0 = foreground
HLE_EXPORT(proc_ui, ProcUIProcessMessages) { RET(0); }

// ---- sysapp ----------------------------------------------------------------------------------------
// SYSGetArguments(SysArgs* out): no launch arguments
HLE_EXPORT(sysapp, SYSGetArguments) {
    if (ARG(0)) memset(mem::host(ARG(0)), 0, 0x10);
    RET(0);
}
HLE_EXPORT(sysapp, SYSLaunchMenu) {
    LOG("SYSLaunchMenu: game asked to return to the Wii U menu");
    os::request_exit(0);
}
HLE_EXPORT(sysapp, SYSLaunchSettings) { LOG("SYSLaunchSettings (ignored)"); }

// ---- nn::act (accounts) -------------------------------------------------------------------------------
HLE_EXPORT(nn_act, Initialize__Q2_2nn3actFv) { RET(0); }
HLE_EXPORT(nn_act, Finalize__Q2_2nn3actFv) { RET(0); }
HLE_EXPORT(nn_act, GetSlotNo__Q2_2nn3actFv) { RET(1); }

// ---- nn::boss (SpotPass / play reports): accept and do nothing -------------------------------------
namespace {
constexpr uint32_t kResultOk = 0;
constexpr uint32_t kBossNotRegistered = 0xA0220D00;  // error result for "task not registered"
}  // namespace
HLE_EXPORT(nn_boss, Initialize__Q2_2nn4bossFv) { RET(kResultOk); }
HLE_EXPORT(nn_boss, Finalize__Q2_2nn4bossFv) {}
// Task::Task(): zero the object, return this
HLE_EXPORT(nn_boss, __ct__Q3_2nn4boss4TaskFv) {
    memset(mem::host(ARG(0)), 0, 0x20);
    RET(ARG(0));
}
HLE_EXPORT(nn_boss, __dt__Q3_2nn4boss4TaskFv) { RET(ARG(0)); }
HLE_EXPORT(nn_boss, Initialize__Q3_2nn4boss4TaskFPCc) { RET(kResultOk); }
HLE_EXPORT(nn_boss, IsRegistered__Q3_2nn4boss4TaskCFv) { RET(0); }
HLE_EXPORT(nn_boss, Register__Q3_2nn4boss4TaskFRQ3_2nn4boss11TaskSetting) { RET(kResultOk); }
HLE_EXPORT(nn_boss, Unregister__Q3_2nn4boss4TaskFv) { RET(kResultOk); }
HLE_EXPORT(nn_boss, Run__Q3_2nn4boss4TaskFb) { RET(kResultOk); }
// uint32 Task::GetTurnState(uint32* executionCount): 0 = TASK_STOPPED
HLE_EXPORT(nn_boss, GetTurnState__Q3_2nn4boss4TaskCFPUi) {
    if (ARG(1)) mem::w32(ARG(1), 0);
    RET(0);
}
HLE_EXPORT(nn_boss, GetResult__Q3_2nn4boss4TaskCFPUi) {
    if (ARG(1)) mem::w32(ARG(1), 0);
    RET(0);
}
// TaskResult::TaskResult(nn::Result): store the result
HLE_EXPORT(nn_boss, __ct__Q3_2nn4boss10TaskResultFQ2_2nn6Result) {
    mem::w32(ARG(0), ARG(1));
    RET(ARG(0));
}
HLE_EXPORT(nn_boss, ErrorCode__Q3_2nn4boss10TaskResultCFv) { RET(0); }
HLE_EXPORT(nn_boss, __ct__Q3_2nn4boss17PlayReportSettingFv) {
    memset(mem::host(ARG(0)), 0, 0x20);
    RET(ARG(0));
}
HLE_EXPORT(nn_boss, __dt__Q3_2nn4boss17PlayReportSettingFv) { RET(ARG(0)); }
HLE_EXPORT(nn_boss, Initialize__Q3_2nn4boss17PlayReportSettingFPvUi) {}
HLE_EXPORT(nn_boss, Set__Q3_2nn4boss17PlayReportSettingFPCcUi) { RET(1); }

// ---- nn::nfp (Virtual Amiibo driver + 20-heart Wolf Link) ----------------------------------------
extern std::atomic<int> g_inf_amiibo;

namespace amiibo {
namespace {
constexpr Preset kPresets[] = {
    {"20心 狼林克",           "召唤20心狼伙伴",       {0x01, 0x0d}, 0x00, 0x00, 0x024f, 0x09, true},
    {"鬼神林克 (魔吉拉)",     "鬼神套 / 鬼神大剑",    {0x01, 0x00}, 0x00, 0x00, 0x034c, 0x09, false},
    {"黄昏林克 (伊波娜)",     "伊波娜 / 黄昏之光弓",  {0x01, 0x00}, 0x00, 0x00, 0x034d, 0x09, false},
    {"大乱斗林克 (伊波娜)",   "伊波娜 / 黄昏勇者套",  {0x01, 0x00}, 0x00, 0x00, 0x0004, 0x00, false},
    {"时之笛林克",            "时光套 / 大戈隆之剑",  {0x01, 0x00}, 0x00, 0x00, 0x034b, 0x09, false},
    {"天空之剑林克",          "天空套 / 女神白刃剑",  {0x01, 0x00}, 0x00, 0x00, 0x034e, 0x09, false},
    {"风之杖林克",            "风之套 / 海风回旋镖",  {0x01, 0x00}, 0x00, 0x00, 0x0350, 0x09, false},
    {"旷野 弓箭林克",         "游侠弓 / 食材与箭",    {0x01, 0x00}, 0x00, 0x00, 0x0353, 0x09, false},
    {"旷野 骑马林克",         "旅人马鞍 / 王族之剑",  {0x01, 0x00}, 0x00, 0x00, 0x0354, 0x09, false},
    {"旷野 塞尔达",           "光辉盾 / 宝石矿石",    {0x01, 0x01}, 0x00, 0x00, 0x0356, 0x09, false},
    {"旷野 守护者",           "古代核心 / 古代箭",    {0x01, 0x40}, 0x00, 0x00, 0x0355, 0x09, false},
    {"米法 (英杰)",           "神兽兵装·露塔",        {0x01, 0x07}, 0x00, 0x00, 0x035a, 0x09, false},
    {"力巴尔 (英杰)",         "神兽兵装·梅德",        {0x01, 0x08}, 0x00, 0x00, 0x035b, 0x09, false},
    {"乌尔波扎 (英杰)",       "神兽兵装·娜波力斯",    {0x01, 0x06}, 0x00, 0x00, 0x0359, 0x09, false},
};

enum NfpState : uint32_t {
    kNfpUninit = 0,
    kNfpInit = 1,
    kNfpActive = 2,
    kNfpMounted = 3,
    kNfpRw = 4,
};

std::mutex g_nfp_mu;
uint32_t g_nfp_state = kNfpUninit;
bool g_detecting = false;
bool g_tag_present = false;
int g_selected_idx = 0;
uint32_t g_scan_seq = 1;
uint32_t g_activate_event = 0;
uint32_t g_deactivate_event = 0;
uint32_t g_open_app_id = 0;
uint8_t g_active_uid[10] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0, 0, 0};

void refresh_uid_locked(int idx) {
    uint32_t seq = g_inf_amiibo.load(std::memory_order_relaxed) ? g_scan_seq : 1u;
    g_active_uid[0] = 0x04;
    g_active_uid[1] = (uint8_t)(0x20 + (idx & 0x3F));
    g_active_uid[2] = (uint8_t)(seq & 0xFF);
    g_active_uid[3] = (uint8_t)((seq >> 8) & 0xFF);
    g_active_uid[4] = (uint8_t)((seq >> 16) & 0xFF);
    g_active_uid[5] = (uint8_t)((kPresets[idx].model_id >> 8) & 0xFF);
    g_active_uid[6] = (uint8_t)(kPresets[idx].model_id & 0xFF);
    g_active_uid[7] = g_active_uid[8] = g_active_uid[9] = 0;
}
}  // namespace

int count() { return (int)(sizeof(kPresets) / sizeof(kPresets[0])); }

const Preset& preset(int idx) {
    if (idx < 0 || idx >= count()) idx = 0;
    return kPresets[idx];
}

void trigger_scan(int idx) {
    uint32_t ev = 0;
    {
        std::lock_guard<std::mutex> l(g_nfp_mu);
        if (idx < 0 || idx >= count()) idx = 0;
        g_selected_idx = idx;
        g_scan_seq++;
        refresh_uid_locked(idx);
        g_tag_present = true;
        g_open_app_id = 0;
        if (g_nfp_state != kNfpUninit)
            g_nfp_state = kNfpActive;
        ev = g_activate_event;
    }
    LOG("amiibo: scan queued -> %s (model=0x%04x, seq=%u)", preset(idx).name, preset(idx).model_id, g_scan_seq);
    if (ev) coreinit::signal_event(ev);
}

bool is_scanning() {
    std::lock_guard<std::mutex> l(g_nfp_mu);
    return g_tag_present;
}

const char* last_scanned_name() {
    std::lock_guard<std::mutex> l(g_nfp_mu);
    return preset(g_selected_idx).name;
}
}  // namespace amiibo

static constexpr uint32_t kNfpNotFound = 0xC1B00100u;

HLE_EXPORT(nn_nfp, Initialize__Q2_2nn3nfpFv) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    amiibo::g_nfp_state = amiibo::g_tag_present ? amiibo::kNfpActive : amiibo::kNfpInit;
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, Finalize__Q2_2nn3nfpFv) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    amiibo::g_nfp_state = amiibo::kNfpUninit;
    amiibo::g_detecting = false;
    amiibo::g_tag_present = false;
    amiibo::g_activate_event = 0;
    amiibo::g_deactivate_event = 0;
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, GetNfpState__Q2_2nn3nfpFv) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    RET(amiibo::g_nfp_state);
}
HLE_EXPORT(nn_nfp, StartDetection__Q2_2nn3nfpFv) {
    uint32_t ev = 0;
    {
        std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
        amiibo::g_detecting = true;
        if (amiibo::g_tag_present) {
            amiibo::g_nfp_state = amiibo::kNfpActive;
            ev = amiibo::g_activate_event;
        } else {
            amiibo::g_nfp_state = amiibo::kNfpInit;
        }
    }
    if (ev) coreinit::signal_event(ev);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, StopDetection__Q2_2nn3nfpFv) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    amiibo::g_detecting = false;
    if (amiibo::g_nfp_state != amiibo::kNfpUninit)
        amiibo::g_nfp_state = amiibo::kNfpInit;
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, SetActivateEvent__Q2_2nn3nfpFP7OSEvent) {
    uint32_t ev = ARG(0);
    bool sig = false;
    {
        std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
        amiibo::g_activate_event = ev;
        sig = (ev != 0 && amiibo::g_tag_present && amiibo::g_detecting);
    }
    if (sig) coreinit::signal_event(ev);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, SetDeactivateEvent__Q2_2nn3nfpFP7OSEvent) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    amiibo::g_deactivate_event = ARG(0);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, Mount__Q2_2nn3nfpFv) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present) { RET(kNfpNotFound); return; }
    amiibo::g_nfp_state = amiibo::kNfpRw;
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, MountRom__Q2_2nn3nfpFv) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present) { RET(kNfpNotFound); return; }
    amiibo::g_nfp_state = amiibo::kNfpMounted;
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, Unmount__Q2_2nn3nfpFv) {
    uint32_t deact = 0;
    {
        std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
        amiibo::g_nfp_state = amiibo::kNfpInit;
        amiibo::g_tag_present = false;
        amiibo::g_open_app_id = 0;
        deact = amiibo::g_deactivate_event;
    }
    if (deact) coreinit::signal_event(deact);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, GetTagInfo__Q2_2nn3nfpFPQ3_2nn3nfp7TagInfo) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present || !ARG(0)) { RET(kNfpNotFound); return; }
    uint32_t out = ARG(0);
    memset(mem::host(out), 0, 0x54);
    memcpy(mem::host(out), amiibo::g_active_uid, 10);
    mem::w8(out + 0x0A, 7);       // uidLength
    mem::w32(out + 0x24, 2);      // protocol
    mem::w32(out + 0x28, 2);      // tagType (NTAG215)
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, GetNfpCommonInfo__Q2_2nn3nfpFPQ3_2nn3nfp10CommonInfo) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present || !ARG(0)) { RET(kNfpNotFound); return; }
    uint32_t out = ARG(0);
    memset(mem::host(out), 0, 0x40);
    mem::w16(out + 0x00, 2017);   // lastWriteDate.year
    mem::w8(out + 0x02, 3);       // month
    mem::w8(out + 0x03, 3);       // day
    mem::w16(out + 0x04, 1);      // writeCounter
    mem::w32(out + 0x08, 0xD8);   // applicationAreaSize
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, GetNfpRegisterInfo__Q2_2nn3nfpFPQ3_2nn3nfp12RegisterInfo) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present || !ARG(0)) { RET(kNfpNotFound); return; }
    uint32_t out = ARG(0);
    memset(mem::host(out), 0, 0xA8);
    mem::w16(out + 0x60, 2017);
    mem::w8(out + 0x62, 3);
    mem::w8(out + 0x63, 3);
    const char16_t nick[] = u"Link";
    for (int i = 0; i < 4; i++) mem::w16(out + 0x64 + i * 2, (uint16_t)nick[i]);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, GetNfpRomInfo__Q2_2nn3nfpFPQ3_2nn3nfp7RomInfo) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present || !ARG(0)) { RET(kNfpNotFound); return; }
    const auto& p = amiibo::preset(amiibo::g_selected_idx);
    uint32_t out = ARG(0);
    memset(mem::host(out), 0, 0x36);
    mem::w8(out + 0x00, p.char_id[0]);
    mem::w8(out + 0x01, p.char_id[1]);
    mem::w8(out + 0x02, p.variation);
    mem::w8(out + 0x03, p.figure_type);
    mem::w16(out + 0x04, p.model_id);
    mem::w8(out + 0x06, p.series);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, OpenApplicationArea__Q2_2nn3nfpFUi) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    if (!amiibo::g_tag_present) { RET(kNfpNotFound); return; }
    const auto& p = amiibo::preset(amiibo::g_selected_idx);
    uint32_t app_id = ARG(0);
    if (p.wolf_link_20 && app_id == 0x1019C800u) {
        amiibo::g_open_app_id = app_id;
        RET(kResultOk);
        return;
    }
    RET(0xC1B00180u);  // no application area saved
}
HLE_EXPORT(nn_nfp, ReadApplicationArea__Q2_2nn3nfpFPvUi) {
    std::lock_guard<std::mutex> l(amiibo::g_nfp_mu);
    uint32_t buf = ARG(0);
    uint32_t sz = ARG(1);
    if (!amiibo::g_tag_present || !buf || amiibo::g_open_app_id != 0x1019C800u) {
        RET(0xC1B00180u);
        return;
    }
    uint32_t n = std::min<uint32_t>(sz, 0xD8);
    memset(mem::host(buf), 0, n);
    // TP HD Wolf Link Cave of Shadows save payload: byte 0x16 = 0x50 (20 hearts * 4), 0x17 = max hearts
    if (n > 0x16) mem::w8(buf + 0x16, 0x50);
    if (n > 0x17) mem::w8(buf + 0x17, 0x50);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, GetErrorCode__Q2_2nn3nfpFRCQ2_2nn6Result) { RET(0); }
HLE_EXPORT(nn_nfp, InitializeAmiiboSettingsArgsIn__Q2_2nn3nfpFPQ3_2nn3nfp20AmiiboSettingsArgsIn) {
    memset(mem::host(ARG(0)), 0, 0x60);
    RET(kResultOk);
}
HLE_EXPORT(nn_nfp, SwitchToAmiiboSettings__Q2_2nn3nfpFRCQ3_2nn3nfp20AmiiboSettingsArgsInPCcUi) { RET(kResultOk); }

// ---- nn::aoc (DLC): auto-detect game/aoc/0010 or game/content/0010 ------------------------------
static bool aoc_available() {
    struct stat st;
    return stat((g_game_root + "/aoc/0010").c_str(), &st) == 0 ||
           stat((g_game_root + "/content/0010").c_str(), &st) == 0;
}
HLE_EXPORT(nn_aoc, AOC_Initialize) { RET(0); }
HLE_EXPORT(nn_aoc, AOC_DebugRealDeviceAccess) { RET(0); }
HLE_EXPORT(nn_aoc, AOC_CalculateWorkBufferSize) { RET(0x80 + std::min(ARG(0), 256u) * 0x61); }
// AOC_ListTitle(u32* countOut, AOCTitle* list, maxCount, work, workSize)
HLE_EXPORT(nn_aoc, AOC_ListTitle) {
    if (aoc_available() && ARG(1) && ARG(2) >= 1) {
        memset(mem::host(ARG(1)), 0, 0x68);
        mem::w64(ARG(1) + 0x00, 0x0005000C101C9400ULL);
        mem::w32(ARG(1) + 0x08, 0x00001C94u);
        mem::w16(ARG(1) + 0x0C, 0x0050u);
        strcpy((char*)mem::host(ARG(1) + 0x0E), "/vol/aoc");
        if (ARG(0)) mem::w32(ARG(0), 1);
        LOG("nn_aoc: AOC_ListTitle -> 1 DLC title (/vol/aoc)");
    } else {
        if (ARG(0)) mem::w32(ARG(0), 0);
    }
    RET(0);
}
// AOC_OpenTitle(char* pathOut, AOCTitle* title, work, workSize): path is at AOCTitle+0x0E
HLE_EXPORT(nn_aoc, AOC_OpenTitle) {
    strcpy((char*)mem::host(ARG(0)), mem::str(ARG(1) + 0x0E));
    RET(0);
}
HLE_EXPORT(nn_aoc, AOC_CloseTitle) { RET(0); }
// AOC_GetPurchaseInfo(u32* out, u64 titleId (r5:r6), u16* ids, count, work, workSize)
HLE_EXPORT(nn_aoc, AOC_GetPurchaseInfo) {
    const uint32_t owned = aoc_available() ? 1u : 0u;
    for (uint32_t i = 0; i < ARG(5); i++) mem::w32(ARG(0) + i * 4, owned);
    RET(0);
}

HLE_EXPORT(sysapp, SYSSwitchToEShop) { LOG("SYSSwitchToEShop (ignored)"); }
