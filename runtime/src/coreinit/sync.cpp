// coreinit synchronization: OSMutex, OSFastMutex, OSEvent, OSSemaphore, OSRendezvous,
// OSMessageQueue and the GHS C-library locks. State lives in the guest structs where games may
// look; mutexes use a lock-free atomic fast path + per-object wait CV, and events/semaphores/
// message queues use per-object locks (no global g_klock bottleneck).
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <unordered_map>

#include "hle.h"
#include "thread.h"

using threads::GuestThread;

namespace {

// Per-object mutex/cv for events, semaphores, rendezvous, message queues (eliminates global g_klock contention).
struct SyncEntry {
    std::mutex mu;
    std::condition_variable cv;
};

constexpr size_t kTlsCacheSize = 64;
constexpr size_t kTlsCacheMask = kTlsCacheSize - 1;

inline size_t sync_hash(uint32_t addr) {
    uint32_t h = addr ^ (addr >> 7) ^ (addr >> 15);
    return (size_t)(h & kTlsCacheMask);
}

std::mutex g_sync_table_mu;
std::unordered_map<uint32_t, SyncEntry*> g_sync_table;

struct SyncTlsSlot {
    uint32_t addr = 0;
    SyncEntry* entry = nullptr;
};

SyncEntry& get_sync(uint32_t obj) {
    thread_local SyncTlsSlot tls[kTlsCacheSize]{};
    auto& slot = tls[sync_hash(obj)];
    if (slot.entry && slot.addr == obj) return *slot.entry;

    SyncEntry* e = nullptr;
    {
        std::lock_guard<std::mutex> l(g_sync_table_mu);
        auto& p = g_sync_table[obj];
        if (!p) p = new SyncEntry();
        e = p;
    }
    slot.addr = obj;
    slot.entry = e;
    return *e;
}

// ---- recursive mutexes (OSMutex, OSFastMutex, GHS locks): lock-free uncontended fast path ----
struct FastMutexEntry {
    std::atomic<GuestThread*> owner{nullptr};
    int count = 0;  // guarded by owner == current thread
    std::atomic<uint32_t> waiters{0};
    std::mutex wait_mu;
    std::condition_variable wait_cv;
};

std::mutex g_mutex_table_mu;
std::unordered_map<uint32_t, FastMutexEntry*> g_mutex_table;

struct MutexTlsSlot {
    uint32_t addr = 0;
    FastMutexEntry* entry = nullptr;
};

FastMutexEntry* get_mutex(uint32_t m) {
    thread_local MutexTlsSlot tls[kTlsCacheSize]{};
    auto& slot = tls[sync_hash(m)];
    if (slot.entry && slot.addr == m) return slot.entry;

    FastMutexEntry* e = nullptr;
    {
        std::lock_guard<std::mutex> l(g_mutex_table_mu);
        auto& p = g_mutex_table[m];
        if (!p) p = new FastMutexEntry();
        e = p;
    }
    slot.addr = m;
    slot.entry = e;
    return e;
}

inline GuestThread* mutex_owner_token() {
    GuestThread* me = threads::current();
    return me ? me : reinterpret_cast<GuestThread*>(uintptr_t(1));
}

void mutex_lock(uint32_t m) {
    GuestThread* me = mutex_owner_token();
    FastMutexEntry* e = get_mutex(m);

    // Fast path 1: recursive lock by current owner (zero atomics!)
    if (e->owner.load(std::memory_order_relaxed) == me) {
        e->count++;
        return;
    }

    // Fast path 2: uncontended acquire (single LSE CAS, zero kernel lock)
    GuestThread* expected = nullptr;
    if (e->owner.compare_exchange_strong(expected, me, std::memory_order_acquire, std::memory_order_relaxed)) {
        e->count = 1;
        return;
    }

    // Contended slow path (Dekker seq_cst protocol with per-mutex wait_mu/wait_cv: zero lost wakeups)
    threads::WaitMark w("mutex", m);
    std::unique_lock<std::mutex> wl(e->wait_mu);
    e->waiters.fetch_add(1, std::memory_order_seq_cst);
    for (;;) {
        GuestThread* exp = nullptr;
        if (e->owner.compare_exchange_strong(exp, me, std::memory_order_seq_cst, std::memory_order_relaxed)) {
            e->count = 1;
            break;
        }
        e->wait_cv.wait(wl);
    }
    e->waiters.fetch_sub(1, std::memory_order_release);
}

bool mutex_trylock(uint32_t m) {
    GuestThread* me = mutex_owner_token();
    FastMutexEntry* e = get_mutex(m);
    if (e->owner.load(std::memory_order_relaxed) == me) {
        e->count++;
        return true;
    }
    GuestThread* expected = nullptr;
    if (e->owner.compare_exchange_strong(expected, me, std::memory_order_acquire, std::memory_order_relaxed)) {
        e->count = 1;
        return true;
    }
    return false;
}

void mutex_unlock(uint32_t m) {
    GuestThread* me = mutex_owner_token();
    FastMutexEntry* e = get_mutex(m);
    if (e->owner.load(std::memory_order_relaxed) != me) {
        GuestThread* cur = threads::current();
        LOG("mutex %08x unlocked by a non-owner (%s)", m, cur ? cur->name.c_str() : "host");
        return;
    }
    if (--e->count > 0) return;

    e->owner.store(nullptr, std::memory_order_seq_cst);
    if (e->waiters.load(std::memory_order_seq_cst) > 0) {
        std::lock_guard<std::mutex> wl(e->wait_mu);
        e->wait_cv.notify_one();
    }
}

void mutex_init(uint32_t m) {
    FastMutexEntry* e = get_mutex(m);
    std::lock_guard<std::mutex> wl(e->wait_mu);
    e->count = 0;
    e->owner.store(nullptr, std::memory_order_seq_cst);
    if (e->waiters.load(std::memory_order_relaxed) > 0) e->wait_cv.notify_all();
}
}  // namespace

