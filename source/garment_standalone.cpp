/* Built-in standalone GTA VI 1.0.2.1 garment runtime for BathroomNeeds.asi.
   Allows full 3D pants mesh sculpting (0x4042), pants-only material darkening (0x4D36F0),
   localized gm_l01_* garment bones + damped walking spring (0x04DA5740 / 0x04DA4DB0),
   Blender .obj export/morphs, and Showcase Sweatpants equip WITH NORMAL STOCK KEROSENE.ASI!

   Hard rules preserved:
   - Zero ReShade, zero global PED::*WETNESS*, zero body-fat/anatomy inflation.
   - All 1.0.2.1 RVAs & native hashes are byte-checked against game build 1794606036.
   - Two-layer C++ try/catch(...) + Windows SEH __try/__except firewall on every entry.
   - Coexists cleanly with stock Kerosene Body Shape (skips 0x04DA5740 if KEROSENE_POSE_HOOK exists).
   - Full reversibility on clean, character/outfit switch, or DLL unload. */

#include "garment_standalone.h"

#if defined(_WIN32) && (defined(_MSC_VER) || (defined(__clang__) && defined(__MINGW32__)))

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

#include "../Shape/garment_deform.h"

extern "C" {
__declspec(dllimport) BOOL nativeExists(uint64_t id);
__declspec(dllimport) void nativeInit(uint64_t id);
__declspec(dllimport) void nativePush64(uint64_t value);
__declspec(dllimport) uint64_t *nativeCall(void);
__declspec(dllimport) void showNotification(const char *text);
__declspec(dllimport) void logLine(const char *text);
}

namespace {

constexpr uint32_t kGameBuild = 1794606036u;
constexpr uint32_t kGameImageSize = 0x0B06D000u;
constexpr uint64_t kResolvePedRva = 0x0526E340ull;
constexpr uint32_t kBoneIndexRva = 0x000746E0u;
constexpr uint32_t kSkelUpdateRva = 0x04DA4DB0u;
constexpr uint32_t kSkelPoseRva = 0x04DA5740u;

constexpr uint64_t kKeyRva = 0x01A67930ull;
constexpr uint64_t kResidentRva = 0x019E4DD0ull;
constexpr uint64_t kRequestRva = 0x007A0E80ull;
constexpr uint64_t kRemoveRva = 0x027AB720ull;
constexpr uint64_t kWearNative = 0x33E80177B03DA5B6ull;
constexpr uint32_t kModelInfoOff = 0x20u;
constexpr uint32_t kGenderOff = 0x264u;
constexpr uint32_t kGenderOther = 0xF6A70676u;

static const uint8_t kResolveSig[] = {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8};
static const uint8_t kSkelUpdateSig[] = {
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x81,
    0xD4, 0x01, 0x00, 0x00, 0x85, 0xC0, 0x7E, 0x4A
};
static const uint8_t kBoneIndexSig[] = {
    0x48, 0x8B, 0x49, 0x18, 0x48, 0x85, 0xC9
};
static const uint8_t kPoseRoutineSig[] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57,
    0x55, 0x53, 0x48, 0x81, 0xEC, 0x28, 0x01, 0x00, 0x00
};
static const uint8_t kKeySig[] = {
    0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x44, 0x89, 0xC0, 0x44,
    0x89, 0xC5, 0x89, 0x11, 0x44, 0x89, 0x49, 0x04, 0x66, 0xC7, 0x41, 0x09
};
static const uint8_t kResidentSig[] = {
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCE, 0x48, 0x8D,
    0x7C, 0x24, 0x20, 0x48, 0x89, 0xF9, 0x48, 0x89, 0xF2, 0xE8
};
static const uint8_t kRequestSig[] = {
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C, 0x89, 0xC8, 0x4C, 0x8B, 0x8C, 0x24, 0xB8,
    0x00, 0x00, 0x00, 0x48, 0x89, 0xCF, 0x48, 0x8B, 0x8C, 0x24, 0xB0, 0x00, 0x00, 0x00
};
static const uint8_t kRemoveSig[] = {
    0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x85, 0xC9,
    0x74, 0x48, 0x83, 0x7A, 0x08, 0x00, 0x48, 0x89, 0xD7, 0x74, 0x3F, 0x8B, 0xA9, 0x9C, 0x00, 0x00, 0x00
};

using ResolveFn = uint64_t(__fastcall *)(const void *);
using UpdateFn = void (*)(uintptr_t);
using KeyFn = uint8_t *(__fastcall *)(uint8_t *, uint32_t, uint32_t, uint32_t);
using ResidentFn = uint8_t(__fastcall *)(const uint8_t *);
struct MetaDelegate { const void *ctx; uint64_t invoke, copy, destroy; };
using RequestFn = void *(__fastcall *)(uint8_t *, const uint8_t *, uint32_t, const float *,
                                       const MetaDelegate *, const MetaDelegate *);
struct BnCatSlice { const uint32_t *categories; uint32_t count; uint32_t reserved; };
static_assert(sizeof(BnCatSlice) == 16);
using RemoveCatsFn = void(__fastcall *)(uint64_t, const BnCatSlice *, void *, uint8_t);

static uintptr_t g_base = 0;
static int g_initState = 0; /* 0 unchecked, 1 ready, -1 unsupported */
static int g_runtimeFaults = 0;
static int g_wearCap = -1; /* -1 unchecked, 0 no, 1 yes */
static int g_removeCap = -1; /* -1 unchecked, 0 no, 1 yes */
static BNTelemetry g_tel{};

static void bnLog(const char *fmt, ...) {
    char buf[384];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    logLine(buf);
}

static void bnToast(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    showNotification(buf);
}