HLE_EXPORT(coreinit, OSInitMutex) {
    uint32_t m = ARG(0);
    memset(mem::host(m), 0, 0x2C);
    mem::w32(m, 0x6D557458);  // 'mUtX'
    mutex_init(m);
}
HLE_EXPORT(coreinit, OSLockMutex) { mutex_lock(ARG(0)); }
HLE_EXPORT(coreinit, OSTryLockMutex) { RET(mutex_trylock(ARG(0))); }
HLE_EXPORT(coreinit, OSUnlockMutex) { mutex_unlock(ARG(0)); }
HLE_EXPORT(coreinit, OSFastMutex_Init) {
    memset(mem::host(ARG(0)), 0, 0x2C);
    mem::w32(ARG(0), 0x664D7458);  // 'fMtX'
    mutex_init(ARG(0));
}
HLE_EXPORT(coreinit, OSFastMutex_Lock) { mutex_lock(ARG(0)); }
HLE_EXPORT(coreinit, OSFastMutex_TryLock) { RET(mutex_trylock(ARG(0))); }
HLE_EXPORT(coreinit, OSFastMutex_Unlock) { mutex_unlock(ARG(0)); }

// GHS C/C++ runtime locks: one global recursive lock plus mutexes allocated per object.
HLE_EXPORT(coreinit, __ghsLock) { mutex_lock(0xFFFF0001u); }
HLE_EXPORT(coreinit, __ghsUnlock) { mutex_unlock(0xFFFF0001u); }
HLE_EXPORT(coreinit, __ghs_flock_file) { mutex_lock(0xFFFE0000u + (ARG(0) & 0xFFFF)); }
HLE_EXPORT(coreinit, __ghs_funlock_file) { mutex_unlock(0xFFFE0000u + (ARG(0) & 0xFFFF)); }
// __ghs_mtx_init(void** m): allocate; lock/unlock(void* m); dst(void** m)
HLE_EXPORT(coreinit, __ghs_mtx_init) {
    uint32_t m = mem::sys_alloc(0x2C, 8);
    mutex_init(m);
    mem::w32(ARG(0), m);
}
HLE_EXPORT(coreinit, __ghs_mtx_dst) {}
HLE_EXPORT(coreinit, __ghs_mtx_lock) { mutex_lock(ARG(0)); }
HLE_EXPORT(coreinit, __ghs_mtx_unlock) { mutex_unlock(ARG(0)); }

// ---- events: +0x0C value, +0x20 mode (0 manual reset, 1 auto reset) ----------------------
namespace coreinit {
void init_event(uint32_t e, int initial, int mode) {
    memset(mem::host(e), 0, 0x24);
    mem::w32(e, 0x65566E54);  // 'eVnT'
    mem::w32(e + 0x0C, initial);
    mem::w32(e + 0x20, mode);
}
void signal_event(uint32_t e) {
    SyncEntry& se = get_sync(e);
    std::lock_guard<std::mutex> l(se.mu);
    mem::w32(e + 0x0C, 1);
    if (mem::r32(e + 0x20) == 1) se.cv.notify_one();
    else se.cv.notify_all();
}
}  // namespace coreinit

HLE_EXPORT(coreinit, OSInitEvent) { coreinit::init_event(ARG(0), ARG(1), ARG(2)); }
HLE_EXPORT(coreinit, OSSignalEvent) { coreinit::signal_event(ARG(0)); }
HLE_EXPORT(coreinit, OSResetEvent) {
    uint32_t e = ARG(0);
    SyncEntry& se = get_sync(e);
    std::lock_guard<std::mutex> l(se.mu);
    mem::w32(e + 0x0C, 0);
}
HLE_EXPORT(coreinit, OSWaitEvent) {
    uint32_t e = ARG(0);
    SyncEntry& se = get_sync(e);
    std::unique_lock<std::mutex> l(se.mu);
    if (mem::r32(e + 0x0C) == 0) {
        threads::WaitMark w("event", e);
        se.cv.wait(l, [&] { return mem::r32(e + 0x0C) != 0; });
    }
    if (mem::r32(e + 0x20) == 1) mem::w32(e + 0x0C, 0);
}
// BOOL OSWaitEventWithTimeout(OSEvent*, OSTime timeout_ns)
HLE_EXPORT(coreinit, OSWaitEventWithTimeout) {
    uint32_t e = ARG(0);
    uint64_t ns = ARG64(2);
    SyncEntry& se = get_sync(e);
    std::unique_lock<std::mutex> l(se.mu);
    bool ok = mem::r32(e + 0x0C) != 0;
    if (!ok) {
        threads::WaitMark w("event/timeout", e);
        ok = se.cv.wait_for(l, std::chrono::nanoseconds(ns), [&] { return mem::r32(e + 0x0C) != 0; });
    }
    if (ok && mem::r32(e + 0x20) == 1) mem::w32(e + 0x0C, 0);
    RET(ok);
}

// ---- semaphores: +0x0C count -----------------------------------------------------------------
HLE_EXPORT(coreinit, OSInitSemaphore) {
    uint32_t s = ARG(0);
    memset(mem::host(s), 0, 0x20);
    mem::w32(s, 0x73506852);  // 'sPhR'
    mem::w32(s + 0x0C, ARG(1));
}
HLE_EXPORT(coreinit, OSWaitSemaphore) {
    uint32_t s = ARG(0);
    SyncEntry& se = get_sync(s);
    std::unique_lock<std::mutex> l(se.mu);
    if ((int32_t)mem::r32(s + 0x0C) <= 0) {
        threads::WaitMark w("semaphore", s);
        se.cv.wait(l, [&] { return (int32_t)mem::r32(s + 0x0C) > 0; });
    }
    int32_t v = (int32_t)mem::r32(s + 0x0C);
    mem::w32(s + 0x0C, v - 1);
    RET(v);
}
HLE_EXPORT(coreinit, OSSignalSemaphore) {
    uint32_t s = ARG(0);
    SyncEntry& se = get_sync(s);
    std::lock_guard<std::mutex> l(se.mu);
    int32_t v = (int32_t)mem::r32(s + 0x0C);
    mem::w32(s + 0x0C, v + 1);
    se.cv.notify_one();
    RET(v);
}
HLE_EXPORT(coreinit, OSGetSemaphoreCount) {
    uint32_t s = ARG(0);
    SyncEntry& se = get_sync(s);
    std::lock_guard<std::mutex> l(se.mu);
    RET(mem::r32(s + 0x0C));
}