static bool bnCopyMem(void *dst, uintptr_t src, size_t n) {
    if (src < 0x10000 || src + n < src) return false;
    __try {
        std::memcpy(dst, reinterpret_cast<const void *>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnWriteMem(uintptr_t dst, const void *src, size_t n) {
    if (dst < 0x10000 || dst + n < dst) return false;
    __try {
        std::memcpy(reinterpret_cast<void *>(dst), src, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnWriteU32(uintptr_t dst, uint32_t value) {
    if (dst < 0x10000) return false;
    __try {
        *reinterpret_cast<volatile uint32_t *>(dst) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnReadable(uintptr_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi{};
    for (uintptr_t q = p & ~uintptr_t(0xFFF); q < p + n; q += 0x1000) {
        if (!VirtualQuery(reinterpret_cast<void *>(q), &mi, sizeof mi) ||
            mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            !(mi.Protect & 0xEEu))
            return false;
    }
    return true;
}

static bool bnInImage(uintptr_t p) {
    return g_base != 0 && p >= g_base && p < g_base + kGameImageSize;
}

static bool bnSigOk(uint64_t rva, const uint8_t *sig, size_t len) {
    uint8_t buf[32] = {};
    return len <= sizeof buf && bnCopyMem(buf, g_base + uintptr_t(rva), len) &&
           std::memcmp(buf, sig, len) == 0;
}

static bool bnSigOrDetoured(uint64_t rva, const uint8_t *sig, size_t len, size_t prefix) {
    if (bnSigOk(rva, sig, len)) return true;
    uint8_t buf[32] = {};
    if (prefix >= 5 && prefix < len && len <= sizeof buf && bnCopyMem(buf, g_base + uintptr_t(rva), len)) {
        bool nops = true;
        for (size_t i = 5; i < prefix; ++i) nops = nops && buf[i] == 0x90;
        if (buf[0] == 0xE9 && nops && std::memcmp(buf + prefix, sig + prefix, len - prefix) == 0)
            return true;
    }
    return false;
}

template <typename T>
static bool bnRd(uintptr_t p, T &out) {
    return bnCopyMem(&out, p, sizeof(T));
}

static bool bnPlainPtr(uint64_t v) {
    return v >= 0x10000ull && v < 0x00007FFFFFFFFFFFull && !(v & 7ull);
}

static uint32_t bnJoaat(const char *s) {
    uint32_t h = 0;
    for (; *s; ++s) {
        unsigned char c = static_cast<unsigned char>(*s);
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + ('a' - 'A'));
        h += c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

static void bnQrot(const float q[4], const float v[3], float out[3]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float tx = 2.f * (y * v[2] - z * v[1]);
    const float ty = 2.f * (z * v[0] - x * v[2]);
    const float tz = 2.f * (x * v[1] - y * v[0]);
    out[0] = v[0] + w * tx + (y * tz - z * ty);
    out[1] = v[1] + w * ty + (z * tx - x * tz);
    out[2] = v[2] + w * tz + (x * ty - y * tx);
}

static void bnQmul(const float a[4], const float b[4], float o[4]) {
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

static float bnVlen(const float v[3]) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

static void bnArc(const float a[3], const float b[3], float q[4]) {
    const float la = bnVlen(a), lb = bnVlen(b);
    if (la < 1e-5f || lb < 1e-5f) { q[0] = q[1] = q[2] = 0.f; q[3] = 1.f; return; }
    const float ax = a[0] / la, ay = a[1] / la, az = a[2] / la;
    const float bx = b[0] / lb, by = b[1] / lb, bz = b[2] / lb;
    const float dot = ax * bx + ay * by + az * bz;
    if (dot < -0.9999f) { q[0] = q[1] = q[2] = 0.f; q[3] = 1.f; return; }
    q[0] = ay * bz - az * by;
    q[1] = az * bx - ax * bz;
    q[2] = ax * by - ay * bx;
    q[3] = 1.f + dot;
    const float ql = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (ql > 1e-6f) { q[0] /= ql; q[1] /= ql; q[2] /= ql; q[3] /= ql; }
    else { q[0] = q[1] = q[2] = 0.f; q[3] = 1.f; }
}

static void bnAxisAngle(const float axis[3], float rad, float q[4]) {
    const float s = std::sin(rad * 0.5f), c = std::cos(rad * 0.5f);
    q[0] = axis[0] * s; q[1] = axis[1] * s; q[2] = axis[2] * s; q[3] = c;
}

static bool bnGetModDataDir(wchar_t out[1024]) {
    out[0] = 0;
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return false;
    wchar_t path[960] = {};
    DWORD n = GetModuleFileNameW(vh, path, 960);
    if (!n || n >= 960) return false;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash) return false;
    slash[1] = 0;
    swprintf(out, 1024, L"%lsBathroomNeeds", path);
    CreateDirectoryW(out, nullptr);
    return true;
}

static bool bnEnsureInit() {
    if (g_initState != 0) return g_initState > 0;

    using BaseFn = void *(*)();
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (vh) {
        auto fn = reinterpret_cast<BaseFn>(reinterpret_cast<void *>(GetProcAddress(vh, "getGameBase")));
        if (fn) g_base = reinterpret_cast<uintptr_t>(fn());
    }
    if (!g_base) g_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base || !bnReadable(g_base, 0x400)) {
        /* Do not latch -1 yet if called before game image/ViceHook finished initializing */
        return false;
    }

    uint32_t pe = 0, stamp = 0, size = 0;
    if (!bnRd(g_base + 0x3C, pe) || pe < 0x40 || pe > 0x1000 ||
        !bnRd(g_base + pe + 8, stamp) || !bnRd(g_base + pe + 0x18 + 0x38, size)) {
        g_initState = -1;
        bnLog("Bathroom Needs | Standalone init failed: PE header unreadable at base %p.", reinterpret_cast<void *>(g_base));
        return false;
    }
    if (stamp != kGameBuild || size != kGameImageSize) {
        g_initState = -1;
        bnLog("Bathroom Needs | Standalone init failed: build stamp=%u size=0x%08X (need 1.0.2.1).", stamp, size);
        return false;
    }
    if (!bnSigOrDetoured(kResolvePedRva, kResolveSig, sizeof kResolveSig, 6)) {
        g_initState = -1;
        bnLog("Bathroom Needs | Standalone init failed: resolve ped signature mismatch at +0x%llX.",
              static_cast<unsigned long long>(kResolvePedRva));
        return false;
    }

    g_initState = 1;
    bnLog("Bathroom Needs | Standalone 1.0.2.1 garment runtime ready (compatible with stock Kerosene).");
    return true;
}

static uintptr_t bnResolvePed(uint64_t a, uint64_t b) {
    if (!(a | b) || !bnEnsureInit()) return 0;
    alignas(16) uint64_t ref[2] = {a, b};
    __try {
        return static_cast<uintptr_t>(reinterpret_cast<ResolveFn>(g_base + kResolvePedRva)(ref));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// ============================================================================
//  Part A: Localized gm_l01_* Garment Bones + Weighted Walking Spring
//  - Safe coexistence with stock Kerosene Body Shape: skips 0x04DA5740 if
//    KEROSENE_POSE_HOOK is already installed or prologue bytes differ.
//  - Separates immutable BnBoneSet (ring buffer) from pose-thread-only state
//    (ZERO data race / ZERO stale-baseline compounding).
// ============================================================================
struct BnSkel {
    uintptr_t obj = 0, buf = 0;
    int n = 0;
    uint32_t count = 0, n0 = 0;
    uintptr_t slotTab() const { return buf + size_t(2 * n + 1) * 48; }
};

static uintptr_t bnGuardedGetter(uintptr_t fn, uintptr_t ctx) {
    __try {
        return reinterpret_cast<uintptr_t (*)(uintptr_t)>(fn)(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static bool bnOpenSkel(uintptr_t ped, BnSkel &s) {
    s = {};
    uintptr_t vt = 0, fn = 0;
    if (!ped || !bnRd(ped, vt) || !bnInImage(vt) || !bnRd(vt + 0xA8, fn) || !bnInImage(fn))
        return false;
    const uintptr_t obj = bnGuardedGetter(fn, ped);
    int32_t n = 0;
    uint32_t p = 0;
    if (obj < 0x10000 || !bnRd(obj, s.buf) || !bnRd(obj + 0x14, p) ||
        !bnRd(obj + 0x1D0, s.n0) || !bnRd(obj + 0x1D4, s.count) || !bnRd(obj + 0x1D8, n))
        return false;
    if (n <= 0 || n > 2048 || s.count == 0 || s.count > 4096 || p == 0 || p > 48 || s.n0 > s.count)
        return false;
    s.n = n;
    if (!bnReadable(s.buf, size_t(2 * n + 1) * 48 + size_t(s.count) * 4)) return false;
    s.obj = obj;
    return true;
}

static int bnBoneIndex(uintptr_t skel, const char *name) {
    int ix = -1;
    const uint32_t id = bnJoaat(name);
    __try {
        if (!reinterpret_cast<bool (*)(uintptr_t, uint32_t, int *)>(g_base + kBoneIndexRva)(skel, id, &ix))
            ix = -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ix = -1;
    }
    return ix;
}

static int bnSlotOf(const BnSkel &s, int bone) {
    int16_t slot = -1;
    if (bone < 0 || bone >= int(s.count) || !bnRd(s.slotTab() + size_t(bone) * 2, slot) ||
        slot < 0 || slot >= s.n)
        return -1;
    return slot;
}

static int bnParentOf(const BnSkel &s, int bone) {
    int16_t parent = -1;
    if (bone < 0) return -1;
    if (bone < int(s.n0)) {
        uintptr_t sd = 0, par0 = 0;
        if (bnRd(s.obj + 0x18, sd) && sd > 0x10000 && bnRd(sd + 0x40, par0) && par0 > 0x10000)
            bnRd(par0 + size_t(bone) * 2, parent);
    } else {
        uintptr_t par1 = 0;
        if (bnRd(s.obj + 0x198, par1) && par1 > 0x10000)
            bnRd(par1 + size_t(bone - s.n0) * 2, parent);
    }
    return parent;
}

struct BnPoseHook {
    uint64_t magic;
    uint64_t target;
    void *volatile cb;
    volatile LONG busy;
    uint32_t installed;
    uint8_t saved[24];
    uint64_t tramp;
    RUNTIME_FUNCTION rf;
    uint8_t unwind[12];
    uint8_t stub[0x60];
    uint8_t trampCode[0x40];
};
constexpr uint64_t kBnPoseMagic = 0x3145534F504E424Bull; /* "KBNPOSE1" */
static BnPoseHook *g_poseHook = nullptr;
static bool g_poseHookFailed = false;
static double g_poseRetryAt = 0.0;
static std::atomic<int> g_poseFault{0};

static void emitBytes(uint8_t *&p, std::initializer_list<uint8_t> b) {
    for (uint8_t x : b) *p++ = x;
}
static void emitRel32(uint8_t *&p, const volatile void *target) {
    const int32_t r = int32_t(reinterpret_cast<intptr_t>(const_cast<void *>(target)) -
                              reinterpret_cast<intptr_t>(p + 4));
    std::memcpy(p, &r, 4);
    p += 4;
}

static void buildPoseHook(BnPoseHook *h, uintptr_t target, size_t patch) {
    std::memset(h, 0, sizeof *h);
    h->magic = kBnPoseMagic;
    h->target = target;
    std::memcpy(h->saved, reinterpret_cast<const void *>(target), patch);
    uint8_t *t = h->trampCode;
    std::memcpy(t, h->saved, patch);
    t += patch;
    emitBytes(t, {0xFF, 0x25, 0, 0, 0, 0});
    const uint64_t back = target + patch;
    std::memcpy(t, &back, 8);
    h->tramp = reinterpret_cast<uint64_t>(h->trampCode);

    uint8_t *p = h->stub;
    emitBytes(p, {0x53, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x89, 0xCB});
    emitBytes(p, {0xFF, 0x15});
    emitRel32(p, &h->tramp);
    emitBytes(p, {0x48, 0x89, 0xC6, 0xF0, 0xFF, 0x05});
    emitRel32(p, &h->busy);
    emitBytes(p, {0x48, 0x8B, 0x05});
    emitRel32(p, &h->cb);
    emitBytes(p, {0x48, 0x85, 0xC0, 0x74, 0x05, 0x48, 0x89, 0xD9, 0xFF, 0xD0});
    emitBytes(p, {0xF0, 0xFF, 0x0D});
    emitRel32(p, &h->busy);
    emitBytes(p, {0x48, 0x89, 0xF0, 0x48, 0x83, 0xC4, 0x28, 0x5E, 0x5B, 0xC3});

    const uint8_t uw[12] = {0x01, 0x06, 0x03, 0x00, 0x06, 0x42, 0x02, 0x60, 0x01, 0x30, 0x00, 0x00};
    std::memcpy(h->unwind, uw, sizeof uw);
    const auto base = reinterpret_cast<uintptr_t>(h);
    h->rf.BeginAddress = DWORD(reinterpret_cast<uintptr_t>(h->stub) - base);
    h->rf.EndAddress = DWORD(reinterpret_cast<uintptr_t>(p) - base);
    h->rf.UnwindData = DWORD(reinterpret_cast<uintptr_t>(h->unwind) - base);
}

static int patchCodeSuspended(uintptr_t target, const uint8_t *bytes, size_t n, size_t guard) {
    HANDLE th[1024];
    char held[1024] = {};
    int count = 0;
    const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 te{};
    te.dwSize = sizeof te;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID == pid && te.th32ThreadID != me && count < 1024) {
                if (HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID))
                    th[count++] = h;
            }
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);

    int result = 0;
    for (int i = 0; i < count; ++i) held[i] = SuspendThread(th[i]) != DWORD(-1);
    for (int i = 0; i < count && result == 0; ++i) {
        if (!held[i]) continue;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(th[i], &c) && c.Rip >= target && c.Rip < target + guard)
            result = -2;
    }
    if (result == 0) {
        DWORD old = 0;
        if (VirtualProtect(reinterpret_cast<void *>(target), n, PAGE_EXECUTE_READWRITE, &old)) {
            std::memcpy(reinterpret_cast<void *>(target), bytes, n);
            VirtualProtect(reinterpret_cast<void *>(target), n, old, &old);
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(target), n);
            result = 1;
        } else {
            result = -3;
        }
    }
    for (int i = 0; i < count; ++i) {
        if (held[i]) ResumeThread(th[i]);
        CloseHandle(th[i]);
    }
    return result == 1 ? count : result;
}

static void makeJumpBytes(const BnPoseHook *h, uint8_t *out, size_t n) {
    std::memset(out, 0x90, n);
    out[0] = 0xFF;
    out[1] = 0x25;
    out[2] = out[3] = out[4] = out[5] = 0;
    const uint64_t to = reinterpret_cast<uint64_t>(h->stub);
    std::memcpy(out + 6, &to, 8);
}

static BnPoseHook *findExistingBnHook() {
    char v[40] = {};
    if (!GetEnvironmentVariableA("BN_POSE_HOOK", v, sizeof v)) return nullptr;
    const auto a = uintptr_t(_strtoui64(v, nullptr, 16));
    BnPoseHook probe{};
    if (a < 0x10000 || !bnReadable(a, sizeof(BnPoseHook)) || !bnCopyMem(&probe, a, sizeof probe) ||
        probe.magic != kBnPoseMagic || probe.target != g_base + kSkelPoseRva)
        return nullptr;
    return reinterpret_cast<BnPoseHook *>(a);
}

/* Immutable bind record published from script fiber to pose thread via ring buffer */
struct BnBoneBindEnt {
    int spec = -1;
    int bone = -1, slot = -1;
    int parent = -1, pslot = -1;
    bool release = false;
};

struct BnBoneSet {
    uintptr_t skel = 0;
    int slots = 0, count = 0;
    int n = 0;
    int anchor_pelvis = -1, anchor_spine0 = -1, anchor_lthigh = -1, anchor_rthigh = -1;
    int anchor_cb = -1, anchor_cf = -1;
    int anchor_pelvis_bone = -1, anchor_spine0_bone = -1, anchor_lthigh_bone = -1, anchor_rthigh_bone = -1;
    int anchor_cb_bone = -1, anchor_cf_bone = -1;
    int pose_root = -1, pose_spine1 = -1;
    int pose_root_bone = -1, pose_spine1_bone = -1;
    int pose_leg[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
    int pose_leg_bone[2][3] = {{-1, -1, -1}, {-1, -1, -1}};
    float amount = 0.f, wet_amount = 0.f, intensity = 0.f;
    float action_pose = 0.f, action_pulse = 0.f;
    uint32_t mess_type = BN_MESS_NONE, wet_type = BN_WET_NONE, mess_stage = 1;
    uint32_t action_kind = BN_ACT_NONE;
    bool use_spring = false;
    bool retire = false;
    BnBoneBindEnt e[bngarment::kPantsBoneCount];
};

/* Pose-thread-ONLY mutable state (never read or written by script fiber -> ZERO data race!) */
struct BnBoneTrack {
    int bone = -1, slot = -1;
    float bt[3] = {}, lt[3] = {};
    float bs[3] = {1.f, 1.f, 1.f}, ls[3] = {1.f, 1.f, 1.f};
    bool seen = false;
};
struct BnPoseThreadState {
    uintptr_t skel = 0;
    int slots = 0, count = 0;
    int64_t last_qpc = 0;
    bngarment::PouchSpring spring;
    BnBoneTrack tr[bngarment::kPantsBoneCount];
};

template <typename T, int N = 8>
struct BnRing {
    T slot[N]{};
    int next = 0;
    std::atomic<T *> live{nullptr};
    T *fresh() {
        T *p = &slot[next];
        next = (next + 1) % N;
        *p = T{};
        return p;
    }
};

static BnRing<BnBoneSet> g_bnBones;
static BnPoseThreadState g_poseState{};
static double g_bnQpf = 0.0;
static std::atomic<int> g_bnRearSign{0};

static bool bnBoneMappingOk(const BnBoneSet &S, int count, const int16_t *map) {
    if (count != S.count || count <= 0 || count > 4096 || !map) return false;
    auto chk = [&](int b, int sl) { return b < 0 || (b < count && map[b] == sl); };
    if (!chk(S.anchor_pelvis_bone, S.anchor_pelvis) || !chk(S.anchor_spine0_bone, S.anchor_spine0) ||
        !chk(S.anchor_lthigh_bone, S.anchor_lthigh) || !chk(S.anchor_rthigh_bone, S.anchor_rthigh) ||
        !chk(S.anchor_cb_bone, S.anchor_cb) || !chk(S.anchor_cf_bone, S.anchor_cf) ||
        !chk(S.pose_root_bone, S.pose_root) || !chk(S.pose_spine1_bone, S.pose_spine1))
        return false;
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 3; ++j)
            if (!chk(S.pose_leg_bone[k][j], S.pose_leg[k][j])) return false;
    for (int i = 0; i < S.n; ++i) {
        const BnBoneBindEnt &e = S.e[i];
        if (e.bone < 0 || e.bone >= count || map[e.bone] != e.slot) return false;
        if (e.parent >= 0 && (e.parent >= count || map[e.parent] != e.pslot)) return false;
    }
    return true;
}

static void bnApplyActionPosture(uintptr_t skel, uintptr_t buf, int n, const BnBoneSet &S,
                                 const float right[3], UpdateFn upd) {
    if (S.retire || S.action_pose <= 0.005f || S.action_kind == BN_ACT_NONE) return;
    if (S.pose_root < 0 || S.pose_root >= n) return;
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 3; ++j)
            if (S.pose_leg[k][j] < 0 || S.pose_leg[k][j] >= n) return;

    const auto G = [&](int sl) -> const float * {
        return reinterpret_cast<const float *>(buf + size_t(n + 1 + sl) * 48);
    };
    const auto L = [&](int sl) -> float * {
        return reinterpret_cast<float *>(buf + size_t(sl) * 48);
    };

    float F[2][3], Qf[2][4], T0[2][3];
    for (int k = 0; k < 2; ++k) {
        std::memcpy(F[k], G(S.pose_leg[k][2]) + 4, 12);
        std::memcpy(Qf[k], G(S.pose_leg[k][2]), 16);
        std::memcpy(T0[k], G(S.pose_leg[k][0]) + 4, 12);
    }
    const float hip = std::min(T0[0][2], T0[1][2]) - std::min(F[0][2], F[1][2]);
    float legs = 0.f;
    for (int k = 0; k < 2; ++k) {
        const float *K = G(S.pose_leg[k][1]) + 4;
        const float a[3] = {K[0] - T0[k][0], K[1] - T0[k][1], K[2] - T0[k][2]};
        const float b[3] = {F[k][0] - K[0], F[k][1] - K[1], F[k][2] - K[2]};
        legs = std::max(legs, (bnVlen(a) + bnVlen(b)) * 0.995f);
    }
    if (!(legs > 0.15f)) return;
    /* Only drop into squat/strain when actually standing upright on feet (never in cars/lying/swimming). */
    const float standing = std::clamp((hip / legs - 0.62f) / 0.16f, 0.f, 1.f);
    if (standing <= 0.05f) return;

    const float w = S.action_pose * standing;
    const float pulse = S.action_pulse;
    float drop = 0.f, hunch_rad = 0.f;
    if (S.action_kind == BN_ACT_MESS) {
        drop = (0.125f + 0.022f * pulse) * w;
        hunch_rad = (0.28f + 0.055f * pulse) * w;
    } else if (S.action_kind == BN_ACT_PEE) {
        drop = (0.048f + 0.010f * pulse) * w;
        hunch_rad = (0.12f + 0.025f * pulse) * w;
    } else { /* BN_ACT_HOLD */
        drop = (0.032f + 0.010f * pulse) * w;
        hunch_rad = (0.09f + 0.025f * pulse) * w;
    }
    drop = std::clamp(drop, 0.f, hip * 0.34f);

    if (drop > 0.002f) {
        float *rt = L(S.pose_root);
        rt[6] -= drop;
        upd(skel);

        /* Two-bone foot-planted IK so knees bend naturally with feet staying planted on ground */
        for (int k = 0; k < 2; ++k) {
            const int st = S.pose_leg[k][0], sc = S.pose_leg[k][1], sf = S.pose_leg[k][2];
            float T[3], K[3], E[3], Qt[4], Qc[4];
            std::memcpy(T, G(st) + 4, 12);
            std::memcpy(K, G(sc) + 4, 12);
            std::memcpy(E, G(sf) + 4, 12);
            std::memcpy(Qt, G(st), 16);
            std::memcpy(Qc, G(sc), 16);
            const float a[3] = {K[0] - T[0], K[1] - T[1], K[2] - T[2]};
            const float b[3] = {E[0] - K[0], E[1] - K[1], E[2] - K[2]};
            const float tf[3] = {F[k][0] - T[0], F[k][1] - T[1], F[k][2] - T[2]};
            const float l1 = bnVlen(a), l2 = bnVlen(b);
            float dist = bnVlen(tf);
            if (l1 < 1e-3f || l2 < 1e-3f || dist < 1e-3f) continue;
            const float reach = (l1 + l2) * 0.998f;
            const float dir[3] = {tf[0] / dist, tf[1] / dist, tf[2] / dist};
            if (dist > reach) dist = reach;
            const float ad = a[0] * dir[0] + a[1] * dir[1] + a[2] * dir[2];
            float pole[3] = {a[0] - dir[0] * ad, a[1] - dir[1] * ad, a[2] - dir[2] * ad};
            float pl = bnVlen(pole);
            if (pl < 1e-4f) {
                const float bd = b[0] * dir[0] + b[1] * dir[1] + b[2] * dir[2];
                pole[0] = -(b[0] - dir[0] * bd);
                pole[1] = -(b[1] - dir[1] * bd);
                pole[2] = -(b[2] - dir[2] * bd);
                pl = bnVlen(pole);
                if (pl < 1e-5f) continue;
            }
            const float x = (l1 * l1 - l2 * l2 + dist * dist) / (2.f * dist);
            const float y = std::sqrt(std::max(0.f, l1 * l1 - x * x));
            const float nk[3] = {dir[0] * x + pole[0] / pl * y, dir[1] * x + pole[1] / pl * y, dir[2] * x + pole[2] / pl * y};
            const float nf[3] = {dir[0] * dist - nk[0], dir[1] * dist - nk[1], dir[2] * dist - nk[2]};
            float r1[4], r2[4], b1[3], nQt[4], nQc[4], tmp[4];
            bnArc(a, nk, r1);
            bnQrot(r1, b, b1);
            bnArc(b1, nf, r2);
            bnQmul(r1, Qt, nQt);
            bnQmul(r1, Qc, tmp);
            bnQmul(r2, tmp, nQc);
            float *lt = L(st), *lc = L(sc), *lf = L(sf);
            float qp[4], inv[4], o[4], oc[4], of[4];
            const float ltc[4] = {-lt[0], -lt[1], -lt[2], lt[3]};
            bnQmul(Qt, ltc, qp);
            inv[0] = -qp[0]; inv[1] = -qp[1]; inv[2] = -qp[2]; inv[3] = qp[3];
            bnQmul(inv, nQt, o);
            inv[0] = -nQt[0]; inv[1] = -nQt[1]; inv[2] = -nQt[2]; inv[3] = nQt[3];
            bnQmul(inv, nQc, oc);
            inv[0] = -nQc[0]; inv[1] = -nQc[1]; inv[2] = -nQc[2]; inv[3] = nQc[3];
            bnQmul(inv, Qf[k], of);
            if (!std::isfinite(o[0] + o[1] + o[2] + o[3] + oc[0] + oc[1] + oc[2] + oc[3] + of[0] + of[1] + of[2] + of[3]))
                continue;
            std::memcpy(lt, o, 16);
            std::memcpy(lc, oc, 16);
            std::memcpy(lf, of, 16);
        }
    }

    /* Pitch lower/mid spine gently forward into a hunched straining posture */
    auto pitch_bone = [&](int sl, float ang) {
        if (sl < 0 || sl >= n || std::fabs(ang) < 1e-4f) return;
        float *lb = L(sl);
        float Gq[4], qp[4], inv[4], rot[4], nGq[4], out[4];
        std::memcpy(Gq, G(sl), 16);
        const float lbc[4] = {-lb[0], -lb[1], -lb[2], lb[3]};
        bnQmul(Gq, lbc, qp);
        bnAxisAngle(right, ang, rot);
        bnQmul(rot, Gq, nGq);
        inv[0] = -qp[0]; inv[1] = -qp[1]; inv[2] = -qp[2]; inv[3] = qp[3];
        bnQmul(inv, nGq, out);
        if (std::isfinite(out[0] + out[1] + out[2] + out[3])) std::memcpy(lb, out, 16);
    };
    if (hunch_rad > 0.005f) {
        pitch_bone(S.anchor_spine0, -hunch_rad * 0.55f);
        pitch_bone(S.pose_spine1, -hunch_rad * 0.45f);
    }
    upd(skel);
}

static void bnPoseInner(uintptr_t skel) {
    BnBoneSet *S = g_bnBones.live.load(std::memory_order_acquire);
    if (!S || S->skel != skel) return;
    const uintptr_t buf = *reinterpret_cast<uintptr_t *>(skel);
    const int n = *reinterpret_cast<int32_t *>(skel + 0x1D8);
    const int count = *reinterpret_cast<int32_t *>(skel + 0x1D4);
    if (!buf || n != S->slots) return;
    const int16_t *map = reinterpret_cast<const int16_t *>(buf + size_t(2 * n + 1) * 48);
    if (!bnBoneMappingOk(*S, count, map)) return;

    if (g_poseState.skel != skel || g_poseState.slots != n || g_poseState.count != count) {
        g_poseState = BnPoseThreadState{};
        g_poseState.skel = skel;
        g_poseState.slots = n;
        g_poseState.count = count;
    }

    const auto upd = reinterpret_cast<UpdateFn>(g_base + kSkelUpdateRva);
    upd(skel);

    const auto G = [&](int sl) -> const float * {
        return reinterpret_cast<const float *>(buf + size_t(n + 1 + sl) * 48);
    };

    float right[3] = {1.f, 0.f, 0.f}, back[3] = {0.f, 1.f, 0.f}, down[3] = {0.f, 0.f, -1.f};
    float spring_off[3] = {0.f, 0.f, 0.f};
    const bool any_garment = (S->amount > 0.f && S->mess_type != BN_MESS_NONE) ||
                             (S->wet_amount > 0.f && S->wet_type != BN_WET_NONE);
    const bool any_action = S->action_pose > 0.005f && S->action_kind != BN_ACT_NONE;

    if (!S->retire && (any_garment || any_action) && S->anchor_pelvis >= 0 && S->anchor_spine0 >= 0 &&
        S->anchor_lthigh >= 0 && S->anchor_rthigh >= 0) {
        const float *gp = G(S->anchor_pelvis) + 4;
        const float *gs = G(S->anchor_spine0) + 4;
        const float *gl = G(S->anchor_lthigh) + 4;
        const float *gr = G(S->anchor_rthigh) + 4;
        const bool has_fb = S->anchor_cb >= 0 && S->anchor_cf >= 0;
        const float dummy[3] = {0.f, 0.f, 0.f};
        const float *gcb = has_fb ? (G(S->anchor_cb) + 4) : dummy;
        const float *gcf = has_fb ? (G(S->anchor_cf) + 4) : dummy;
        bngarment::compute_pelvis_basis(gl, gr, gp, gs, has_fb, gcb, gcf, right, back, down);
        if (has_fb && down[2] < -0.85f && right[0] > 0.85f && std::fabs(back[1]) > 0.85f) {
            g_bnRearSign.store(back[1] >= 0.f ? 1 : -1, std::memory_order_relaxed);
        }

        if (any_action) {
            bnApplyActionPosture(skel, buf, n, *S, right, upd);
            /* Refresh pelvis basis after squat/hunch so garment bones ride cleanly on the squatting pelvis */
            gp = G(S->anchor_pelvis) + 4;
            gs = G(S->anchor_spine0) + 4;
            gl = G(S->anchor_lthigh) + 4;
            gr = G(S->anchor_rthigh) + 4;
            gcb = has_fb ? (G(S->anchor_cb) + 4) : dummy;
            gcf = has_fb ? (G(S->anchor_cf) + 4) : dummy;
            bngarment::compute_pelvis_basis(gl, gr, gp, gs, has_fb, gcb, gcf, right, back, down);
        }

        if (any_garment && S->use_spring && S->amount > 0.f && S->mess_type != BN_MESS_NONE) {
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            if (g_bnQpf == 0.0) {
                LARGE_INTEGER f;
                QueryPerformanceFrequency(&f);
                g_bnQpf = double(f.QuadPart);
            }
            const double dt = g_poseState.last_qpc ? double(now.QuadPart - g_poseState.last_qpc) / g_bnQpf : 0.0;
            if (dt <= 0.0 || dt >= 0.002) g_poseState.last_qpc = now.QuadPart;
            const float *anchor_pt = S->anchor_cb >= 0 ? gcb : gp;
            const float stage_f = S->mess_stage >= 3u ? 1.35f : S->mess_stage == 2u ? 1.18f : 1.0f;
            const float sp_str = S->amount * std::min(1.5f, S->intensity) * stage_f;
            g_poseState.spring.step(anchor_pt, dt, sp_str, S->mess_type, spring_off);
        } else {
            g_poseState.spring.reset();
        }
    }

    const bool any_active = any_garment;

    bool wrote = false;
    for (int i = 0; i < S->n; ++i) {
        const BnBoneBindEnt &e = S->e[i];
        if (e.spec < 0 || e.spec >= bngarment::kPantsBoneCount || e.slot < 0 || e.slot >= n) continue;
        BnBoneTrack &tr = g_poseState.tr[e.spec];
        if (tr.bone != e.bone || tr.slot != e.slot) {
            tr = BnBoneTrack{};
            tr.bone = e.bone;
            tr.slot = e.slot;
        }
        float *d = reinterpret_cast<float *>(buf + size_t(e.slot) * 48);

        if (e.release || S->retire || !any_active) {
            if (tr.seen && d[4] == tr.lt[0] && d[5] == tr.lt[1] && d[6] == tr.lt[2]) {
                d[4] = tr.bt[0]; d[5] = tr.bt[1]; d[6] = tr.bt[2];
                wrote = true;
            }
            if (tr.seen && d[8] == tr.ls[0] && d[9] == tr.ls[1] && d[10] == tr.ls[2]) {
                d[8] = tr.bs[0]; d[9] = tr.bs[1]; d[10] = tr.bs[2];
                wrote = true;
            }
            tr.seen = false;
            continue;
        }

        if (!tr.seen || d[4] != tr.lt[0] || d[5] != tr.lt[1] || d[6] != tr.lt[2]) {
            tr.bt[0] = d[4]; tr.bt[1] = d[5]; tr.bt[2] = d[6];
        }
        if (!tr.seen || d[8] != tr.ls[0] || d[9] != tr.ls[1] || d[10] != tr.ls[2]) {
            tr.bs[0] = d[8]; tr.bs[1] = d[9]; tr.bs[2] = d[10];
        }

        float obj_off[3] = {};
        float sc = 1.f;
        bngarment::bone_displacement(e.spec, S->amount, S->mess_type, S->mess_stage,
                                     S->wet_amount, S->wet_type, S->intensity,
                                     right, back, down, spring_off, obj_off, sc);

        float loc_off[3] = {obj_off[0], obj_off[1], obj_off[2]};
        if (e.pslot >= 0 && e.pslot < n) {
            const float *P = G(e.pslot);
            const float qc[4] = {-P[0], -P[1], -P[2], P[3]};
            bnQrot(qc, obj_off, loc_off);
            for (int a = 0; a < 3; ++a)
                loc_off[a] = std::fabs(P[8 + a]) > 1e-3f ? (loc_off[a] / P[8 + a]) : 0.f;
        }

        const float nt[3] = {tr.bt[0] + loc_off[0], tr.bt[1] + loc_off[1], tr.bt[2] + loc_off[2]};
        const float ns[3] = {tr.bs[0] * sc, tr.bs[1] * sc, tr.bs[2] * sc};
        if (!std::isfinite(nt[0] + nt[1] + nt[2] + ns[0] + ns[1] + ns[2])) continue;
        d[4] = nt[0]; d[5] = nt[1]; d[6] = nt[2];
        d[8] = ns[0]; d[9] = ns[1]; d[10] = ns[2];
        std::memcpy(tr.lt, nt, 12);
        std::memcpy(tr.ls, ns, 12);
        tr.seen = true;
        wrote = true;
    }

    if (wrote) upd(skel);
    if (S->retire) g_bnBones.live.compare_exchange_strong(S, nullptr, std::memory_order_acq_rel);
}

static void bnPoseCallback(uintptr_t skel) {
    __try {
        bnPoseInner(skel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_poseFault.store(1, std::memory_order_release);
    }
}

static bool bnEnsurePoseHook(double now) {
    if (g_poseFault.load(std::memory_order_acquire) || g_poseHookFailed) return false;
    if (g_poseHook && g_poseHook->installed) {
        InterlockedExchangePointer(&g_poseHook->cb, reinterpret_cast<void *>(&bnPoseCallback));
        return true;
    }
    if (now < g_poseRetryAt) return false;

    /* Respect stock Kerosene Body Shape if it already owns 0x04DA5740! */
    char kenv[40] = {};
    if (GetEnvironmentVariableA("KEROSENE_POSE_HOOK", kenv, sizeof kenv) > 0) {
        g_poseHookFailed = true;
        bnLog("Bathroom Needs | Stock Kerosene Body Shape pose hook detected; skipping bone hook (3D mesh & pants tint remain active).");
        return false;
    }

    if (!bnSigOk(kSkelUpdateRva, kSkelUpdateSig, sizeof kSkelUpdateSig) ||
        !bnSigOk(kBoneIndexRva, kBoneIndexSig, sizeof kBoneIndexSig)) {
        g_poseHookFailed = true;
        return false;
    }

    if (!g_poseHook) g_poseHook = findExistingBnHook();
    const uintptr_t target = g_base + kSkelPoseRva;
    if (g_poseHook && g_poseHook->installed) {
        uint8_t want[24], cur[24] = {};
        makeJumpBytes(g_poseHook, want, sizeof kPoseRoutineSig);
        if (bnCopyMem(cur, target, sizeof kPoseRoutineSig) &&
            std::memcmp(cur, want, sizeof kPoseRoutineSig) == 0) {
            InterlockedExchangePointer(&g_poseHook->cb, reinterpret_cast<void *>(&bnPoseCallback));
            return true;
        }
        g_poseHookFailed = true;
        return false;
    }

    if (!bnSigOk(kSkelPoseRva, kPoseRoutineSig, sizeof kPoseRoutineSig)) {
        g_poseHookFailed = true;
        bnLog("Bathroom Needs | Pose routine 0x04DA5740 already hooked by another mod; bone hook skipped (3D mesh & tint remain active).");
        return false;
    }

    if (!g_poseHook) {
        auto *h = static_cast<BnPoseHook *>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE,
                                                         PAGE_EXECUTE_READWRITE));
        if (!h) { g_poseHookFailed = true; return false; }
        buildPoseHook(h, target, sizeof kPoseRoutineSig);
        FlushInstructionCache(GetCurrentProcess(), h, 0x1000);
        RtlAddFunctionTable(&h->rf, 1, reinterpret_cast<DWORD64>(h));
        char v[40];
        std::snprintf(v, sizeof v, "%llx", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(h)));
        SetEnvironmentVariableA("BN_POSE_HOOK", v);
        g_poseHook = h;
    }

    uint8_t jmp[24];
    makeJumpBytes(g_poseHook, jmp, sizeof kPoseRoutineSig);
    int r = -2;
    for (int tries = 0; tries < 20 && r == -2; ++tries)
        r = patchCodeSuspended(target, jmp, sizeof kPoseRoutineSig, sizeof kPoseRoutineSig);
    if (r < 0) {
        g_poseRetryAt = now + 5.0;
        return false;
    }
    g_poseHook->installed = 1;
    InterlockedExchangePointer(&g_poseHook->cb, reinterpret_cast<void *>(&bnPoseCallback));
    bnLog("Bathroom Needs | Standalone gm_l01_* garment bone hook active.");
    return true;
}

static void bnDetachPoseHook(bool wait) {
    g_bnBones.live.store(nullptr, std::memory_order_release);
    if (!g_poseHook) g_poseHook = findExistingBnHook();
    if (!g_poseHook) return;
    InterlockedExchangePointer(&g_poseHook->cb, nullptr);
    if (!wait) return;
    for (int i = 0; i < 2000 && g_poseHook->busy > 0; ++i) Sleep(1);
}

static uintptr_t g_boundPed = 0;
static int g_boundWho = -1;
static float g_boundAmt = -1.f, g_boundWet = -1.f, g_boundInt = -1.f;
static float g_boundActPose = -1.f, g_boundActPulse = -9.f;
static uint32_t g_boundTypes = 0xFFFFFFFFu, g_boundFlags = 0xFFFFFFFFu, g_boundActKind = 0xFFFFFFFFu;
static double g_nextBoneBind = 0.0;

static void bnBindBones(uintptr_t ped, int who, double now, const BNFrame &f, bool diag_dump) {
    const bool want_garment = (((f.amount > 0.f && f.mess_type != BN_MESS_NONE) ||
                                (f.wet_amount > 0.f && f.wet_type != BN_WET_NONE)) &&
                               f.intensity > 0.f && (f.flags & BN_FLAG_BONES) != 0 && who == f.who && ped != 0);
    const bool want_action = (f.action_pose > 0.005f && f.action_kind != BN_ACT_NONE && who == f.who && ped != 0);
    const bool want = want_garment || want_action;
    BnBoneSet *live = g_bnBones.live.load(std::memory_order_acquire);
    if (!want && !live) {
        g_tel.bone_status = 0;
        g_tel.bone_count = 0;
        g_boundPed = 0;
        return;
    }
    if (want && !bnEnsurePoseHook(now)) {
        g_tel.bone_status = -1;
        g_tel.bone_count = 0;
        return;
    }
    const uint32_t ty = (f.mess_type & 7u) | ((f.wet_type & 7u) << 4) | ((f.mess_stage & 7u) << 8);
    const uint32_t fl = f.flags & (BN_FLAG_BONES | BN_FLAG_SPRING | BN_FLAG_DIAG);
    const bool params_changed = diag_dump || ped != g_boundPed || who != g_boundWho ||
                                std::fabs(f.amount - g_boundAmt) > 1e-3f ||
                                std::fabs(f.wet_amount - g_boundWet) > 1e-3f ||
                                std::fabs(f.intensity - g_boundInt) > 1e-3f ||
                                std::fabs(f.action_pose - g_boundActPose) > 1e-3f ||
                                std::fabs(f.action_pulse - g_boundActPulse) > 1e-2f ||
                                f.action_kind != g_boundActKind ||
                                ty != g_boundTypes || fl != g_boundFlags;
    if (!params_changed && now < g_nextBoneBind) return;
    g_nextBoneBind = now + 1.0;

    BnSkel s;
    if (!ped || !bnOpenSkel(ped, s)) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_boundPed = 0;
        g_tel.bone_status = want ? -2 : 0;
        g_tel.bone_count = 0;
        return;
    }

    BnBoneSet *S = g_bnBones.fresh();
    S->skel = s.obj;
    S->slots = s.n;
    S->count = int(s.count);
    S->amount = want_garment ? f.amount : 0.f;
    S->wet_amount = want_garment ? f.wet_amount : 0.f;
    S->mess_type = f.mess_type;
    S->wet_type = f.wet_type;
    S->mess_stage = f.mess_stage;
    S->intensity = f.intensity;
    S->action_pose = want_action ? bn_clampf(f.action_pose, 0.f, 1.f) : 0.f;
    S->action_kind = want_action ? f.action_kind : BN_ACT_NONE;
    S->action_pulse = want_action ? bn_clampf(f.action_pulse, -1.f, 1.f) : 0.f;
    S->use_spring = (f.flags & BN_FLAG_SPRING) != 0;
    S->retire = !want;

    auto bind_anchor = [&](const char *nm, int &b_out, int &sl_out) {
        b_out = bnBoneIndex(s.obj, nm);
        sl_out = b_out >= 0 ? bnSlotOf(s, b_out) : -1;
        if (sl_out < 0) b_out = -1;
    };
    bind_anchor("skel_pelvis", S->anchor_pelvis_bone, S->anchor_pelvis);
    bind_anchor("skel_spine0", S->anchor_spine0_bone, S->anchor_spine0);
    bind_anchor("skel_l_thigh", S->anchor_lthigh_bone, S->anchor_lthigh);
    bind_anchor("skel_r_thigh", S->anchor_rthigh_bone, S->anchor_rthigh);
    bind_anchor("gm_l01_c_pelvis_cb", S->anchor_cb_bone, S->anchor_cb);
    bind_anchor("gm_l01_c_pelvis_cf", S->anchor_cf_bone, S->anchor_cf);
    bind_anchor("skel_root", S->pose_root_bone, S->pose_root);
    bind_anchor("skel_spine1", S->pose_spine1_bone, S->pose_spine1);
    const char *leg_names[2][3] = {
        {"skel_l_thigh", "skel_l_calf", "skel_l_foot"},
        {"skel_r_thigh", "skel_r_calf", "skel_r_foot"}
    };
    for (int k = 0; k < 2; ++k)
        for (int j = 0; j < 3; ++j)
            bind_anchor(leg_names[k][j], S->pose_leg_bone[k][j], S->pose_leg[k][j]);

    bool taken[2048] = {};
    int bound = 0;
    for (int i = 0; i < bngarment::kPantsBoneCount; ++i) {
        const auto &sp = bngarment::kPantsBones[i];
        const int bi = bnBoneIndex(s.obj, sp.name);
        const int sl = bi >= 0 ? bnSlotOf(s, bi) : -1;
        const int pb = bi >= 0 ? bnParentOf(s, bi) : -1;
        const int psl = pb >= 0 ? bnSlotOf(s, pb) : -1;
        if (diag_dump)
            bnLog("bn standalone bone: %-22s idx=%d slot=%d parent=%d pslot=%d", sp.name, bi, sl, pb, psl);
        if (sl < 0 || sl >= 2048 || taken[sl]) continue;
        taken[sl] = true;
        BnBoneBindEnt &e = S->e[S->n++];
        e.spec = i;
        e.bone = bi;
        e.slot = sl;
        e.parent = psl >= 0 ? pb : -1;
        e.pslot = psl;
        e.release = !want_garment;
        ++bound;
    }

    if (!want && S->n == 0) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_boundPed = 0;
        g_tel.bone_status = 0;
        g_tel.bone_count = 0;
        return;
    }
    if (want && bound == 0 && !want_action) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_boundPed = 0;
        g_tel.bone_status = -2;
        g_tel.bone_count = 0;
        return;
    }

    g_bnBones.live.store(S, std::memory_order_release);
    g_boundPed = ped;
    g_boundWho = who;
    g_boundAmt = f.amount;
    g_boundWet = f.wet_amount;
    g_boundInt = f.intensity;
    g_boundActPose = f.action_pose;
    g_boundActPulse = f.action_pulse;
    g_boundActKind = f.action_kind;
    g_boundTypes = ty;
    g_boundFlags = fl;
    g_tel.bone_status = want ? 1 : 0;
    g_tel.bone_count = uint32_t(bound);
}

// ============================================================================
//  Part B: Pants-Only Per-Piece Material Darkening (0x4D36F0 Routes 0/1/2)
//  - Re-validates live ped/handler/render/slot/item/preset BEFORE restoring
//    so stale or freed pointers are NEVER touched!
//  - Strictly prefers outer pants/shorts/skirts/dress over hidden undies.
// ============================================================================
struct BnTintParam {
    uint32_t key, value;
    uint8_t layer, part;
    uint16_t reserved;
};
static_assert(sizeof(BnTintParam) == 12);

enum BnTintRoute : uint8_t { BN_TINT_LAYERED = 0, BN_TINT_FORCED = 1, BN_TINT_BARE = 2 };

struct BnTintSlot {
    uintptr_t ped = 0, handler = 0, render = 0, preset = 0, table = 0, colours = 0, donor = 0;
    uint32_t slot = 0, item = 0, place = 0, size = 0, flags = 0, offset = 0;
    uint8_t wear = 0, blend = 0;
    BnTintRoute route = BN_TINT_LAYERED;
    uint32_t orig_rgb = 0x808080u;
    std::vector<BnTintParam> orig_params;
};
struct BnTintCopy {
    alignas(16) std::array<uint8_t, 0x1D8> preset{};
    alignas(16) std::array<uint8_t, 0x100> table{};
    std::vector<BnTintParam> params;
};
struct BnTintOwned {
    uintptr_t ped = 0;
    uint32_t slot = 0, item = 0, offset = 0, wrinkle = 0xFFFFFFFFu;
};

static BnTintSlot g_tintApplied{};
static BnTintCopy g_tintCopy{};
static std::vector<BnTintOwned> g_tintOwned;
static bool g_tintActive = false;
static uint32_t g_tintAppliedRgb = 0xFFFFFFFFu;
static int g_tintProfileOk = -1;
static int g_tintBareProfileOk = -1;

static bool bnCallTintRequest(uintptr_t fn_addr, uintptr_t handler, uint32_t slot,
                              uintptr_t preset_ptr, uint32_t wear, uint32_t blend) {
    using Fn = void (*)(uintptr_t, uint32_t, uintptr_t, uint32_t, uint32_t);
    __try {
        reinterpret_cast<Fn>(fn_addr)(handler, slot, preset_ptr, wear, blend);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnCallTintStore(uintptr_t fn_addr, uintptr_t first, uint32_t slot) {
    using Fn = void (*)(uintptr_t, uint32_t, uint32_t);
    __try {
        reinterpret_cast<Fn>(fn_addr)(first, slot, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnTintProfileOk() {
    if (g_tintProfileOk >= 0) return g_tintProfileOk == 1;
    static const uint8_t s_req[] = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xEC,0x90,0,0,0,0x48,0x89,0xCE};
    static const uint8_t s_set[] = {0x0F,0xB6,0x54,0x08,0x25,0x44,0x0F,0xB6,0x4C,0x08,0x24,0x48,0x89,0xF1,0x89,0x54,0x24,0x20,0x44,0x89,0xF2};
    static const uint8_t s_pop[] = {0x4C,0x89,0xF1,0xE8,0xF5,0x7E,0x2F,0x01,0xBA,0,0x0F,0,0,0x4C,0x89,0xF1};
    static const uint8_t s_com[] = {0x89,0xD0,0x48,0xC1,0xE0,0x07,0x44,0x89,0x44,0x01,0x74,0xC3};
    const bool ok = bnSigOk(0x4D36F0, s_req, sizeof s_req) &&
                    bnSigOk(0x35B55D5, s_set, sizeof s_set) &&
                    bnSigOk(0x4D3B83, s_pop, sizeof s_pop) &&
                    bnSigOk(0x4D3910, s_com, sizeof s_com);
    g_tintProfileOk = ok ? 1 : 0;
    return ok;
}

static bool bnTintBareProfileOk() {
    if (g_tintBareProfileOk >= 0) return g_tintBareProfileOk == 1;
    static const uint8_t s_loop[] = {0x48,0x63,0xC2,0x44,0x89,0x84,0x81,0x28,0x01,0x00,0x00,0xC3};
    g_tintBareProfileOk = bnSigOk(0x4D3920, s_loop, sizeof s_loop) ? 1 : 0;
    return g_tintBareProfileOk == 1;
}

static int bnLowerPlaceRank(uint32_t place) {
    /* 2 = outer pants/shorts/skirts/dress/swimsuit, 1 = undies fallback, 0 = other */
    switch (place) {
    case 0x1D4C528Au: case 0xC9A23663u: case 0xAED56539u: /* pants */
    case 0x917311A8u: case 0x49C12CE0u: case 0xF5D208E9u: /* shorts */
    case 0xA0E3AB7Fu: case 0xDAB87ACEu: case 0xFC364CF7u: /* skirts */
    case 0xF6D4976Du:                                     /* cycling */
    case 0xE067789Fu: case 0xF6DA9DB6u: case 0x98647411u: /* dress */
    case 0x1FA32872u: case 0x12E116B2u: case 0xDBF778A1u: /* swimsuit */
        return 2;
    case 0x768BC00Au: case 0x3E3E663Eu: case 0xC78A7E1Bu: /* undies */
        return 1;
    default:
        return 0;
    }
}

static uint32_t bnUnpackBgr(uint32_t v) {
    return ((v & 0xFFu) << 16) | (v & 0xFF00u) | ((v >> 16) & 0xFFu);
}

static bool bnTintOwnedBlock(uintptr_t ped, uint32_t slot, uint32_t item, uint32_t offset) {
    if (!offset) return false;
    for (const auto &o : g_tintOwned)
        if (o.ped == ped && o.slot == slot && o.item == item && o.offset == offset) return true;
    return false;
}

static void bnTintOwn(uintptr_t ped, uint32_t slot, uint32_t item, uint32_t offset, uint32_t wrinkle) {
    for (auto &o : g_tintOwned) {
        if (o.ped == ped && o.slot == slot && o.item == item) {
            o.offset = offset;
            return;
        }
    }
    if (g_tintOwned.size() >= 64) g_tintOwned.erase(g_tintOwned.begin());
    g_tintOwned.push_back({ped, slot, item, offset, wrinkle});
}

static bool bnTintDisown(uintptr_t ped, uint32_t slot, uint32_t item, uint32_t &wrinkle_out) {
    for (auto it = g_tintOwned.begin(); it != g_tintOwned.end(); ++it) {
        if (it->ped == ped && it->slot == slot && it->item == item) {
            wrinkle_out = it->wrinkle;
            g_tintOwned.erase(it);
            return true;
        }
    }
    return false;
}

static int bnKeepsBlock(uintptr_t model) {
    uint64_t group = 0, mats = 0;
    uint16_t n = 0;
    if (!bnCopyMem(&group, model + 0x10, 8) || !bnPlainPtr(group) ||
        !bnCopyMem(&n, uintptr_t(group) + 0x18, 2) || n > 256 ||
        (n && (!bnCopyMem(&mats, uintptr_t(group) + 0x10, 8) || !bnPlainPtr(mats))))
        return -1;
    for (unsigned k = 0; k < n; ++k) {
        uint64_t material = 0, shader = 0, vars = 0;
        uint8_t count = 0;
        uint16_t at = 0;
        if (!bnCopyMem(&material, uintptr_t(mats) + size_t(k) * 8, 8) || !bnPlainPtr(material) ||
            !bnCopyMem(&shader, uintptr_t(material), 8) || !bnPlainPtr(shader) ||
            !bnCopyMem(&vars, uintptr_t(shader) + 0xC98, 8) || !bnPlainPtr(vars) ||
            !bnCopyMem(&count, uintptr_t(vars) + 8 + 3, 1) ||
            !bnCopyMem(&at, uintptr_t(vars) + 8 + 0xE, 2))
            return -1;
        bool found = false;
        for (unsigned j = 0; j < count && !found; ++j) {
            uint32_t entry = 0;
            if (!bnCopyMem(&entry, uintptr_t(vars) + 8 + at + size_t(j) * 8, 4)) return -1;
            found = (entry >> 2) == (0x99177AD3u & 0x3FFFFFFFu);
        }
        if (!found) return 0;
    }
    return 1;
}

static uintptr_t bnFindDonorPreset(uintptr_t handler, uintptr_t list, uintptr_t render, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        const uintptr_t rec = list + size_t(i) * 0x110;
        uint32_t gate = 0, offset = 0, size = 0;
        uint64_t preset = 0, table = 0, colours = 0;
        uint8_t ready = 0;
        if (!bnCopyMem(&gate, handler + 0x318 + size_t(i) * 4, 4) || !gate) continue;
        if (!bnCopyMem(&offset, render + size_t(i) * 128 + 0x74, 4) ||
            offset == 0 || (offset % 0xF00u) != 0 || offset >= 320u * 0xF00u) continue;
        if (!bnCopyMem(&preset, rec + 0x08, 8) || !bnPlainPtr(preset)) continue;
        if (!bnCopyMem(&ready, rec + 0x26, 1) || ready != 1) continue;
        if (!bnCopyMem(&table, uintptr_t(preset) + 0x08, 8) || !bnPlainPtr(table)) continue;
        if (!bnCopyMem(&size, uintptr_t(table) + 0x7C, 4) || size + 32u > 512u) continue;
        if (size && (!bnCopyMem(&colours, uintptr_t(table) + 0x80, 8) || !bnPlainPtr(colours))) continue;
        std::vector<BnTintParam> p(size);
        if (size && !bnCopyMem(p.data(), uintptr_t(colours), size_t(size) * sizeof(BnTintParam))) continue;
        if (std::is_sorted(p.begin(), p.end(), [](const BnTintParam &a, const BnTintParam &b) { return a.key < b.key; }))
            return uintptr_t(preset);
    }
    return 0;
}

static bool bnTintSlotStillLive(uintptr_t live_ped, const BnTintSlot &ap) {
    if (!live_ped || live_ped != ap.ped || ap.slot >= 64) return false;
    uint64_t handler = 0, app = 0, list = 0, render = 0;
    uint32_t count = 0;
    if (!bnCopyMem(&handler, live_ped + 0x28, 8) || uintptr_t(handler) != ap.handler ||
        !bnCopyMem(&app, uintptr_t(handler) + 0x150, 8) || !bnPlainPtr(app) ||
        !bnCopyMem(&count, uintptr_t(app) + 0x1C, 4) || ap.slot >= count || count > 64 ||
        !bnCopyMem(&list, uintptr_t(app) + 0x20, 8) || !bnPlainPtr(list) ||
        !bnCopyMem(&render, uintptr_t(handler) + 0x300, 8) || uintptr_t(render) != ap.render)
        return false;
    const uintptr_t rec = uintptr_t(list) + size_t(ap.slot) * 0x110;
    uint32_t item = 0, place = 0, gate = 0, offset = 0;
    uint64_t preset = 0;
    uint8_t ready = 0;
    if (!bnCopyMem(&item, rec + 0x10, 4) || !bnCopyMem(&place, rec + 0x1C, 4) ||
        !bnCopyMem(&gate, uintptr_t(handler) + 0x318 + size_t(ap.slot) * 4, 4) ||
        !bnCopyMem(&offset, uintptr_t(render) + size_t(ap.slot) * 128 + 0x74, 4) ||
        !bnCopyMem(&preset, rec + 0x08, 8) || !bnCopyMem(&ready, rec + 0x26, 1))
        return false;
    if (!gate || item != ap.item || place != ap.place) return false;
    if (ap.route == BN_TINT_BARE)
        return preset == 0 && bnTintOwnedBlock(ap.ped, ap.slot, ap.item, offset);
    return uintptr_t(preset) == ap.preset && ready == 1;
}

static bool bnFindPantsTintSlot(uintptr_t ped, BnTintSlot &out, bool diag_dump) {
    out = BnTintSlot{};
    uint64_t handler = 0, app = 0, list = 0, models = 0, render = 0;
    uint32_t count = 0, mcount = 0;
    if (!ped || !bnCopyMem(&handler, ped + 0x28, 8) || !bnPlainPtr(handler) ||
        !bnCopyMem(&app, uintptr_t(handler) + 0x150, 8) || !bnPlainPtr(app) ||
        !bnCopyMem(&count, uintptr_t(app) + 0x1C, 4) || count == 0 || count > 64 ||
        !bnCopyMem(&list, uintptr_t(app) + 0x20, 8) || !bnPlainPtr(list) ||
        !bnCopyMem(&mcount, uintptr_t(app) + 0x28, 4) || mcount == 0 || mcount > 64 ||
        !bnCopyMem(&models, uintptr_t(app) + 0x30, 8) || !bnPlainPtr(models) ||
        !bnCopyMem(&render, uintptr_t(handler) + 0x300, 8) || !bnPlainPtr(render))
        return false;

    constexpr uint32_t kTileKey = 0xF574261Bu;
    auto is_usable = [](const BnTintParam &p) {
        return p.key == kTileKey && (p.value >> 24) && (p.layer <= 3 || p.layer == 255) &&
               (p.part < 8 || p.part == 255);
    };

    const uint32_t limit = std::min(count, mcount);
    BnTintSlot best{};
    int best_score = 0; /* 4=outer preset, 3=outer bare, 2=undies preset, 1=undies bare */

    for (uint32_t i = 0; i < limit; ++i) {
        const uintptr_t rec = uintptr_t(list) + size_t(i) * 0x110;
        uint32_t item = 0, place = 0, gate = 0, offset = 0;
        uint64_t preset = 0, table = 0, colours = 0;
        uint8_t wear = 0, blend = 0, ready = 0;
        if (!bnCopyMem(&item, rec + 0x10, 4) || !bnCopyMem(&place, rec + 0x1C, 4)) continue;
        const int rank = bnLowerPlaceRank(place);
        if (!item || item == 0xFFFFFFFFu || rank == 0) continue;

        if (!bnCopyMem(&gate, uintptr_t(handler) + 0x318 + size_t(i) * 4, 4) ||
            !bnCopyMem(&offset, uintptr_t(render) + size_t(i) * 128 + 0x74, 4) ||
            !bnCopyMem(&preset, rec + 0x08, 8) ||
            !bnCopyMem(&wear, rec + 0x24, 1) ||
            !bnCopyMem(&blend, rec + 0x25, 1) ||
            !bnCopyMem(&ready, rec + 0x26, 1))
            continue;

        if (diag_dump) {
            bnLog("bn standalone tint slot %u: item=%08X place=%08X rank=%d gate=%u ready=%u offset=%u preset=%p",
                  i, item, place, rank, gate, unsigned(ready), offset, reinterpret_cast<void *>(preset));
        }
        if (!gate) continue;

        if (preset == 0) {
            const int score = (rank == 2) ? 3 : 1;
            if (score <= best_score || !bnTintBareProfileOk()) continue;
            if (offset != 0 && !bnTintOwnedBlock(ped, i, item, offset)) continue;
            uint64_t piece_model = 0;
            for (int off_m : {48, 24, 0}) {
                uint64_t m = 0;
                if (bnCopyMem(&m, uintptr_t(models) + size_t(i) * 80 + size_t(off_m), 8) && bnPlainPtr(m)) {
                    piece_model = m;
                    break;
                }
            }
            if (!piece_model || bnKeepsBlock(uintptr_t(piece_model)) != 0) continue;
            BnTintSlot cand{};
            cand.ped = ped;
            cand.handler = uintptr_t(handler);
            cand.render = uintptr_t(render);
            cand.preset = 0;
            cand.donor = bnFindDonorPreset(uintptr_t(handler), uintptr_t(list), uintptr_t(render), limit);
            cand.slot = i;
            cand.item = item;
            cand.place = place;
            cand.offset = offset;
            cand.wear = wear;
            cand.blend = blend;
            cand.route = BN_TINT_BARE;
            cand.orig_rgb = 0x808080u;
            best = std::move(cand);
            best_score = score;
            continue;
        }

        const int score = (rank == 2) ? 4 : 2;
        if (score <= best_score) continue;
        const bool offset_ok = offset > 0 && (offset % 0xF00u) == 0 && offset < 320u * 0xF00u;
        if (ready != 1 || !offset_ok || !bnPlainPtr(preset)) continue;
        if (!bnCopyMem(&table, uintptr_t(preset) + 0x08, 8) || !bnPlainPtr(table)) continue;
        uint32_t flags = 0, size = 0;
        if (!bnCopyMem(&flags, uintptr_t(table) + 0x04, 4) ||
            !bnCopyMem(&size, uintptr_t(table) + 0x7C, 4) || size > 512)
            continue;
        if (size && (!bnCopyMem(&colours, uintptr_t(table) + 0x80, 8) || !bnPlainPtr(colours))) continue;

        std::vector<BnTintParam> params(size);
        if (size && !bnCopyMem(params.data(), uintptr_t(colours), size_t(size) * sizeof(BnTintParam))) continue;

        bool has_live = false;
        uint32_t base_rgb = 0x909090u;
        for (const auto &p : params) {
            if (is_usable(p)) { base_rgb = bnUnpackBgr(p.value); has_live = true; break; }
        }
        const bool sorted = std::is_sorted(params.begin(), params.end(),
                                           [](const BnTintParam &a, const BnTintParam &b) { return a.key < b.key; });
        if (!has_live && (!sorted || size + 32 > 512)) continue;
        if (!has_live) {
            for (const auto &p : params) {
                if (p.key == kTileKey && (p.layer <= 3 || p.layer == 255) && (p.part < 8 || p.part == 255)) {
                    base_rgb = bnUnpackBgr(p.value);
                    break;
                }
            }
        }

        BnTintSlot cand{};
        cand.ped = ped;
        cand.handler = uintptr_t(handler);
        cand.render = uintptr_t(render);
        cand.preset = uintptr_t(preset);
        cand.table = uintptr_t(table);
        cand.colours = uintptr_t(colours);
        cand.slot = i;
        cand.item = item;
        cand.place = place;
        cand.size = size;
        cand.flags = flags;
        cand.offset = offset;
        cand.wear = wear;
        cand.blend = blend;
        cand.route = has_live ? BN_TINT_LAYERED : BN_TINT_FORCED;
        cand.orig_rgb = base_rgb;
        cand.orig_params = std::move(params);
        best = std::move(cand);
        best_score = score;
        if (best_score == 4) break;
    }

    if (best_score > 0) {
        out = std::move(best);
        return true;
    }
    return false;
}

static void bnTintRestore(const char *why, uintptr_t live_ped, bool quiet_unload = false) {
    if (!g_tintActive) return;
    const bool still_live = bnTintProfileOk() && bnTintSlotStillLive(live_ped, g_tintApplied);
    if (still_live) {
        if (g_tintApplied.route == BN_TINT_BARE) {
            if (bnTintBareProfileOk()) {
                bnCallTintStore(g_base + 0x4D3920, g_tintApplied.handler + 0x2F0, g_tintApplied.slot);
                bnCallTintStore(g_base + 0x4D3910, g_tintApplied.render, g_tintApplied.slot);
                uint32_t saved_wrinkle = 0xFFFFFFFFu, cur_wrinkle = 0;
                const uintptr_t wrinkle_at = g_tintApplied.render + size_t(g_tintApplied.slot) * 128 + 0x5C;
                if (bnTintDisown(g_tintApplied.ped, g_tintApplied.slot, g_tintApplied.item, saved_wrinkle) &&
                    saved_wrinkle != 0xFFFFFFFFu && bnCopyMem(&cur_wrinkle, wrinkle_at, 4) &&
                    cur_wrinkle == 0xFFFFFFFFu) {
                    bnWriteU32(wrinkle_at, saved_wrinkle);
                }
                if (!quiet_unload)
                    bnLog("bn standalone tint: restored bare pants slot %u item %08X (%s)",
                          g_tintApplied.slot, g_tintApplied.item, why);
            }
        } else if (g_tintApplied.preset) {
            bnCallTintRequest(g_base + 0x4D36F0, g_tintApplied.handler, g_tintApplied.slot,
                              g_tintApplied.preset, g_tintApplied.wear, g_tintApplied.blend);
            if (!quiet_unload)
                bnLog("bn standalone tint: restored pants slot %u item %08X (%s)",
                      g_tintApplied.slot, g_tintApplied.item, why);
        }
    } else {
        uint32_t unused = 0;
        bnTintDisown(g_tintApplied.ped, g_tintApplied.slot, g_tintApplied.item, unused);
    }
    g_tintActive = false;
    g_tintApplied = BnTintSlot{};
    g_tintAppliedRgb = 0xFFFFFFFFu;
    g_tel.tint_status = 0;
}

static void bnTintTick(uintptr_t ped, int who, float mess_amount, uint32_t mess_type, uint32_t mess_stage,
                       float wet_amount, uint32_t wet_type, float intensity, uint32_t flags, bool diag_dump) {
    const bool want_any = ((mess_amount > 0.f && mess_type != BN_MESS_NONE) ||
                           (wet_amount > 0.f && wet_type != BN_WET_NONE)) &&
                          intensity > 0.f && (flags & BN_FLAG_TINT) != 0;
    if (!ped || who < 0 || !want_any) {
        if (g_tintActive) bnTintRestore(!ped || who < 0 ? "actor unavailable" : "cleaned / off", ped);
        g_tel.tint_status = 0;
        return;
    }
    if (!bnTintProfileOk()) {
        g_tel.tint_status = -1;
        return;
    }
    BnTintSlot cur;
    if (!bnFindPantsTintSlot(ped, cur, diag_dump)) {
        if (g_tintActive) bnTintRestore("pants piece changed", ped);
        g_tel.tint_status = -2;
        return;
    }
    if (g_tintActive && (cur.ped != g_tintApplied.ped || cur.slot != g_tintApplied.slot ||
                         cur.item != g_tintApplied.item || cur.preset != g_tintApplied.preset ||
                         cur.route != g_tintApplied.route)) {
        bnTintRestore("equipped different pants", ped);
    }

    const uint32_t target_rgb = bngarment::compute_pants_tint_rgb(
        cur.orig_rgb, wet_amount, wet_type, mess_amount, mess_type, mess_stage, intensity);
    if (g_tintActive && target_rgb == g_tintAppliedRgb && !diag_dump) {
        g_tel.tint_status = 1;
        return;
    }

    constexpr uint32_t kTileKey = 0xF574261Bu;
    const uint32_t packed_bgr = bnUnpackBgr(target_rgb);

    if (cur.route == BN_TINT_BARE) {
        g_tintCopy.preset.fill(0);
        g_tintCopy.table.fill(0);
        std::vector<BnTintParam> donor_params;
        if (cur.donor) {
            uint64_t inner = 0, dcol = 0;
            uint32_t dsz = 0;
            if (bnCopyMem(g_tintCopy.preset.data(), cur.donor, g_tintCopy.preset.size())) {
                std::memcpy(&inner, g_tintCopy.preset.data() + 0x08, sizeof inner);
                if (inner && bnCopyMem(g_tintCopy.table.data(), uintptr_t(inner), g_tintCopy.table.size())) {
                    std::memcpy(&dsz, g_tintCopy.table.data() + 0x7C, 4);
                    std::memcpy(&dcol, g_tintCopy.table.data() + 0x80, sizeof dcol);
                    if (dsz <= 480u && (!dsz || dcol)) {
                        donor_params.resize(dsz);
                        if (dsz && !bnCopyMem(donor_params.data(), uintptr_t(dcol), size_t(dsz) * sizeof(BnTintParam))) {
                            donor_params.clear();
                            g_tintCopy.preset.fill(0);
                            g_tintCopy.table.fill(0);
                        }
                    } else {
                        g_tintCopy.preset.fill(0);
                        g_tintCopy.table.fill(0);
                    }
                } else {
                    g_tintCopy.preset.fill(0);
                    g_tintCopy.table.fill(0);
                }
            }
        }
        g_tintCopy.params.clear();
        g_tintCopy.params.reserve(donor_params.size() + 32);
        size_t at = 0;
        while (at < donor_params.size() && donor_params[at].key < kTileKey)
            g_tintCopy.params.push_back(donor_params[at++]);
        for (uint8_t part = 0; part < 8; ++part)
            for (uint8_t entry = 0; entry < 4; ++entry)
                g_tintCopy.params.push_back({kTileKey, 0xFF000000u | packed_bgr, entry, part, 0});
        for (; at < donor_params.size(); ++at)
            if (donor_params[at].key != kTileKey) g_tintCopy.params.push_back(donor_params[at]);
        const uint32_t nsz = uint32_t(g_tintCopy.params.size());
        std::memcpy(g_tintCopy.table.data() + 0x7C, &nsz, 4);
    } else {
        if (!bnCopyMem(g_tintCopy.preset.data(), cur.preset, g_tintCopy.preset.size()) ||
            !bnCopyMem(g_tintCopy.table.data(), cur.table, g_tintCopy.table.size())) {
            g_tel.tint_status = -1;
            return;
        }
        if (cur.route == BN_TINT_LAYERED) {
            g_tintCopy.params = cur.orig_params;
            for (auto &p : g_tintCopy.params) {
                if (p.key == kTileKey && (p.value >> 24) && (p.layer <= 3 || p.layer == 255) &&
                    (p.part < 8 || p.part == 255))
                    p.value = (p.value & 0xFF000000u) | packed_bgr;
            }
        } else {
            g_tintCopy.params.clear();
            g_tintCopy.params.reserve(cur.orig_params.size() + 32);
            size_t at = 0;
            while (at < cur.orig_params.size() && cur.orig_params[at].key < kTileKey)
                g_tintCopy.params.push_back(cur.orig_params[at++]);
            for (uint8_t part = 0; part < 8; ++part)
                for (uint8_t entry = 0; entry < 4; ++entry)
                    g_tintCopy.params.push_back({kTileKey, 0xFF000000u | packed_bgr, entry, part, 0});
            for (; at < cur.orig_params.size(); ++at)
                if (cur.orig_params[at].key != kTileKey) g_tintCopy.params.push_back(cur.orig_params[at]);
            const uint32_t nsz = uint32_t(g_tintCopy.params.size());
            std::memcpy(g_tintCopy.table.data() + 0x7C, &nsz, 4);
        }
    }

    void *tbl_ptr = g_tintCopy.table.data();
    void *par_ptr = g_tintCopy.params.data();
    std::memcpy(g_tintCopy.preset.data() + 0x08, &tbl_ptr, sizeof tbl_ptr);
    std::memcpy(g_tintCopy.table.data() + 0x80, &par_ptr, sizeof par_ptr);

    uint32_t wrinkle_before = 0xFFFFFFFFu;
    if (cur.route == BN_TINT_BARE && cur.render && cur.slot < 64)
        bnCopyMem(&wrinkle_before, cur.render + size_t(cur.slot) * 128 + 0x5C, 4);

    if (bnCallTintRequest(g_base + 0x4D36F0, cur.handler, cur.slot,
                          reinterpret_cast<uintptr_t>(g_tintCopy.preset.data()), cur.wear, cur.blend)) {
        if (cur.route == BN_TINT_BARE && cur.render && cur.slot < 64) {
            uint32_t offset_after = 0;
            if (bnCopyMem(&offset_after, cur.render + size_t(cur.slot) * 128 + 0x74, 4) && offset_after)
                bnTintOwn(cur.ped, cur.slot, cur.item, offset_after, wrinkle_before);
        }
        g_tintApplied = std::move(cur);
        g_tintActive = true;
        g_tintAppliedRgb = target_rgb;
        g_tel.tint_status = 1;
    } else {
        g_tel.tint_status = -1;
    }
}

// ============================================================================
//  Part C: Direct 0x4042 Pants Mesh Sculpting + Blender .obj Export/Morph
// ============================================================================
struct BnMeshLod {
    uintptr_t at = 0;
    uint32_t el = 0, slot = 0, n = 0;
    uint8_t orig_hdr[0x80] = {};
    uint8_t cur_hdr[0x80] = {};
    std::vector<uint64_t> orig, cur;
    bool mine = false;
};
struct BnMeshPiece {
    uint32_t el = 0;
    uint32_t place = 0;
    uint64_t id = 0;
    int kind = 0;
    int place_rank = 0;
    float lo[3] = {}, hi[3] = {};
    std::vector<BnMeshLod> lods;
    int applied_step = -1;
    bool applied_widen = false;
};
struct BnMeshBackup {
    std::vector<uint64_t> orig, cur;
    uint8_t orig_hdr[0x80], cur_hdr[0x80];
};
struct BnMeshCand { uint32_t el, slot; uintptr_t at; uint32_t place; };

static std::vector<BnMeshPiece> g_pieces;
static std::map<uintptr_t, BnMeshBackup> g_mine;
static std::map<uintptr_t, uint64_t> g_lost;
static uintptr_t g_meshPed = 0;
static int g_meshWho = -1;
static double g_meshNextScan = 0.0;
static double g_meshQuietUntil = 0.0;
static double g_lastFrameNow = 0.0;

static uint64_t g_morphPieceId = 0;
static uint32_t g_morphType = 0xFFFFFFFFu;
static bool g_morphChecked = false;
static std::vector<double> g_morphVerts;

/* Custom arbitrary-topology diaper .obj shrinkwrap surfaces (mods/BathroomNeeds/diaper.obj & diaper_messy.obj) */
static bool g_diaperObjChecked = false;
static bngarment::CustomObjSurface g_diaperCleanSurf;
static bngarment::CustomObjSurface g_diaperMessySurf;

static uint32_t g_lastDiagSeq = 0;
static uint32_t g_lastCmdSeq = 0;
static bool g_pendingExport = false;
static bool g_pendingReload = false;

/* Non-blocking 2-stage MetaPed equip state machine (matches Kerosene wardrobe.cpp) */
struct BnPendingEquip {
    bool active = false;
    bool removed = false;
    int settle = 0;
    uint64_t ped_a = 0, ped_b = 0;
    int who = -1;
    uint32_t item = 0;
    const char *label = "Pants";
    alignas(16) uint8_t key[16] = {};
    double deadline = 0.0;
    double next_req = 0.0;
};
static BnPendingEquip g_equip{};

static bool bnCanWearNative() {
    if (g_wearCap >= 0) return g_wearCap == 1;
    const bool ok = bnSigOk(kKeyRva, kKeySig, sizeof kKeySig) &&
                    bnSigOk(kResidentRva, kResidentSig, sizeof kResidentSig) &&
                    bnSigOk(kRequestRva, kRequestSig, sizeof kRequestSig) &&
                    nativeExists(kWearNative);
    g_wearCap = ok ? 1 : 0;
    return ok;
}

static bool bnCanRemoveCats() {
    if (g_removeCap >= 0) return g_removeCap == 1;
    const bool ok = bnSigOrDetoured(kRemoveRva, kRemoveSig, sizeof kRemoveSig, 10);
    g_removeCap = ok ? 1 : 0;
    return ok;
}

static bool bnRemoveBottomCats(uintptr_t ped) {
    if (!ped || !bnCanRemoveCats()) return false;
    static const uint32_t kBottomCats[] = {
        0x1D4C528Au, 0xC9A23663u, 0xAED56539u, /* pants / alt / proxy */
        0x917311A8u, 0x49C12CE0u, 0xF5D208E9u, /* shorts / alt / proxy */
        0xA0E3AB7Fu, 0xDAB87ACEu, 0xFC364CF7u, /* skirts / alt / proxy */
        0xE067789Fu, 0xF6DA9DB6u, 0x98647411u  /* dress / alt / proxy */
    };
    const BnCatSlice slice{kBottomCats, uint32_t(sizeof(kBottomCats) / sizeof(kBottomCats[0])), 0};
    __try {
        reinterpret_cast<RemoveCatsFn>(g_base + kRemoveRva)(uint64_t(ped), &slice, nullptr, 0x1Du);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_removeCap = 0;
        return false;
    }
}

static bool bnBuildItemKey(uintptr_t ped, uint32_t item, uint8_t key[16]) {
    std::memset(key, 0, 16);
    __try {
        uint64_t mi = 0;
        uint32_t h = 0;
        if (!bnCopyMem(&mi, ped + kModelInfoOff, 8) || !bnPlainPtr(mi) ||
            !bnCopyMem(&h, uintptr_t(mi) + kGenderOff, 4))
            return false;
        const uint32_t gender = (h != 0 && h != kGenderOther) ? 1u : 0u;
        reinterpret_cast<KeyFn>(g_base + kKeyRva)(key, item, gender, 0);
        key[10] = 0x0F;
        uint32_t got = 0;
        std::memcpy(&got, key, 4);
        return got == item;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static int bnKeyResident(const uint8_t key[16]) {
    __try {
        return reinterpret_cast<ResidentFn>(g_base + kResidentRva)(key) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

static bool bnKeyRequest(const uint8_t key[16]) {
    alignas(16) uint8_t out[16] = {};
    alignas(16) float pos[4] = {};
    alignas(16) MetaDelegate none[2] = {};
    __try {
        reinterpret_cast<RequestFn>(g_base + kRequestRva)(out, key, 0, pos, &none[0], &none[1]);
        return std::memcmp(out, key, 12) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void bnStepPendingEquip(uintptr_t ped, uint64_t ped_a, uint64_t ped_b, double now) {
    if (!g_equip.active) return;
    if (now > g_equip.deadline || !ped || ped_a != g_equip.ped_a || ped_b != g_equip.ped_b) {
        bnLog("Bathroom Needs | Equip %s timed out or ped changed.", g_equip.label);
        bnToast("Could not stream %s in time (try again).", g_equip.label);
        g_equip.active = false;
        return;
    }
    const int res = bnKeyResident(g_equip.key);
    if (res < 0) { g_equip.active = false; return; }
    if (res == 0) {
        if (now >= g_equip.next_req) {
            bnKeyRequest(g_equip.key);
            g_equip.next_req = now + 0.8;
        }
        return;
    }
    /* Remove conflicting bottoms first and let MetaPed settle 3 frames, matching Kerosene wardrobe.cpp */
    if (!g_equip.removed) {
        bnRemoveBottomCats(ped);
        g_equip.removed = true;
        g_equip.settle = 3;
        return;
    }
    if (g_equip.settle > 0) {
        --g_equip.settle;
        return;
    }

    uint64_t lo = 0;
    uint32_t hi = 0;
    std::memcpy(&lo, g_equip.key, 8);
    std::memcpy(&hi, g_equip.key + 8, 4);
    nativeInit(kWearNative);
    nativePush64(ped_a);
    nativePush64(ped_b);
    nativePush64(lo);
    nativePush64(uint64_t(hi));
    nativePush64(1);
    uint64_t *ret = nativeCall();
    const bool ok = ret && (uint32_t)ret[0] != 0;
    g_equip.active = false;
    g_meshQuietUntil = now + 1.6;
    g_meshNextScan = 0.0;
    if (ok) {
        bnLog("Bathroom Needs | Equipped %s (item %08X).", g_equip.label, g_equip.item);
        bnToast("Equipped %s!", g_equip.label);
    } else {
        bnLog("Bathroom Needs | Game refused wear native for %s (item %08X).", g_equip.label, g_equip.item);
        bnToast("Game refused %s on this ped.", g_equip.label);
    }
}

static bool bnReadFileText(const wchar_t *path, std::string &out) {
    out.clear();
    FILE *f = _wfopen(path, L"rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) { std::fclose(f); return false; }
    out.resize(size_t(sz));
    const size_t rd = std::fread(out.data(), 1, size_t(sz), f);
    std::fclose(f);
    out.resize(rd);
    return !out.empty();
}

static void bnLoadDiaperSurfaces(bool announce) {
    if (g_diaperObjChecked && !announce) return;
    g_diaperObjChecked = true;
    g_diaperCleanSurf = bngarment::CustomObjSurface{};
    g_diaperMessySurf = bngarment::CustomObjSurface{};

    wchar_t dir[1024];
    if (!bnGetModDataDir(dir)) return;
    wchar_t p_clean[1200], p_messy[1200];
    swprintf(p_clean, 1200, L"%ls\\diaper.obj", dir);
    swprintf(p_messy, 1200, L"%ls\\diaper_messy.obj", dir);

    std::string txt;
    if (bnReadFileText(p_clean, txt)) {
        if (bngarment::parse_obj_surface(txt.data(), txt.size(), g_diaperCleanSurf)) {
            bnLog("Bathroom Needs | Loaded custom diaper.obj (%zu verts, %zu tris).",
                  g_diaperCleanSurf.vertCount(), g_diaperCleanSurf.triCount());
        }
    }
    if (bnReadFileText(p_messy, txt)) {
        if (bngarment::parse_obj_surface(txt.data(), txt.size(), g_diaperMessySurf)) {
            bnLog("Bathroom Needs | Loaded custom diaper_messy.obj (%zu verts, %zu tris).",
                  g_diaperMessySurf.vertCount(), g_diaperMessySurf.triCount());
        }
    }
    if (announce) {
        if (!g_diaperCleanSurf.empty() || !g_diaperMessySurf.empty()) {
            bnToast("Loaded custom diaper.obj (%zu/%zu tris)!",
                    g_diaperCleanSurf.triCount(), g_diaperMessySurf.triCount());
        } else {
            bnToast("Reloaded morphs (drop diaper.obj in mods/BathroomNeeds/ to shrinkwrap).");
        }
    }
}

static bool bnLoadMorphObj(uint64_t piece_id, uint32_t mess_type, uint32_t expected_verts) {
    if (g_morphChecked && g_morphPieceId == piece_id && g_morphType == mess_type)
        return g_morphVerts.size() == size_t(expected_verts) * 3;
    g_morphChecked = true;
    g_morphPieceId = piece_id;
    g_morphType = mess_type;
    g_morphVerts.clear();

    wchar_t dir[1024];
    if (!bnGetModDataDir(dir)) return false;
    const wchar_t *tag = mess_type == BN_MESS_HEAVY ? L"heavy" : mess_type == BN_MESS_LOOSE ? L"loose" : L"bulky";
    wchar_t path1[1200], path2[1200];
    swprintf(path1, 1200, L"%ls\\pants_morph_%ls_%016llX.obj", dir, tag, static_cast<unsigned long long>(piece_id));
    swprintf(path2, 1200, L"%ls\\pants_morph_%016llX.obj", dir, static_cast<unsigned long long>(piece_id));

    FILE *f = _wfopen(path1, L"rb");
    if (!f) f = _wfopen(path2, L"rb");
    if (!f) return false;

    std::vector<double> verts;
    verts.reserve(size_t(expected_verts) * 3);
    char line[256];
    bool bad_coord = false;
    while (std::fgets(line, sizeof line, f)) {
        if (line[0] == 'v' && line[1] == ' ') {
            double x = 0, y = 0, z = 0;
            if (std::sscanf(line + 2, "%lf %lf %lf", &x, &y, &z) == 3 && std::isfinite(x + y + z)) {
                if (std::fabs(x) > 4.0 || std::fabs(y) > 4.0 || std::fabs(z) > 4.0) {
                    bad_coord = true;
                    break;
                }
                verts.push_back(x); verts.push_back(y); verts.push_back(z);
            }
        }
    }
    std::fclose(f);
    if (!bad_coord && verts.size() == size_t(expected_verts) * 3) {
        g_morphVerts = std::move(verts);
        bnLog("bn standalone morph: loaded custom Blender morph for piece %016llX (%u verts)",
              static_cast<unsigned long long>(piece_id), expected_verts);
        return true;
    }
    return false;
}

static bool bnExportPantsObj(const BnMeshPiece &P) {
    if (P.lods.empty()) return false;
    wchar_t dir[1024], path[1200];
    if (!bnGetModDataDir(dir)) return false;
    swprintf(path, 1200, L"%ls\\pants_export_%016llX.obj", dir, static_cast<unsigned long long>(P.id));
    FILE *f = _wfopen(path, L"wb");
    if (!f) return false;
    const BnMeshLod &L0 = P.lods[0];
    std::fprintf(f, "# Bathroom Needs exported GTA VI 0x4042 pants LOD0 (piece %016llX, %u verts)\n",
                 static_cast<unsigned long long>(P.id), L0.n);
    std::fprintf(f, "# Move vertices WITHOUT adding/deleting vertices, keep vertex order, save as:\n");
    std::fprintf(f, "# BathroomNeeds\\pants_morph_%016llX.obj\n", static_cast<unsigned long long>(P.id));
    for (uint32_t i = 0; i < L0.n; ++i) {
        double p[3];
        bngarment::decode_vertex(L0.orig_hdr, L0.orig[i], p);
        std::fprintf(f, "v %.6f %.6f %.6f\n", p[0], p[1], p[2]);
    }
    std::fclose(f);
    bnLog("bn standalone export: wrote BathroomNeeds\\pants_export_%016llX.obj (%u verts)",
          static_cast<unsigned long long>(P.id), L0.n);
    bnToast("Exported pants_export_%016llX.obj (%u verts)", static_cast<unsigned long long>(P.id), L0.n);
    return true;
}

static uint64_t bnHashWords(const std::vector<uint64_t> &w) {
    return bngarment::fnv1a(0xCBF29CE484222325ull, w.data(), w.size() * 8);
}

static bool bnResRangeOf(uintptr_t ptr, uintptr_t &lo, uintptr_t &hi) {
    struct Cached { uintptr_t lo, hi; };
    static std::vector<Cached> cache;
    for (const auto &r : cache) {
        if (ptr >= r.lo && ptr < r.hi) { lo = r.lo; hi = r.hi; return true; }
    }
    MEMORY_BASIC_INFORMATION mbi{};
    if (!ptr || VirtualQuery(reinterpret_cast<const void *>(ptr), &mbi, sizeof mbi) != sizeof mbi ||
        !mbi.AllocationBase || mbi.State != MEM_COMMIT || mbi.Type == MEM_IMAGE)
        return false;
    const uintptr_t ab = reinterpret_cast<uintptr_t>(mbi.AllocationBase);
    uintptr_t a = ab;
    MEMORY_BASIC_INFORMATION m2{};
    for (int guard = 0; guard < 200000 &&
         VirtualQuery(reinterpret_cast<const void *>(a), &m2, sizeof m2) == sizeof m2 &&
         reinterpret_cast<uintptr_t>(m2.AllocationBase) == ab; ++guard) {
        a = reinterpret_cast<uintptr_t>(m2.BaseAddress) + m2.RegionSize;
    }
    if (a <= ab) return false;
    if (cache.size() >= 16) cache.erase(cache.begin());
    cache.push_back({ab, a});
    lo = ab; hi = a;
    return true;
}

static bool bnReadBlockHdr(uintptr_t at, uint8_t hdr[0x80], bngarment::QuantBlock &qb) {
    if (!at || (at & 0xFFFFu) || !bnCopyMem(hdr, at, 0x80)) return false;
    return bngarment::parse_header(hdr, qb);
}

static bool bnHolds(const BnMeshLod &L, const uint8_t hdr[0x80], const std::vector<uint64_t> &words) {
    if (!L.at || !L.n || words.size() != L.n) return false;
    uint8_t h[0x80];
    if (!bnCopyMem(h, L.at, sizeof h) || std::memcmp(h, hdr, sizeof h) != 0) return false;
    std::vector<uint64_t> now(L.n);
    return bnCopyMem(now.data(), L.at + 0x80, size_t(L.n) * 8) &&
           std::memcmp(now.data(), words.data(), size_t(L.n) * 8) == 0;
}

static void bnLose(uintptr_t at, const std::vector<uint64_t> &orig, const std::vector<uint64_t> &cur) {
    g_mine.erase(at);
    if (cur.empty() || cur == orig) return;
    std::vector<uint64_t> now(cur.size());
    if (bnCopyMem(now.data(), at + 0x80, now.size() * 8) && now == cur) {
        if (g_lost.size() >= 256 && !g_lost.count(at)) g_lost.erase(g_lost.begin());
        g_lost[at] = bnHashWords(cur);
    }
}

static bool bnPutLod(BnMeshLod &L, const std::vector<uint64_t> &words, const uint8_t hdr[0x80],
                     const char *why, bool quiet_unload = false) {
    const std::vector<uint64_t> &expect_words = L.mine ? L.cur : L.orig;
    const uint8_t *expect_hdr = L.mine ? L.cur_hdr : L.orig_hdr;
    if (!bnHolds(L, expect_hdr, expect_words)) {
        if (!quiet_unload)
            bnLog("bn standalone mesh: piece %u lod %p changed unexpectedly (%s) - skipped",
                  L.el, reinterpret_cast<void *>(L.at), why);
        return false;
    }
    const bool hdr_changed = std::memcmp(hdr, expect_hdr, 0x80) != 0;
    if (!bnWriteMem(L.at + 0x80, words.data(), size_t(L.n) * 8) ||
        (hdr_changed && (!bnWriteMem(L.at + 0x60, hdr + 0x60, 12) || !bnWriteMem(L.at + 0x70, hdr + 0x70, 12)))) {
        if (!quiet_unload)
            bnLog("bn standalone mesh: piece %u lod %p write faulted (%s)",
                  L.el, reinterpret_cast<void *>(L.at), why);
        std::vector<uint64_t> now(L.n);
        if (bnCopyMem(now.data(), L.at + 0x80, size_t(L.n) * 8) && now != L.orig) {
            if (g_lost.size() >= 256 && !g_lost.count(L.at)) g_lost.erase(g_lost.begin());
            g_lost[L.at] = bnHashWords(now);
        }
        return false;
    }
    uint8_t hb[0x80];
    std::memcpy(hb, expect_hdr, 0x80);
    std::memcpy(hb + 0x60, hdr + 0x60, 12);
    std::memcpy(hb + 0x70, hdr + 0x70, 12);
    const bool restored = (words == L.orig) && (std::memcmp(hb, L.orig_hdr, 0x80) == 0);
    L.cur = words;
    std::memcpy(L.cur_hdr, hb, 0x80);
    L.mine = !restored;
    if (L.mine) {
        BnMeshBackup &b = g_mine[L.at];
        b.orig = L.orig;
        b.cur = L.cur;
        std::memcpy(b.orig_hdr, L.orig_hdr, 0x80);
        std::memcpy(b.cur_hdr, L.cur_hdr, 0x80);
    } else {
        g_mine.erase(L.at);
    }
    return true;
}

static int bnRestorePiece(BnMeshPiece &P, const char *why, bool quiet_unload = false) {
    int n = 0;
    for (BnMeshLod &L : P.lods) {
        if (!L.mine) continue;
        if (bnPutLod(L, L.orig, L.orig_hdr, why, quiet_unload)) ++n;
        else { bnLose(L.at, L.orig, L.cur); L.mine = false; }
    }
    P.applied_step = -1;
    P.applied_widen = false;
    return n;
}

static void bnMeshRestoreAll(const char *why, bool quiet_unload = false) {
    int total = 0;
    for (BnMeshPiece &P : g_pieces) total += bnRestorePiece(P, why, quiet_unload);
    if (total > 0 && !quiet_unload)
        bnLog("bn standalone mesh: restored %d LOD block(s) (%s)", total, why);
    g_pieces.clear();
    g_mine.clear();
    g_tel.mesh_status = 0;
    g_tel.mesh_lods = 0;
    g_tel.mesh_verts_moved = 0;
    g_tel.mesh_verts_clamped = 0;
    g_tel.mesh_piece_id = 0;
}

static bool bnWalkGarmentBlocks(uintptr_t ped, std::vector<BnMeshCand> &out) {
    out.clear();
    uint64_t handler = 0, app = 0, arr = 0, list = 0;
    uint32_t cnt = 0, lcnt = 0;
    if (!ped || !bnCopyMem(&handler, ped + 0x28, 8) || !bnPlainPtr(handler) ||
        !bnCopyMem(&app, uintptr_t(handler) + 0x150, 8) || !bnPlainPtr(app) ||
        !bnCopyMem(&cnt, uintptr_t(app) + 0x28, 4) || !bnCopyMem(&arr, uintptr_t(app) + 0x30, 8) ||
        cnt == 0 || cnt > 64 || !bnPlainPtr(arr))
        return false;
    if (!bnCopyMem(&lcnt, uintptr_t(app) + 0x1C, 4) || lcnt > 64 ||
        !bnCopyMem(&list, uintptr_t(app) + 0x20, 8) || !bnPlainPtr(list)) {
        lcnt = 0;
        list = 0;
    }

    std::vector<uint64_t> el(size_t(cnt) * 10);
    if (!bnCopyMem(el.data(), uintptr_t(arr), el.size() * 8)) return false;

    auto read_node = [](uintptr_t at, uint64_t *o) -> size_t {
        if (bnCopyMem(o, at, 0x400)) return 0x400 / 8;
        const size_t len = std::min<size_t>(0x1000 - (at & 0xFFFu), 0x400) & ~size_t(7);
        return (len >= 8 && bnCopyMem(o, at, len)) ? len / 8 : 0;
    };

    uint64_t a[128], b[128];
    uint8_t hdr[0x80];
    bngarment::QuantBlock qb{};
    for (uint32_t e = 0; e < cnt; ++e) {
        uint32_t place = 0;
        if (list && e < lcnt) bnCopyMem(&place, uintptr_t(list) + size_t(e) * 0x110 + 0x1C, 4);
        for (uint32_t l = 0; l < 3; ++l) {
            const uint64_t model = el[size_t(e) * 10 + size_t(l) * 3];
            if (!bnPlainPtr(model)) continue;
            uintptr_t rlo = 0, rhi = 0;
            if (!bnResRangeOf(uintptr_t(model), rlo, rhi)) continue;
            auto in_res = [&](uint64_t v) { return v >= rlo && v < rhi && !(v & 7); };

            std::unordered_set<uint64_t> seen{model};
            std::vector<uintptr_t> got;
            auto try_block = [&](uint64_t v) {
                if ((v & 0xFFFFu) == 0 && in_res(v) &&
                    std::find(got.begin(), got.end(), uintptr_t(v)) == got.end() &&
                    bnReadBlockHdr(uintptr_t(v), hdr, qb))
                    got.push_back(uintptr_t(v));
            };
            const size_t na = read_node(uintptr_t(model), a);
            for (size_t i = 0; i < na && seen.size() < 4000; ++i) {
                if (!in_res(a[i]) || !seen.insert(a[i]).second) continue;
                try_block(a[i]);
                const size_t nb = read_node(uintptr_t(a[i]), b);
                for (size_t k = 0; k < nb; ++k) try_block(b[k]);
            }
            for (uintptr_t g : got) out.push_back({e, l, g, place});
        }
    }
    return true;
}

static BnMeshPiece *bnPickTargetPiece(std::vector<BnMeshPiece> &pieces) {
    BnMeshPiece *best = nullptr;
    for (BnMeshPiece &p : pieces) {
        if (!best) { best = &p; continue; }
        if (p.place_rank != best->place_rank) {
            if (p.place_rank > best->place_rank) best = &p;
            continue;
        }
        const int pk = (p.kind == 3) ? 1 : 0;
        const int bk = (best->kind == 3) ? 1 : 0;
        if (pk != bk) {
            if (pk > bk) best = &p;
            continue;
        }
        const float pa = (p.hi[0] - p.lo[0]) * (p.hi[1] - p.lo[1]);
        const float ba = (best->hi[0] - best->lo[0]) * (best->hi[1] - best->lo[1]);
        if (pa > ba) best = &p;
    }
    return best;
}

static void bnBuildGarmentPieces(const std::vector<BnMeshCand> &cands,
                                 std::vector<BnMeshPiece> &out, bool diag_dump) {
    out.clear();
    std::map<uintptr_t, std::unordered_set<uint32_t>> owners;
    for (const auto &c : cands) owners[c.at].insert(c.el);
    std::map<uint32_t, std::vector<BnMeshCand>> by_el;
    for (const auto &c : cands) by_el[c.el].push_back(c);

    for (auto &[e, list] : by_el) {
        std::map<uint32_t, std::vector<uintptr_t>> by_slot;
        for (const auto &x : list) by_slot[x.slot].push_back(x.at);
        BnMeshPiece P;
        P.el = e;
        P.place = list.empty() ? 0u : list[0].place;
        bool ok = true;
        for (auto &[sl, ats] : by_slot) {
            if (ats.size() != 1 || owners[ats[0]].size() != 1) { ok = false; break; }
            BnMeshLod L;
            L.at = ats[0]; L.el = e; L.slot = sl;
            bngarment::QuantBlock qb{};
            if (!bnReadBlockHdr(L.at, L.orig_hdr, qb)) { ok = false; break; }
            L.n = qb.count;
            L.orig.resize(L.n);
            if (!bnCopyMem(L.orig.data(), L.at + 0x80, size_t(L.n) * 8)) { ok = false; break; }
            uint8_t again[0x80];
            if (!bnCopyMem(again, L.at, 0x80) || std::memcmp(again, L.orig_hdr, 0x80) != 0) { ok = false; break; }
            std::memcpy(L.cur_hdr, L.orig_hdr, 0x80);

            const auto mine_it = g_mine.find(L.at);
            if (mine_it != g_mine.end() && mine_it->second.cur == L.orig &&
                std::memcmp(mine_it->second.cur_hdr, L.orig_hdr, 0x80) == 0 && mine_it->second.orig.size() == L.n) {
                L.cur = L.orig;
                L.orig = mine_it->second.orig;
                std::memcpy(L.orig_hdr, mine_it->second.orig_hdr, 0x80);
                L.mine = true;
            } else if (mine_it != g_mine.end() && mine_it->second.cur != mine_it->second.orig &&
                       mine_it->second.cur == L.orig) {
                ok = false; break;
            }
            if (!L.mine) {
                const auto lost_it = g_lost.find(L.at);
                if (lost_it != g_lost.end()) {
                    if (lost_it->second == bnHashWords(L.orig)) { ok = false; break; }
                    g_lost.erase(lost_it);
                }
            }
            P.lods.push_back(std::move(L));
        }
        if (!ok || P.lods.size() < 2) continue;
        std::sort(P.lods.begin(), P.lods.end(), [](const BnMeshLod &a, const BnMeshLod &b) { return a.n > b.n; });
        for (size_t i = 1; i < P.lods.size(); ++i)
            if (P.lods[i].n == P.lods[i - 1].n) { ok = false; break; }
        if (!ok) continue;

        std::vector<std::array<float, 6>> boxes;
        for (const BnMeshLod &L : P.lods) {
            std::array<float, 6> bb{1e9f, 1e9f, 1e9f, -1e9f, -1e9f, -1e9f};
            for (uint32_t i = 0; i < L.n; ++i) {
                double p[3];
                bngarment::decode_vertex(L.orig_hdr, L.orig[i], p);
                for (int k = 0; k < 3; ++k) {
                    bb[k] = std::min(bb[k], float(p[k]));
                    bb[3 + k] = std::max(bb[3 + k], float(p[k]));
                }
            }
            boxes.push_back(bb);
        }
        for (size_t i = 1; i < boxes.size(); ++i)
            for (int k = 0; k < 6; ++k)
                if (std::fabs(boxes[i][k] - boxes[0][k]) > 0.03f) { ok = false; break; }
        if (!ok) continue;

        for (int k = 0; k < 3; ++k) { P.lo[k] = boxes[0][k]; P.hi[k] = boxes[0][3 + k]; }
        const int pr = bngarment::classify_metaped_place(P.place);
        if (pr < 0) {
            if (diag_dump)
                bnLog("bn standalone piece %u: skipped body/skin place=%08X", P.el, P.place);
            continue;
        }
        if (pr >= 2) {
            P.kind = (pr == 3) ? 4 : 3;
            P.place_rank = pr;
        } else {
            P.kind = bngarment::classify_garment_box(P.lo, P.hi);
            P.place_rank = (P.kind == 3 || P.kind == 4) ? 1 : 0;
        }
        const BnMeshLod &L0 = P.lods[0];
        uint64_t id = 0xCBF29CE484222325ull;
        id = bngarment::fnv1a(id, &L0.n, 4);
        id = bngarment::fnv1a(id, L0.orig_hdr + 0x60, 0x1C);
        P.id = bngarment::fnv1a(id, L0.orig.data(), L0.orig.size() * 8);

        if (diag_dump) {
            bnLog("bn standalone piece %u: place=%08X rank=%d kind=%d id=%016llX lods=%zu v0=%u Z[%.3f..%.3f]",
                  P.el, P.place, P.place_rank, P.kind, static_cast<unsigned long long>(P.id), P.lods.size(), L0.n, P.lo[2], P.hi[2]);
        }
        if (P.kind == 3 || P.kind == 4) out.push_back(std::move(P));
    }
}

static void bnStandaloneStepInner(uint64_t ped_a, uint64_t ped_b, const BNFrame &f, double now) {
    const bool real_gap = g_lastFrameNow > 0.0 && (now - g_lastFrameNow > 2.5);
    g_lastFrameNow = now;

    const uintptr_t ped = (f.who >= 0 && (ped_a | ped_b)) ? bnResolvePed(ped_a, ped_b) : 0;
    const int who = ped ? f.who : -1;

    if (ped) bnStepPendingEquip(ped, ped_a, ped_b, now);

    const bool diag_dump = f.diag_seq != 0 && f.diag_seq != g_lastDiagSeq;
    if (diag_dump) g_lastDiagSeq = f.diag_seq;

    if (f.cmd_seq != 0 && f.cmd_seq != g_lastCmdSeq && ped && who >= 0) {
        g_lastCmdSeq = f.cmd_seq;
        if (f.cmd_code == BN_CMD_EQUIP_HERO || f.cmd_code == BN_CMD_EQUIP_DIAPER_BASE) {
            if (!g_mine.empty()) bnMeshRestoreAll("equip showcase bottoms");
            bnTintRestore("equip showcase bottoms", ped);
            const bool diaper_base = (f.cmd_code == BN_CMD_EQUIP_DIAPER_BASE);
            /* Verified 1.0.2.1 catalog items (Kerosene wardrobe_catalog.inc):
               Sweatpants: Jason 0xBD4DF054 Classic Joggers / Lucia 0xF5DB24BE Terry Sweatpants (Light Gray)
               White Base: Jason 0xA5EAA271 White Swim Shorts / Lucia 0xB0E525BA White Heather Cycle Shorts */
            const uint32_t item = diaper_base
                ? (who == 0 ? 0xA5EAA271u : 0xB0E525BAu)
                : (who == 0 ? 0xBD4DF054u : 0xF5DB24BEu);
            const char *lbl = diaper_base
                ? (who == 0 ? "White Diaper Base (Swim Shorts)" : "White Diaper Base (Cycle Shorts)")
                : (who == 0 ? "Showcase Sweatpants (Classic Joggers)" : "Showcase Sweatpants (Terry Sweatpants)");
            if (bnCanWearNative() && bnBuildItemKey(ped, item, g_equip.key)) {
                g_equip.active = true;
                g_equip.removed = false;
                g_equip.settle = 0;
                g_equip.ped_a = ped_a;
                g_equip.ped_b = ped_b;
                g_equip.who = who;
                g_equip.item = item;
                g_equip.label = lbl;
                g_equip.deadline = now + 8.0;
                g_equip.next_req = now + 0.8;
                if (bnKeyResident(g_equip.key) == 0) bnKeyRequest(g_equip.key);
                bnStepPendingEquip(ped, ped_a, ped_b, now);
                g_meshQuietUntil = now + 1.6;
                g_meshNextScan = 0.0;
                return;
            } else {
                bnToast("%s unavailable on this ped/build.", lbl);
            }
        } else if (f.cmd_code == BN_CMD_EXPORT_OBJ) {
            g_pendingExport = true;
        } else if (f.cmd_code == BN_CMD_RELOAD_MORPH) {
            g_morphChecked = false;
            g_morphVerts.clear();
            bnLoadDiaperSurfaces(true);
            g_pendingReload = true;
        }
    }

    if (real_gap || !ped || who < 0) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_boundPed = 0;
        if (g_tintActive) bnTintRestore(real_gap ? "time gap" : "actor unavailable", ped);
        if (!g_mine.empty()) bnMeshRestoreAll(real_gap ? "time gap" : "actor unavailable");
        if (real_gap && (!g_mine.empty() || g_tintActive)) g_meshQuietUntil = now + 3.0;
        g_meshPed = ped;
        g_meshWho = who;
        return;
    }

    if (ped != g_meshPed || who != g_meshWho) {
        const bool had_ped = g_meshPed != 0;
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_boundPed = 0;
        g_bnRearSign.store(0, std::memory_order_relaxed);
        if (g_tintActive) bnTintRestore("actor changed", ped);
        if (!g_mine.empty()) bnMeshRestoreAll("actor changed");
        g_meshPed = ped;
        g_meshWho = who;
        if (had_ped) g_meshQuietUntil = now + 1.5;
        g_meshNextScan = 0.0;
    }
    if (now < g_meshQuietUntil) return;

    bnBindBones(ped, who, now, f, diag_dump);

    const bool want_mess = f.amount > 0.f && f.mess_type != BN_MESS_NONE;
    const bool want_wet = f.wet_amount > 0.f && f.wet_type != BN_WET_NONE;
    const bool want_diaper = (f.flags & BN_FLAG_DIAPER_SHELL) != 0;
    bnTintTick(ped, who, want_mess ? f.amount : 0.f, f.mess_type, f.mess_stage,
               want_wet ? f.wet_amount : 0.f, f.wet_type, f.intensity, f.flags, diag_dump);

    if (!g_diaperObjChecked && (want_diaper || want_mess || want_wet))
        bnLoadDiaperSurfaces(false);

    const bool has_diaper_obj = !g_diaperCleanSurf.empty() || !g_diaperMessySurf.empty();
    const bool want_mesh = (want_mess || want_wet || want_diaper) && f.intensity > 0.f && (f.flags & BN_FLAG_MESH) != 0;
    const bool may_widen = (f.flags & BN_FLAG_WIDEN_BOX) != 0;
    const bool want_export = g_pendingExport;
    const bool force_reapply = g_pendingReload;

    if (!want_mesh && g_mine.empty() && !diag_dump && !want_export) {
        g_tel.mesh_status = 0;
        g_tel.mesh_lods = 0;
        g_tel.mesh_verts_moved = 0;
        g_tel.mesh_verts_clamped = 0;
        return;
    }

    if (now >= g_meshNextScan || diag_dump || want_export || (want_mesh && g_pieces.empty())) {
        g_meshNextScan = now + 1.0;
        std::vector<BnMeshCand> cands;
        if (!bnWalkGarmentBlocks(ped, cands)) {
            g_tel.mesh_status = want_mesh ? -1 : 0;
            return;
        }
        std::vector<BnMeshPiece> scanned;
        bnBuildGarmentPieces(cands, scanned, diag_dump);

        auto same_piece = [](const BnMeshPiece &a, const BnMeshPiece &b) {
            return a.id == b.id && a.lods.size() == b.lods.size() &&
                   std::equal(a.lods.begin(), a.lods.end(), b.lods.begin(),
                              [](const BnMeshLod &x, const BnMeshLod &y) { return x.at == y.at; });
        };

        for (BnMeshPiece &old : g_pieces) {
            const bool kept = std::any_of(scanned.begin(), scanned.end(),
                                          [&](const BnMeshPiece &p) { return same_piece(p, old); });
            if (!kept && std::any_of(old.lods.begin(), old.lods.end(), [](const BnMeshLod &l) { return l.mine; }))
                bnRestorePiece(old, "piece unequipped");
        }
        for (BnMeshPiece &p : scanned) {
            auto it = std::find_if(g_pieces.begin(), g_pieces.end(),
                                   [&](const BnMeshPiece &o) { return same_piece(o, p); });
            if (it != g_pieces.end()) {
                const uint32_t el = p.el;
                p = std::move(*it);
                p.el = el;
                for (BnMeshLod &l : p.lods) l.el = el;
            }
        }
        g_pieces = std::move(scanned);

        for (size_t i = 0; i < g_pieces.size();) {
            bool all_ok = true, game_reset = false;
            for (BnMeshLod &L : g_pieces[i].lods) {
                if (bnHolds(L, L.mine ? L.cur_hdr : L.orig_hdr, L.mine ? L.cur : L.orig)) continue;
                if (L.mine && bnHolds(L, L.orig_hdr, L.orig)) {
                    L.mine = false;
                    g_mine.erase(L.at);
                    game_reset = true;
                    continue;
                }
                all_ok = false;
                break;
            }
            if (!all_ok) {
                bnRestorePiece(g_pieces[i], "level changed by game");
                g_pieces.erase(g_pieces.begin() + std::ptrdiff_t(i));
                g_meshNextScan = 0.0;
                continue;
            }
            if (game_reset) g_pieces[i].applied_step = -1;
            ++i;
        }
    }

    BnMeshPiece *target = bnPickTargetPiece(g_pieces);

    if (want_export) {
        g_pendingExport = false;
        if (target) bnExportPantsObj(*target);
        else bnToast("No pants mesh detected to export yet.");
    }
    g_pendingReload = false;

    for (BnMeshPiece &p : g_pieces) {
        if (&p != target && std::any_of(p.lods.begin(), p.lods.end(), [](const BnMeshLod &l) { return l.mine; }))
            bnRestorePiece(p, "switched target piece");
    }

    if (!want_mesh) {
        if (target && std::any_of(target->lods.begin(), target->lods.end(), [](const BnMeshLod &l) { return l.mine; }))
            bnRestorePiece(*target, "cleaned / preview ended");
        g_tel.mesh_status = 0;
        g_tel.mesh_lods = 0;
        g_tel.mesh_verts_moved = 0;
        g_tel.mesh_verts_clamped = 0;
        g_tel.mesh_piece_id = target ? target->id : 0;
        return;
    }

    if (!target) {
        g_tel.mesh_status = -2;
        g_tel.mesh_lods = 0;
        g_tel.mesh_verts_moved = 0;
        g_tel.mesh_verts_clamped = 0;
        g_tel.mesh_piece_id = 0;
        return;
    }

    const int m_step = want_mess ? std::max(1, int(std::lround(double(f.amount) * double(f.intensity) * 20.0))) : 0;
    const int w_step = want_wet ? std::max(1, int(std::lround(double(f.wet_amount) * double(f.intensity) * 20.0))) : 0;
    const int sig = (m_step & 0xFF) | ((w_step & 0xFF) << 8) |
                    ((int(f.mess_type) & 3) << 16) | ((int(f.wet_type) & 3) << 18) |
                    ((int(f.mess_stage) & 3) << 20) | ((want_diaper ? 1 : 0) << 22) |
                    ((has_diaper_obj ? 1 : 0) << 23);
    if (target->applied_step == sig && target->applied_widen == may_widen && !diag_dump && !force_reapply) {
        const bool morph_match = want_mess && g_morphPieceId == target->id && g_morphType == f.mess_type &&
                                 g_morphVerts.size() == size_t(target->lods[0].n) * 3;
        g_tel.mesh_status = morph_match ? 2 : (has_diaper_obj ? 3 : 1);
        return;
    }

    const bool has_morph = want_mess && bnLoadMorphObj(target->id, f.mess_type, target->lods[0].n);
    const bngarment::CustomObjSurface *surf_ptr = nullptr;
    if (want_mess && !g_diaperMessySurf.empty()) surf_ptr = &g_diaperMessySurf;
    else if (!g_diaperCleanSurf.empty()) surf_ptr = &g_diaperCleanSurf;
    else if (!g_diaperMessySurf.empty() && want_diaper) surf_ptr = &g_diaperMessySurf;

    const int rear_hint = g_bnRearSign.load(std::memory_order_relaxed);
    uint32_t done = 0, moved0 = 0, clamped0 = 0;
    bool used_morph0 = false, used_surf0 = false;

    for (size_t li = 0; li < target->lods.size(); ++li) {
        BnMeshLod &L = target->lods[li];
        std::vector<uint64_t> words;
        uint8_t hdr[0x80];
        bngarment::MeshDeformStats st{};
        const std::vector<double> *morph_ptr = (li == 0 && has_morph) ? &g_morphVerts : nullptr;
        if (!bngarment::build_mesh_words(L.orig_hdr, L.orig,
                                         want_mess ? f.amount : 0.f, f.mess_type, f.mess_stage,
                                         want_wet ? f.wet_amount : 0.f, f.wet_type,
                                         f.intensity, may_widen, words, hdr, st, morph_ptr, rear_hint,
                                         want_diaper, surf_ptr)) {
            if (L.mine) bnPutLod(L, L.orig, L.orig_hdr, "lod zeroed");
            continue;
        }
        if (bnPutLod(L, words, hdr, "pants deform")) {
            ++done;
            if (li == 0) {
                moved0 = st.moved;
                clamped0 = st.clamped;
                used_morph0 = st.used_custom_morph;
                used_surf0 = st.used_custom_surface;
            }
        }
    }
    target->applied_step = done ? sig : -1;
    target->applied_widen = may_widen;
    g_tel.mesh_status = done ? (used_morph0 ? 2 : used_surf0 ? 3 : 1) : -3;
    g_tel.mesh_lods = done;
    g_tel.mesh_verts_moved = moved0;
    g_tel.mesh_verts_clamped = clamped0;
    g_tel.mesh_piece_id = target->id;
}

static void bnStandaloneStepTry(uint64_t ped_a, uint64_t ped_b, const BNFrame &f, double now) {
    try {
        bnStandaloneStepInner(ped_a, ped_b, f, now);
    } catch (...) {
        g_tel.mesh_status = -1;
    }
}

static void bnShutdownInner(int process_exit) {
    try {
        bnDetachPoseHook(!process_exit);
        if (!process_exit) {
            if (g_tintActive && g_tintApplied.route == BN_TINT_BARE) {
                bnTintRestore("unload", g_tintApplied.ped, true);
            }
            if (!g_mine.empty()) bnMeshRestoreAll("unload", true);
        }
        g_tintOwned.clear();
        g_lost.clear();
        g_morphVerts.clear();
        g_morphChecked = false;
        g_diaperCleanSurf = bngarment::CustomObjSurface{};
        g_diaperMessySurf = bngarment::CustomObjSurface{};
        g_diaperObjChecked = false;
        g_equip.active = false;
    } catch (...) {
    }
}

} // namespace

extern "C" {

int bn_local_garment_step(uint64_t ped_a, uint64_t ped_b, const BNFrame *frame,
                          uint64_t wall_ms, BNTelemetry *tel_out) {
    if (!frame || g_runtimeFaults >= 5 || !bnEnsureInit()) {
        if (tel_out) std::memset(tel_out, 0, sizeof *tel_out);
        return 0;
    }
    const double now = double(wall_ms) * 0.001;
    __try {
        bnStandaloneStepTry(ped_a, ped_b, *frame, now);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        ++g_runtimeFaults;
        bnLog("Bathroom Needs | SEH guard caught fault in standalone garment runtime (%d/5).", g_runtimeFaults);
    }
    if (tel_out) *tel_out = g_tel;
    return 1;
}

int bn_local_garment_busy(void) {
    return g_equip.active ? 1 : 0;
}

void bn_local_garment_clear(uint64_t wall_ms) {
    BNFrame blank{};
    blank.who = -1;
    bn_local_garment_step(0, 0, &blank, wall_ms, nullptr);
}

void bn_local_garment_shutdown(int process_exit) {
    __try {
        bnShutdownInner(process_exit);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

} // extern "C"

#else

extern "C" {
int bn_local_garment_step(uint64_t ped_a, uint64_t ped_b, const BNFrame *frame,
                          uint64_t wall_ms, BNTelemetry *tel_out) {
    (void)ped_a; (void)ped_b; (void)frame; (void)wall_ms;
    if (tel_out) memset(tel_out, 0, sizeof *tel_out);
    return 0;
}
int bn_local_garment_busy(void) { return 0; }
void bn_local_garment_clear(uint64_t wall_ms) { (void)wall_ms; }
void bn_local_garment_shutdown(int process_exit) { (void)process_exit; }
}

#endif