// ---- rendezvous: core[3] arrival flags ---------------------------------------------------------
HLE_EXPORT(coreinit, OSInitRendezvous) {
    memset(mem::host(ARG(0)), 0, 0x10);
}
// BOOL OSWaitRendezvous(OSRendezvous*, uint32_t coreMask)
HLE_EXPORT(coreinit, OSWaitRendezvous) {
    uint32_t r = ARG(0), mask = ARG(1);
    int core = c->core;
    SyncEntry& se = get_sync(r);
    threads::WaitMark w("rendezvous", r);
    std::unique_lock<std::mutex> l(se.mu);
    mem::w32(r + 4 * core, 1);
    se.cv.notify_all();
    se.cv.wait(l, [&] {
        for (int k = 0; k < 3; k++)
            if ((mask & (1u << k)) && !mem::r32(r + 4 * k)) return false;
        return true;
    });
    RET(1);
}

// ---- message queues --------------------------------------------------------------------------
// +0x2C messages, +0x30 capacity, +0x34 first, +0x38 used; message = 16 bytes
namespace {
constexpr uint32_t Q_MSGS = 0x2C, Q_CAP = 0x30, Q_FIRST = 0x34, Q_USED = 0x38;
}
HLE_EXPORT(coreinit, OSInitMessageQueue) {
    uint32_t q = ARG(0);
    memset(mem::host(q), 0, 0x3C);
    mem::w32(q, 0x6D536751);  // 'mSgQ'
    mem::w32(q + Q_MSGS, ARG(1));
    mem::w32(q + Q_CAP, ARG(2));
}
// BOOL OSSendMessage(q, msg, flags): flags 1 = block, 2 = jam (front)
HLE_EXPORT(coreinit, OSSendMessage) {
    uint32_t q = ARG(0), msg = ARG(1), flags = ARG(2);
    SyncEntry& se = get_sync(q);
    std::unique_lock<std::mutex> l(se.mu);
    uint32_t cap = mem::r32(q + Q_CAP);
    if (mem::r32(q + Q_USED) >= cap) {
        if (!(flags & 1)) {
            RET(0);
            return;
        }
        threads::WaitMark w("msgq send", q);
        se.cv.wait(l, [&] { return mem::r32(q + Q_USED) < cap; });
    }
    uint32_t first = mem::r32(q + Q_FIRST), used = mem::r32(q + Q_USED);
    uint32_t slot;
    if (flags & 2) {
        first = (first + cap - 1) % cap;
        mem::w32(q + Q_FIRST, first);
        slot = first;
    } else {
        slot = (first + used) % cap;
    }
    memcpy(mem::host(mem::r32(q + Q_MSGS) + slot * 16), mem::host(msg), 16);
    mem::w32(q + Q_USED, used + 1);
    se.cv.notify_all();
    RET(1);
}
// BOOL OSReceiveMessage(q, msg, flags): flags 1 = block
HLE_EXPORT(coreinit, OSReceiveMessage) {
    uint32_t q = ARG(0), msg = ARG(1), flags = ARG(2);
    SyncEntry& se = get_sync(q);
    std::unique_lock<std::mutex> l(se.mu);
    if (mem::r32(q + Q_USED) == 0) {
        if (!(flags & 1)) {
            RET(0);
            return;
        }
        threads::WaitMark w("msgq receive", q);
        se.cv.wait(l, [&] { return mem::r32(q + Q_USED) != 0; });
    }
    uint32_t first = mem::r32(q + Q_FIRST), cap = mem::r32(q + Q_CAP);
    memcpy(mem::host(msg), mem::host(mem::r32(q + Q_MSGS) + first * 16), 16);
    mem::w32(q + Q_FIRST, (first + 1) % cap);
    mem::w32(q + Q_USED, mem::r32(q + Q_USED) - 1);
    se.cv.notify_all();
    RET(1);
}
HLE_EXPORT(coreinit, OSPeekMessage) {
    uint32_t q = ARG(0), msg = ARG(1);
    SyncEntry& se = get_sync(q);
    std::lock_guard<std::mutex> l(se.mu);
    if (mem::r32(q + Q_USED) == 0) {
        RET(0);
        return;
    }
    if (msg) memcpy(mem::host(msg), mem::host(mem::r32(q + Q_MSGS) + mem::r32(q + Q_FIRST) * 16), 16);
    RET(1);
}
