#pragma once
/* Windows/SEH runtime integration for Bathroom Needs 0.6.0 inside Kerosene's bodyshape.cpp.
   Included inside namespace bodyshape { namespace { ... } } after openSkel / fitPose / poseCallback helpers.
   Note: "garment_deform.h" and <unordered_set> are included at file scope at the top of bodyshape.cpp.
   Features (all verified against Xbox Series build 1.0.2.1):
     A. Localized 10-bone gm_l01_* garment pose & type-tuned weighted spring (zero anatomy/body-fat edits).
     B. Localized 0x4042 pants mesh vertex deformation (Omogatari-inspired low-slung pouch + wet cling + optional Blender .obj morph).
     C. Pants-only per-piece material darkening via 0x4d36f0 tiletint (never touches shirt, hair, or skin; zero global wetness).
     D. One-click Showcase Sweatpants equip (Jason 0xBD4DF054 / Lucia 0xF5DB24BE) & worn pants .obj exporter. */

#if defined(_WIN32) && defined(_MSC_VER)

static bngarment::Receiver g_bnRx;
static BNTelemetry g_bnTel{};
static uint32_t g_bnLastDiagSeq = 0;
static uint32_t g_bnLastCmdSeq = 0;

// ---- SEH-safe memory & call helpers (no C++ objects with unwinding in __try frames) ----
static bool bnCopyMem(void* dst, uintptr_t src, size_t n) {
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnWriteMem(uintptr_t dst, const void* src, size_t n) {
    __try {
        std::memcpy(reinterpret_cast<void*>(dst), src, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnCallTintRequest(uintptr_t fn_addr, uintptr_t handler, uint32_t slot,
                              uintptr_t preset_ptr, uint32_t wear, uint32_t blend) {
    using RequestFn = void (*)(uintptr_t, uint32_t, uintptr_t, uint32_t, uint32_t);
    __try {
        reinterpret_cast<RequestFn>(fn_addr)(handler, slot, preset_ptr, wear, blend);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnCallTintStore(uintptr_t fn_addr, uintptr_t first, uint32_t slot) {
    using StoreFn = void (*)(uintptr_t, uint32_t, uint32_t);
    __try {
        reinterpret_cast<StoreFn>(fn_addr)(first, slot, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnWriteU32(uintptr_t dst, uint32_t value) {
    __try {
        *reinterpret_cast<volatile uint32_t*>(dst) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool bnGetModDataDir(wchar_t out[1024]) {
    out[0] = 0;
    HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return false;
    wchar_t path[960] = {};
    DWORD n = GetModuleFileNameW(vh, path, 960);
    if (!n || n >= 960) return false;
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return false;
    slash[1] = 0;
    swprintf(out, 1024, L"%lsBathroomNeeds", path);
    CreateDirectoryW(out, nullptr);
    return true;
}

// ============================================================================
//  Part A: Localized gm_l01_* Garment Bone + Weighted Spring Pose Runtime
//  Separates immutable bind params (Ring<BnBoneSet>) from pose-thread-only
//  tracking state (BnPoseThreadState) -> zero data race & clean fitPose layering.
// ============================================================================
struct BnBoneEnt {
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
    float amount = 0.f, wet_amount = 0.f, intensity = 0.f;
    uint32_t mess_type = BN_MESS_NONE, wet_type = BN_WET_NONE, mess_stage = 1;
    bool use_spring = false;
    bool retire = false;
    BnBoneEnt e[bngarment::kPantsBoneCount];
};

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

static Ring<BnBoneSet> g_bnBones;
static BnPoseThreadState g_bnPoseState{};
static double g_bnQpf = 0.0;
static std::atomic<int> g_bnRearSign{0};

static bool bnBoneMappingOk(const BnBoneSet& S, int count, const int16_t* map) {
    if (count != S.count || count <= 0 || count > 4096 || !map) return false;
    auto chk = [&](int b, int sl) { return b < 0 || (b < count && map[b] == sl); };
    if (!chk(S.anchor_pelvis_bone, S.anchor_pelvis) || !chk(S.anchor_spine0_bone, S.anchor_spine0) ||
        !chk(S.anchor_lthigh_bone, S.anchor_lthigh) || !chk(S.anchor_rthigh_bone, S.anchor_rthigh) ||
        !chk(S.anchor_cb_bone, S.anchor_cb) || !chk(S.anchor_cf_bone, S.anchor_cf))
        return false;
    for (int i = 0; i < S.n; ++i) {
        const BnBoneEnt& e = S.e[i];
        if (e.bone < 0 || e.bone >= count || map[e.bone] != e.slot) return false;
        if (e.parent >= 0 && (e.parent >= count || map[e.parent] != e.pslot)) return false;
    }
    return true;
}

/* Called BEFORE fitPose(skel) so Kerosene's fitPose sees its own prior output
   untouched and never re-captures bnGarmentPose's offset as base pose. */
static void bnGarmentPrePose(uintptr_t skel) {
    BnBoneSet* S = g_bnBones.live.load(std::memory_order_acquire);
    if (!S || S->skel != skel || g_bnPoseState.skel != skel) return;
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    const int count = *reinterpret_cast<int32_t*>(skel + 0x1D4);
    if (!buf || n != S->slots || n != g_bnPoseState.slots || count != g_bnPoseState.count) return;
    const int16_t* map = reinterpret_cast<const int16_t*>(buf + size_t(2 * n + 1) * 48);
    if (!bnBoneMappingOk(*S, count, map)) return;
    for (int i = 0; i < S->n; ++i) {
        const BnBoneEnt& e = S->e[i];
        if (e.spec < 0 || e.spec >= bngarment::kPantsBoneCount || e.slot < 0 || e.slot >= n) continue;
        BnBoneTrack& tr = g_bnPoseState.tr[e.spec];
        if (!tr.seen || tr.bone != e.bone || tr.slot != e.slot) continue;
        float* d = reinterpret_cast<float*>(buf + size_t(e.slot) * 48);
        if (d[4] == tr.lt[0] && d[5] == tr.lt[1] && d[6] == tr.lt[2]) {
            d[4] = tr.bt[0]; d[5] = tr.bt[1]; d[6] = tr.bt[2];
        }
        if (d[8] == tr.ls[0] && d[9] == tr.ls[1] && d[10] == tr.ls[2]) {
            d[8] = tr.bs[0]; d[9] = tr.bs[1]; d[10] = tr.bs[2];
        }
        tr.seen = false;
    }
}

static void bnGarmentPose(uintptr_t skel) {
    BnBoneSet* S = g_bnBones.live.load(std::memory_order_acquire);
    if (!S || S->skel != skel) return;
    const uintptr_t buf = *reinterpret_cast<uintptr_t*>(skel);
    const int n = *reinterpret_cast<int32_t*>(skel + 0x1D8);
    const int count = *reinterpret_cast<int32_t*>(skel + 0x1D4);
    if (!buf || n != S->slots) return;
    const int16_t* map = reinterpret_cast<const int16_t*>(buf + size_t(2 * n + 1) * 48);
    if (!bnBoneMappingOk(*S, count, map)) return;

    if (g_bnPoseState.skel != skel || g_bnPoseState.slots != n || g_bnPoseState.count != count) {
        g_bnPoseState = BnPoseThreadState{};
        g_bnPoseState.skel = skel;
        g_bnPoseState.slots = n;
        g_bnPoseState.count = count;
    }

    const auto upd = reinterpret_cast<UpdateFn>(g_base + kSkelUpdate);
    upd(skel);

    const auto G = [&](int sl) -> const float* {
        return reinterpret_cast<const float*>(buf + size_t(n + 1 + sl) * 48);
    };

    float right[3] = {1.f, 0.f, 0.f}, back[3] = {0.f, 1.f, 0.f}, down[3] = {0.f, 0.f, -1.f};
    float spring_off[3] = {0.f, 0.f, 0.f};
    const bool any_active = (S->amount > 0.f && S->mess_type != BN_MESS_NONE) ||
                            (S->wet_amount > 0.f && S->wet_type != BN_WET_NONE);

    if (!S->retire && any_active && S->anchor_pelvis >= 0 && S->anchor_spine0 >= 0 &&
        S->anchor_lthigh >= 0 && S->anchor_rthigh >= 0) {
        const float* gp = G(S->anchor_pelvis) + 4;
        const float* gs = G(S->anchor_spine0) + 4;
        const float* gl = G(S->anchor_lthigh) + 4;
        const float* gr = G(S->anchor_rthigh) + 4;
        const bool has_fb = S->anchor_cb >= 0 && S->anchor_cf >= 0;
        const float dummy[3] = {0.f, 0.f, 0.f};
        const float* gcb = has_fb ? (G(S->anchor_cb) + 4) : dummy;
        const float* gcf = has_fb ? (G(S->anchor_cf) + 4) : dummy;
        bngarment::compute_pelvis_basis(gl, gr, gp, gs, has_fb, gcb, gcf, right, back, down);
        if (has_fb && down[2] < -0.85f && right[0] > 0.85f && std::fabs(back[1]) > 0.85f) {
            g_bnRearSign.store(back[1] >= 0.f ? 1 : -1, std::memory_order_relaxed);
        }

        if (S->use_spring && S->amount > 0.f && S->mess_type != BN_MESS_NONE) {
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            if (g_bnQpf == 0.0) {
                LARGE_INTEGER f;
                QueryPerformanceFrequency(&f);
                g_bnQpf = double(f.QuadPart);
            }
            const double dt = g_bnPoseState.last_qpc ? double(now.QuadPart - g_bnPoseState.last_qpc) / g_bnQpf : 0.0;
            if (dt <= 0.0 || dt >= 0.002) g_bnPoseState.last_qpc = now.QuadPart;
            const float* anchor_pt = S->anchor_cb >= 0 ? gcb : gp;
            const float stage_f = S->mess_stage >= 3u ? 1.35f : S->mess_stage == 2u ? 1.18f : 1.0f;
            const float sp_str = S->amount * std::min(1.5f, S->intensity) * stage_f;
            g_bnPoseState.spring.step(anchor_pt, dt, sp_str, S->mess_type, spring_off);
        } else {
            g_bnPoseState.spring.reset();
        }
    }

    bool wrote = false;
    for (int i = 0; i < S->n; ++i) {
        const BnBoneEnt& e = S->e[i];
        if (e.spec < 0 || e.spec >= bngarment::kPantsBoneCount || e.slot < 0 || e.slot >= n) continue;
        BnBoneTrack& tr = g_bnPoseState.tr[e.spec];
        if (tr.bone != e.bone || tr.slot != e.slot) {
            tr = BnBoneTrack{};
            tr.bone = e.bone;
            tr.slot = e.slot;
        }
        float* d = reinterpret_cast<float*>(buf + size_t(e.slot) * 48);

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
            const float* P = G(e.pslot);
            const float qc[4] = {-P[0], -P[1], -P[2], P[3]};
            qrot(qc, obj_off, loc_off);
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

static void bnGarmentPoseFault() {
    g_bnBones.live.store(nullptr, std::memory_order_release);
    g_bnTel.bone_status = -1;
}

static void bnBindBones(uintptr_t ped, float amount, uint32_t mess_type, uint32_t mess_stage,
                        float wet_amount, uint32_t wet_type, float intensity, uint32_t flags, bool diag_dump) {
    BnBoneSet* live = g_bnBones.live.load(std::memory_order_acquire);
    const bool want = ((amount > 0.f && mess_type != BN_MESS_NONE) || (wet_amount > 0.f && wet_type != BN_WET_NONE)) &&
                      intensity > 0.f && (flags & BN_FLAG_BONES);
    if (!want && !live) {
        g_bnTel.bone_status = 0;
        g_bnTel.bone_count = 0;
        return;
    }
    Skel s;
    if (!ped || !openSkel(ped, s)) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_bnTel.bone_status = want ? -2 : 0;
        g_bnTel.bone_count = 0;
        return;
    }

    BnBoneSet* S = g_bnBones.fresh();
    S->skel = s.obj;
    S->slots = s.n;
    S->count = int(s.count);
    S->amount = want ? amount : 0.f;
    S->wet_amount = want ? wet_amount : 0.f;
    S->mess_type = mess_type;
    S->wet_type = wet_type;
    S->mess_stage = mess_stage;
    S->intensity = intensity;
    S->use_spring = (flags & BN_FLAG_SPRING) != 0;
    S->retire = !want;

    auto bind_anchor = [&](const char* nm, int& b_out, int& sl_out) {
        b_out = boneIndex(s.obj, nm);
        sl_out = b_out >= 0 ? slotOf(s, b_out) : -1;
        if (sl_out < 0) b_out = -1;
    };
    bind_anchor("skel_pelvis", S->anchor_pelvis_bone, S->anchor_pelvis);
    bind_anchor("skel_spine0", S->anchor_spine0_bone, S->anchor_spine0);
    bind_anchor("skel_l_thigh", S->anchor_lthigh_bone, S->anchor_lthigh);
    bind_anchor("skel_r_thigh", S->anchor_rthigh_bone, S->anchor_rthigh);
    bind_anchor("gm_l01_c_pelvis_cb", S->anchor_cb_bone, S->anchor_cb);
    bind_anchor("gm_l01_c_pelvis_cf", S->anchor_cf_bone, S->anchor_cf);

    bool taken[2048] = {};
    int bound = 0;
    for (int i = 0; i < bngarment::kPantsBoneCount; ++i) {
        const auto& sp = bngarment::kPantsBones[i];
        const int bi = boneIndex(s.obj, sp.name);
        const int sl = bi >= 0 ? slotOf(s, bi) : -1;
        const int pb = bi >= 0 ? parentOf(s, bi) : -1;
        const int psl = pb >= 0 ? slotOf(s, pb) : -1;
        if (diag_dump) {
            util::log("bn6 bone: %-22s idx=%d slot=%d parent=%d pslot=%d", sp.name, bi, sl, pb, psl);
        }
        if (sl < 0 || sl >= 2048 || taken[sl]) continue;
        taken[sl] = true;
        BnBoneEnt& e = S->e[S->n++];
        e.spec = i;
        e.bone = bi;
        e.slot = sl;
        e.parent = psl >= 0 ? pb : -1;
        e.pslot = psl;
        e.release = !want;
        ++bound;
    }

    if (!want && S->n == 0) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_bnTel.bone_status = 0;
        g_bnTel.bone_count = uint32_t(bound);
        return;
    }
    if (want && bound == 0) {
        g_bnBones.live.store(nullptr, std::memory_order_release);
        g_bnTel.bone_status = -2;
        g_bnTel.bone_count = 0;
        return;
    }

    g_bnBones.live.store(S, std::memory_order_release);
    g_bnTel.bone_status = want ? 1 : 0;
    g_bnTel.bone_count = uint32_t(bound);
}

// ============================================================================
//  Part B: Pants-Only Per-Piece Material Darkening (0x4d36f0 tiletint)
//  Verified against Modmee garment_rgb.inc / garment_rgb.hpp (build 1.0.2.1).
//  Supports Route 0 (layered), Route 1 (forced), AND Route 2 (bare/borrow for
//  preset==0 stock pants — 2,061 of 3,066 GTA VI clothing items!).
//  Targets ONLY lower-body slots — NEVER shirts, hair, face, or skin!
// ============================================================================
struct BnTintParam {
    uint32_t key, value;
    uint8_t layer, part;
    uint16_t reserved;
};
static_assert(sizeof(BnTintParam) == 12);

enum BnTintRoute : uint8_t {
    BN_TINT_LAYERED = 0,
    BN_TINT_FORCED  = 1,
    BN_TINT_BARE    = 2
};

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

static BnTintSlot g_bnTintApplied{};
static BnTintCopy g_bnTintCopy{};
static std::vector<BnTintOwned> g_bnTintOwned;
static bool g_bnTintActive = false;
static uint32_t g_bnTintAppliedRgb = 0xFFFFFFFFu;
static int g_bnTintProfileOk = -1;     // -1 unchecked, 0 bad, 1 ok
static int g_bnTintBareProfileOk = -1; // -1 unchecked, 0 bad, 1 ok

static bool bnTintProfileOk() {
    if (g_bnTintProfileOk >= 0) return g_bnTintProfileOk == 1;
    auto check_bytes = [](uintptr_t rva, const uint8_t* sig, size_t len) -> bool {
        uint8_t buf[32] = {};
        return len <= sizeof buf && bnCopyMem(buf, g_base + rva, len) && std::memcmp(buf, sig, len) == 0;
    };
    static const uint8_t s_req[]  = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x81,0xEC,0x90,0,0,0,0x48,0x89,0xCE};
    static const uint8_t s_set[]  = {0x0F,0xB6,0x54,0x08,0x25,0x44,0x0F,0xB6,0x4C,0x08,0x24,0x48,0x89,0xF1,0x89,0x54,0x24,0x20,0x44,0x89,0xF2};
    static const uint8_t s_pop[]  = {0x4C,0x89,0xF1,0xE8,0xF5,0x7E,0x2F,0x01,0xBA,0,0x0F,0,0,0x4C,0x89,0xF1};
    static const uint8_t s_com[]  = {0x89,0xD0,0x48,0xC1,0xE0,0x07,0x44,0x89,0x44,0x01,0x74,0xC3};
    const bool ok = check_bytes(0x4D36F0, s_req, sizeof s_req) &&
                    check_bytes(0x35B55D5, s_set, sizeof s_set) &&
                    check_bytes(0x4D3B83, s_pop, sizeof s_pop) &&
                    check_bytes(0x4D3910, s_com, sizeof s_com);
    g_bnTintProfileOk = ok ? 1 : 0;
    if (!ok) util::log("bn6 tint: 0x4d36f0 byte signature mismatch - pants-only tint disabled");
    return ok;
}

static bool bnTintBareProfileOk() {
    if (g_bnTintBareProfileOk >= 0) return g_bnTintBareProfileOk == 1;
    static const uint8_t s_loop[] = {0x48,0x63,0xC2,0x44,0x89,0x84,0x81,0x28,0x01,0x00,0x00,0xC3};
    uint8_t buf[sizeof s_loop] = {};
    const bool ok = bnCopyMem(buf, g_base + 0x4D3920, sizeof s_loop) && std::memcmp(buf, s_loop, sizeof s_loop) == 0;
    g_bnTintBareProfileOk = ok ? 1 : 0;
    return ok;
}

static int bnLowerPlaceRank(uint32_t place) {
    // 2 = outer pants/shorts/skirts/dress/swimsuit, 1 = undies fallback, 0 = other
    switch (place) {
    case 0x1D4C528Au: case 0xC9A23663u: case 0xAED56539u:
    case 0x917311A8u: case 0x49C12CE0u: case 0xF5D208E9u:
    case 0xA0E3AB7Fu: case 0xDAB87ACEu: case 0xFC364CF7u:
    case 0xF6D4976Du:
    case 0xE067789Fu: case 0xF6DA9DB6u: case 0x98647411u:
    case 0x1FA32872u: case 0x12E116B2u: case 0xDBF778A1u:
        return 2;
    case 0x768BC00Au: case 0x3E3E663Eu: case 0xC78A7E1Bu:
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
    for (const auto& o : g_bnTintOwned) {
        if (o.ped == ped && o.slot == slot && o.item == item && o.offset == offset) return true;
    }
    return false;
}

static void bnTintOwn(uintptr_t ped, uint32_t slot, uint32_t item, uint32_t offset, uint32_t wrinkle) {
    for (auto& o : g_bnTintOwned) {
        if (o.ped == ped && o.slot == slot && o.item == item) {
            o.offset = offset;
            return;
        }
    }
    if (g_bnTintOwned.size() >= 64) g_bnTintOwned.erase(g_bnTintOwned.begin());
    g_bnTintOwned.push_back({ped, slot, item, offset, wrinkle});
}

static bool bnTintDisown(uintptr_t ped, uint32_t slot, uint32_t item, uint32_t& wrinkle_out) {
    for (auto it = g_bnTintOwned.begin(); it != g_bnTintOwned.end(); ++it) {
        if (it->ped == ped && it->slot == slot && it->item == item) {
            wrinkle_out = it->wrinkle;
            g_bnTintOwned.erase(it);
            return true;
        }
    }
    return false;
}

// Modmee Route 2 check (garment_rgb.inc): 1 if every material carries shader var 0x99177ad3 (block belongs
// to another system, do not touch); 0 if at least one lacks it (game assigns default block 0); -1 unreadable.
static int bnKeepsBlock(uintptr_t model) {
    auto plain = [](uint64_t v) { return v >= 0x10000 && v < 0x00007FFFFFFFFFFFull && !(v & 7); };
    uint64_t group = 0, mats = 0;
    uint16_t n = 0;
    if (!bnCopyMem(&group, model + 0x10, 8) || !plain(group) ||
        !bnCopyMem(&n, uintptr_t(group) + 0x18, 2) || n > 256 ||
        (n && (!bnCopyMem(&mats, uintptr_t(group) + 0x10, 8) || !plain(mats))))
        return -1;
    for (unsigned k = 0; k < n; ++k) {
        uint64_t material = 0, shader = 0, vars = 0;
        uint8_t count = 0;
        uint16_t at = 0;
        if (!bnCopyMem(&material, uintptr_t(mats) + size_t(k) * 8, 8) || !plain(material) ||
            !bnCopyMem(&shader, uintptr_t(material), 8) || !plain(shader) ||
            !bnCopyMem(&vars, uintptr_t(shader) + 0xC98, 8) || !plain(vars) ||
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
    auto plain = [](uint64_t v) { return v >= 0x10000 && v < 0x00007FFFFFFFFFFFull && !(v & 7); };
    for (uint32_t i = 0; i < count; ++i) {
        const uintptr_t rec = list + size_t(i) * 0x110;
        uint32_t gate = 0, offset = 0, size = 0;
        uint64_t preset = 0, table = 0, colours = 0;
        uint8_t ready = 0;
        if (!bnCopyMem(&gate, handler + 0x318 + size_t(i) * 4, 4) || !gate) continue;
        if (!bnCopyMem(&offset, render + size_t(i) * 128 + 0x74, 4) ||
            offset == 0 || (offset % 0xF00u) != 0 || offset >= 320u * 0xF00u) continue;
        if (!bnCopyMem(&preset, rec + 0x08, 8) || !plain(preset)) continue;
        if (!bnCopyMem(&ready, rec + 0x26, 1) || ready != 1) continue;
        if (!bnCopyMem(&table, uintptr_t(preset) + 0x08, 8) || !plain(table)) continue;
        if (!bnCopyMem(&size, uintptr_t(table) + 0x7C, 4) || size + 32u > 512u) continue;
        if (size && (!bnCopyMem(&colours, uintptr_t(table) + 0x80, 8) || !plain(colours))) continue;
        std::vector<BnTintParam> p(size);
        if (size && !bnCopyMem(p.data(), uintptr_t(colours), size_t(size) * sizeof(BnTintParam))) continue;
        if (std::is_sorted(p.begin(), p.end(), [](const BnTintParam& a, const BnTintParam& b) { return a.key < b.key; }))
            return uintptr_t(preset);
    }
    return 0;
}

static bool bnTintSlotStillLive(uintptr_t live_ped, const BnTintSlot& ap) {
    if (!live_ped || live_ped != ap.ped || ap.slot >= 64) return false;
    auto plain = [](uint64_t v) { return v >= 0x10000 && v < 0x00007FFFFFFFFFFFull && !(v & 7); };
    uint64_t handler = 0, app = 0, list = 0, render = 0;
    uint32_t count = 0;
    if (!bnCopyMem(&handler, live_ped + 0x28, 8) || uintptr_t(handler) != ap.handler ||
        !bnCopyMem(&app, uintptr_t(handler) + 0x150, 8) || !plain(app) ||
        !bnCopyMem(&count, uintptr_t(app) + 0x1C, 4) || ap.slot >= count || count > 64 ||
        !bnCopyMem(&list, uintptr_t(app) + 0x20, 8) || !plain(list) ||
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

static bool bnFindPantsTintSlot(uintptr_t ped, BnTintSlot& out, bool diag_dump) {
    out = BnTintSlot{};
    auto plain = [](uint64_t v) { return v >= 0x10000 && v < 0x00007FFFFFFFFFFFull && !(v & 7); };
    uint64_t handler = 0, app = 0, list = 0, models = 0, render = 0;
    uint32_t count = 0, mcount = 0;
    if (!ped || !bnCopyMem(&handler, ped + 0x28, 8) || !plain(handler) ||
        !bnCopyMem(&app, handler + 0x150, 8) || !plain(app) ||
        !bnCopyMem(&count, app + 0x1C, 4) || count == 0 || count > 64 ||
        !bnCopyMem(&list, app + 0x20, 8) || !plain(list) ||
        !bnCopyMem(&mcount, app + 0x28, 4) || mcount == 0 || mcount > 64 ||
        !bnCopyMem(&models, app + 0x30, 8) || !plain(models) ||
        !bnCopyMem(&render, handler + 0x300, 8) || !plain(render))
        return false;

    constexpr uint32_t kTileKey = 0xF574261Bu;
    auto is_usable = [](const BnTintParam& p) {
        return p.key == kTileKey && (p.value >> 24) && (p.layer <= 3 || p.layer == 255) && (p.part < 8 || p.part == 255);
    };

    const uint32_t limit = std::min(count, mcount);
    BnTintSlot best{};
    int best_score = 0;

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
            util::log("bn6 tint slot %u: item=%08X place=%08X rank=%d gate=%u ready=%u offset=%u preset=%p",
                      i, item, place, rank, gate, unsigned(ready), offset, reinterpret_cast<void*>(preset));
        }
        if (!gate) continue;

        // Route 2 (Modmee bare / borrow): piece has no stock material preset (preset == 0).
        if (preset == 0) {
            const int score = (rank == 2) ? 3 : 1;
            if (score <= best_score || !bnTintBareProfileOk()) continue;
            if (offset != 0 && !bnTintOwnedBlock(ped, i, item, offset)) continue;
            uint64_t piece_model = 0;
            for (int off_m : {48, 24, 0}) {
                uint64_t m = 0;
                if (bnCopyMem(&m, uintptr_t(models) + size_t(i) * 80 + size_t(off_m), 8) && plain(m)) {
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
        if (ready != 1 || !offset_ok || !plain(preset)) continue;
        if (!bnCopyMem(&table, uintptr_t(preset) + 0x08, 8) || !plain(table)) continue;
        uint32_t flags = 0, size = 0;
        if (!bnCopyMem(&flags, uintptr_t(table) + 0x04, 4) ||
            !bnCopyMem(&size, uintptr_t(table) + 0x7C, 4) || size > 512)
            continue;
        if (size && (!bnCopyMem(&colours, uintptr_t(table) + 0x80, 8) || !plain(colours))) continue;

        std::vector<BnTintParam> params(size);
        if (size && !bnCopyMem(params.data(), uintptr_t(colours), size_t(size) * sizeof(BnTintParam))) continue;

        bool has_live = false;
        uint32_t base_rgb = 0x909090u;
        for (const auto& p : params) {
            if (is_usable(p)) {
                base_rgb = bnUnpackBgr(p.value);
                has_live = true;
                break;
            }
        }
        const bool sorted = std::is_sorted(params.begin(), params.end(),
                                           [](const BnTintParam& a, const BnTintParam& b) { return a.key < b.key; });
        if (!has_live && (!sorted || size + 32 > 512)) continue;
        if (!has_live) {
            for (const auto& p : params) {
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

static void bnTintRestore(const char* why, uintptr_t live_ped, bool quiet_unload = false) {
    if (!g_bnTintActive) return;
    if (bnTintProfileOk() && bnTintSlotStillLive(live_ped, g_bnTintApplied)) {
        if (g_bnTintApplied.route == BN_TINT_BARE) {
            if (bnTintBareProfileOk()) {
                bnCallTintStore(g_base + 0x4D3920, g_bnTintApplied.handler + 0x2F0, g_bnTintApplied.slot);
                bnCallTintStore(g_base + 0x4D3910, g_bnTintApplied.render, g_bnTintApplied.slot);
                uint32_t saved_wrinkle = 0xFFFFFFFFu, cur_wrinkle = 0;
                const uintptr_t wrinkle_at = g_bnTintApplied.render + size_t(g_bnTintApplied.slot) * 128 + 0x5C;
                if (bnTintDisown(g_bnTintApplied.ped, g_bnTintApplied.slot, g_bnTintApplied.item, saved_wrinkle) &&
                    saved_wrinkle != 0xFFFFFFFFu && bnCopyMem(&cur_wrinkle, wrinkle_at, 4) && cur_wrinkle == 0xFFFFFFFFu) {
                    bnWriteU32(wrinkle_at, saved_wrinkle);
                }
                if (!quiet_unload)
                    util::log("bn6 tint: restored bare pants slot %u item %08X (%s)", g_bnTintApplied.slot, g_bnTintApplied.item, why);
            }
        } else if (g_bnTintApplied.preset) {
            bnCallTintRequest(g_base + 0x4D36F0, g_bnTintApplied.handler, g_bnTintApplied.slot,
                              g_bnTintApplied.preset, g_bnTintApplied.wear, g_bnTintApplied.blend);
            if (!quiet_unload)
                util::log("bn6 tint: restored pants slot %u item %08X (%s)", g_bnTintApplied.slot, g_bnTintApplied.item, why);
        }
    } else {
        uint32_t unused = 0;
        bnTintDisown(g_bnTintApplied.ped, g_bnTintApplied.slot, g_bnTintApplied.item, unused);
    }
    g_bnTintActive = false;
    g_bnTintApplied = BnTintSlot{};
    g_bnTintAppliedRgb = 0xFFFFFFFFu;
    g_bnTel.tint_status = 0;
}

static void bnTintTick(uintptr_t ped, int who, float mess_amount, uint32_t mess_type, uint32_t mess_stage,
                       float wet_amount, uint32_t wet_type, float intensity, uint32_t flags, bool diag_dump) {
    const bool want_any = ((mess_amount > 0.f && mess_type != BN_MESS_NONE) ||
                           (wet_amount > 0.f && wet_type != BN_WET_NONE)) &&
                          intensity > 0.f && (flags & BN_FLAG_TINT) != 0;
    if (!ped || who < 0 || !want_any) {
        if (g_bnTintActive) bnTintRestore(!ped || who < 0 ? "actor unavailable" : "cleaned / off", ped);
        g_bnTel.tint_status = 0;
        return;
    }
    if (!bnTintProfileOk()) {
        g_bnTel.tint_status = -1;
        return;
    }
    BnTintSlot cur;
    if (!bnFindPantsTintSlot(ped, cur, diag_dump)) {
        if (g_bnTintActive) bnTintRestore("pants piece changed", ped);
        g_bnTel.tint_status = -2;
        return;
    }
    if (g_bnTintActive && (cur.ped != g_bnTintApplied.ped || cur.slot != g_bnTintApplied.slot ||
                           cur.item != g_bnTintApplied.item || cur.preset != g_bnTintApplied.preset ||
                           cur.route != g_bnTintApplied.route)) {
        bnTintRestore("equipped different pants", ped);
    }

    const uint32_t target_rgb = bngarment::compute_pants_tint_rgb(
        cur.orig_rgb, wet_amount, wet_type, mess_amount, mess_type, mess_stage, intensity);
    if (g_bnTintActive && target_rgb == g_bnTintAppliedRgb && !diag_dump) {
        g_bnTel.tint_status = 1;
        return;
    }

    constexpr uint32_t kTileKey = 0xF574261Bu;
    const uint32_t packed_bgr = bnUnpackBgr(target_rgb);

    if (cur.route == BN_TINT_BARE) {
        // Prepare zeroed or donor-borrowed private preset + table + 32-entry tiletint block
        g_bnTintCopy.preset.fill(0);
        g_bnTintCopy.table.fill(0);
        std::vector<BnTintParam> donor_params;
        if (cur.donor) {
            uint64_t inner = 0, dcol = 0;
            uint32_t dsz = 0;
            if (bnCopyMem(g_bnTintCopy.preset.data(), cur.donor, g_bnTintCopy.preset.size())) {
                std::memcpy(&inner, g_bnTintCopy.preset.data() + 0x08, sizeof inner);
                if (inner && bnCopyMem(g_bnTintCopy.table.data(), uintptr_t(inner), g_bnTintCopy.table.size())) {
                    std::memcpy(&dsz, g_bnTintCopy.table.data() + 0x7C, 4);
                    std::memcpy(&dcol, g_bnTintCopy.table.data() + 0x80, sizeof dcol);
                    if (dsz <= 480u && (!dsz || dcol)) {
                        donor_params.resize(dsz);
                        if (dsz && !bnCopyMem(donor_params.data(), uintptr_t(dcol), size_t(dsz) * sizeof(BnTintParam))) {
                            donor_params.clear();
                            g_bnTintCopy.preset.fill(0);
                            g_bnTintCopy.table.fill(0);
                        }
                    } else {
                        g_bnTintCopy.preset.fill(0);
                        g_bnTintCopy.table.fill(0);
                    }
                } else {
                    g_bnTintCopy.preset.fill(0);
                    g_bnTintCopy.table.fill(0);
                }
            }
        }
        g_bnTintCopy.params.clear();
        g_bnTintCopy.params.reserve(donor_params.size() + 32);
        size_t at = 0;
        while (at < donor_params.size() && donor_params[at].key < kTileKey)
            g_bnTintCopy.params.push_back(donor_params[at++]);
        for (uint8_t part = 0; part < 8; ++part)
            for (uint8_t entry = 0; entry < 4; ++entry)
                g_bnTintCopy.params.push_back({kTileKey, 0xFF000000u | packed_bgr, entry, part, 0});
        for (; at < donor_params.size(); ++at)
            if (donor_params[at].key != kTileKey) g_bnTintCopy.params.push_back(donor_params[at]);
        const uint32_t nsz = uint32_t(g_bnTintCopy.params.size());
        std::memcpy(g_bnTintCopy.table.data() + 0x7C, &nsz, 4);
    } else {
        // Prepare private copy of preset + table + parameter array (never mutates game preset).
        if (!bnCopyMem(g_bnTintCopy.preset.data(), cur.preset, g_bnTintCopy.preset.size()) ||
            !bnCopyMem(g_bnTintCopy.table.data(), cur.table, g_bnTintCopy.table.size())) {
            g_bnTel.tint_status = -1;
            return;
        }
        if (cur.route == BN_TINT_LAYERED) {
            g_bnTintCopy.params = cur.orig_params;
            for (auto& p : g_bnTintCopy.params) {
                if (p.key == kTileKey && (p.value >> 24) && (p.layer <= 3 || p.layer == 255) && (p.part < 8 || p.part == 255))
                    p.value = (p.value & 0xFF000000u) | packed_bgr;
            }
        } else {
            g_bnTintCopy.params.clear();
            g_bnTintCopy.params.reserve(cur.orig_params.size() + 32);
            size_t at = 0;
            while (at < cur.orig_params.size() && cur.orig_params[at].key < kTileKey)
                g_bnTintCopy.params.push_back(cur.orig_params[at++]);
            for (uint8_t part = 0; part < 8; ++part)
                for (uint8_t entry = 0; entry < 4; ++entry)
                    g_bnTintCopy.params.push_back({kTileKey, 0xFF000000u | packed_bgr, entry, part, 0});
            for (; at < cur.orig_params.size(); ++at)
                if (cur.orig_params[at].key != kTileKey) g_bnTintCopy.params.push_back(cur.orig_params[at]);
            const uint32_t nsz = uint32_t(g_bnTintCopy.params.size());
            std::memcpy(g_bnTintCopy.table.data() + 0x7C, &nsz, 4);
        }
    }

    void* tbl_ptr = g_bnTintCopy.table.data();
    void* par_ptr = g_bnTintCopy.params.data();
    std::memcpy(g_bnTintCopy.preset.data() + 0x08, &tbl_ptr, sizeof tbl_ptr);
    std::memcpy(g_bnTintCopy.table.data() + 0x80, &par_ptr, sizeof par_ptr);

    uint32_t wrinkle_before = 0xFFFFFFFFu;
    if (cur.route == BN_TINT_BARE && cur.render && cur.slot < 64) {
        bnCopyMem(&wrinkle_before, cur.render + size_t(cur.slot) * 128 + 0x5C, 4);
    }

    if (bnCallTintRequest(g_base + 0x4D36F0, cur.handler, cur.slot,
                          reinterpret_cast<uintptr_t>(g_bnTintCopy.preset.data()), cur.wear, cur.blend)) {
        if (cur.route == BN_TINT_BARE && cur.render && cur.slot < 64) {
            uint32_t offset_after = 0;
            if (bnCopyMem(&offset_after, cur.render + size_t(cur.slot) * 128 + 0x74, 4) && offset_after) {
                bnTintOwn(cur.ped, cur.slot, cur.item, offset_after, wrinkle_before);
            }
        }
        g_bnTintApplied = std::move(cur);
        g_bnTintActive = true;
        g_bnTintAppliedRgb = target_rgb;
        g_bnTel.tint_status = 1;
        if (diag_dump || (flags & BN_FLAG_DIAG)) {
            const char* rname = g_bnTintApplied.route == BN_TINT_BARE ? "bare" :
                                g_bnTintApplied.route == BN_TINT_FORCED ? "forced" : "layered";
            util::log("bn6 tint: pants slot %u item %08X RGB %06X -> %06X (route=%s donor=%d)",
                      g_bnTintApplied.slot, g_bnTintApplied.item, g_bnTintApplied.orig_rgb, target_rgb,
                      rname, g_bnTintApplied.donor != 0 ? 1 : 0);
        }
    } else {
        g_bnTel.tint_status = -1;
    }
}

// ============================================================================
//  Part C: Localized 0x4042 Garment Mesh Vertex Deformation + Blender .obj Morph
// ============================================================================
struct BnMeshLod {
    uintptr_t at = 0;
    uint32_t el = 0, slot = 0, n = 0;
    uint8_t orig_hdr[0x80] = {};
    uint8_t cur_hdr[0x80] = {};
    std::vector<uint64_t> orig;
    std::vector<uint64_t> cur;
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

static std::vector<BnMeshPiece> g_bnPieces;
static std::map<uintptr_t, BnMeshBackup> g_bnMine;
static std::map<uintptr_t, uint64_t> g_bnLost;
static uintptr_t g_bnMeshPed = 0;
static int g_bnMeshWho = -1;
static double g_bnMeshNextScan = 0.0;
static double g_bnMeshQuietUntil = 0.0;
static double g_bnLastFrameNow = 0.0;
static bool g_bnPendingExport = false;
static bool g_bnPendingReload = false;

// Cached optional Blender-sculpted morph target loaded from BathroomNeeds\pants_morph_*.obj
static uint64_t g_bnMorphPieceId = 0;
static uint32_t g_bnMorphType = 0xFFFFFFFFu;
static bool g_bnMorphChecked = false;
static std::vector<double> g_bnMorphVerts;

static bool bnLoadMorphObj(uint64_t piece_id, uint32_t mess_type, uint32_t expected_verts) {
    if (g_bnMorphChecked && g_bnMorphPieceId == piece_id && g_bnMorphType == mess_type)
        return g_bnMorphVerts.size() == size_t(expected_verts) * 3;
    g_bnMorphChecked = true;
    g_bnMorphPieceId = piece_id;
    g_bnMorphType = mess_type;
    g_bnMorphVerts.clear();

    wchar_t dir[1024];
    if (!bnGetModDataDir(dir)) return false;
    const wchar_t* tag = mess_type == BN_MESS_HEAVY ? L"heavy" : mess_type == BN_MESS_LOOSE ? L"loose" : L"bulky";
    wchar_t path1[1200], path2[1200];
    swprintf(path1, 1200, L"%ls\\pants_morph_%ls_%016llX.obj", dir, tag, static_cast<unsigned long long>(piece_id));
    swprintf(path2, 1200, L"%ls\\pants_morph_%016llX.obj", dir, static_cast<unsigned long long>(piece_id));

    FILE* f = _wfopen(path1, L"rb");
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
        g_bnMorphVerts = std::move(verts);
        util::log("bn6 morph: loaded custom Blender morph for piece %016llX (%u verts)",
                  static_cast<unsigned long long>(piece_id), expected_verts);
        return true;
    }
    util::log("bn6 morph: ignored .obj for piece %016llX (vertex count %zu != expected %u)",
              static_cast<unsigned long long>(piece_id), verts.size() / 3, expected_verts);
    return false;
}

static bool bnExportPantsObj(const BnMeshPiece& P) {
    if (P.lods.empty()) return false;
    wchar_t dir[1024], path[1200];
    if (!bnGetModDataDir(dir)) return false;
    swprintf(path, 1200, L"%ls\\pants_export_%016llX.obj", dir, static_cast<unsigned long long>(P.id));
    FILE* f = _wfopen(path, L"wb");
    if (!f) return false;
    const BnMeshLod& L0 = P.lods[0];
    std::fprintf(f, "# Bathroom Needs 0.6.0 exported GTA VI 0x4042 pants LOD0 (piece %016llX, %u verts)\n",
                 static_cast<unsigned long long>(P.id), L0.n);
    std::fprintf(f, "# To create a custom Blender morph: move vertices WITHOUT adding/deleting vertices,\n");
    std::fprintf(f, "# keep vertex order on export, and save as BathroomNeeds\\pants_morph_%016llX.obj\n",
                 static_cast<unsigned long long>(P.id));
    for (uint32_t i = 0; i < L0.n; ++i) {
        double p[3];
        bngarment::decode_vertex(L0.orig_hdr, L0.orig[i], p);
        std::fprintf(f, "v %.6f %.6f %.6f\n", p[0], p[1], p[2]);
    }
    std::fclose(f);
    util::log("bn6 export: wrote BathroomNeeds\\pants_export_%016llX.obj (%u verts)",
              static_cast<unsigned long long>(P.id), L0.n);
    util::toast("Exported pants_export_%016llX.obj (%u verts)", static_cast<unsigned long long>(P.id), L0.n);
    return true;
}

static uint64_t bnHashWords(const std::vector<uint64_t>& w) {
    return bngarment::fnv1a(0xCBF29CE484222325ull, w.data(), w.size() * 8);
}

static bool bnResRangeOf(uintptr_t ptr, uintptr_t& lo, uintptr_t& hi) {
    struct Cached { uintptr_t lo, hi; };
    static std::vector<Cached> cache;
    for (const auto& r : cache) {
        if (ptr >= r.lo && ptr < r.hi) { lo = r.lo; hi = r.hi; return true; }
    }
    MEMORY_BASIC_INFORMATION mbi{};
    if (!ptr || VirtualQuery(reinterpret_cast<const void*>(ptr), &mbi, sizeof mbi) != sizeof mbi ||
        !mbi.AllocationBase || mbi.State != MEM_COMMIT || mbi.Type == MEM_IMAGE)
        return false;
    const uintptr_t ab = reinterpret_cast<uintptr_t>(mbi.AllocationBase);
    uintptr_t a = ab;
    MEMORY_BASIC_INFORMATION m2{};
    for (int guard = 0; guard < 200000 &&
         VirtualQuery(reinterpret_cast<const void*>(a), &m2, sizeof m2) == sizeof m2 &&
         reinterpret_cast<uintptr_t>(m2.AllocationBase) == ab; ++guard) {
        a = reinterpret_cast<uintptr_t>(m2.BaseAddress) + m2.RegionSize;
    }
    if (a <= ab) return false;
    if (cache.size() >= 16) cache.erase(cache.begin());
    cache.push_back({ab, a});
    lo = ab; hi = a;
    return true;
}

static bool bnReadBlockHdr(uintptr_t at, uint8_t hdr[0x80], bngarment::QuantBlock& qb) {
    if (!at || (at & 0xFFFFu) || !bnCopyMem(hdr, at, 0x80)) return false;
    return bngarment::parse_header(hdr, qb);
}

static bool bnHolds(const BnMeshLod& L, const uint8_t hdr[0x80], const std::vector<uint64_t>& words) {
    if (!L.at || !L.n || words.size() != L.n) return false;
    uint8_t h[0x80];
    if (!bnCopyMem(h, L.at, sizeof h) || std::memcmp(h, hdr, sizeof h) != 0) return false;
    std::vector<uint64_t> now(L.n);
    return bnCopyMem(now.data(), L.at + 0x80, size_t(L.n) * 8) &&
           std::memcmp(now.data(), words.data(), size_t(L.n) * 8) == 0;
}

static void bnLose(uintptr_t at, const std::vector<uint64_t>& orig, const std::vector<uint64_t>& cur) {
    g_bnMine.erase(at);
    if (cur.empty() || cur == orig) return;
    std::vector<uint64_t> now(cur.size());
    if (bnCopyMem(now.data(), at + 0x80, now.size() * 8) && now == cur) {
        if (g_bnLost.size() >= 256 && !g_bnLost.count(at)) g_bnLost.erase(g_bnLost.begin());
        g_bnLost[at] = bnHashWords(cur);
    }
}

static bool bnPutLod(BnMeshLod& L, const std::vector<uint64_t>& words, const uint8_t hdr[0x80], const char* why) {
    const std::vector<uint64_t>& expect_words = L.mine ? L.cur : L.orig;
    const uint8_t* expect_hdr = L.mine ? L.cur_hdr : L.orig_hdr;
    if (!bnHolds(L, expect_hdr, expect_words)) {
        util::log("bn6 mesh: piece %u lod %p changed unexpectedly (%s) - write skipped", L.el, reinterpret_cast<void*>(L.at), why);
        return false;
    }
    const bool hdr_changed = std::memcmp(hdr, expect_hdr, 0x80) != 0;
    if (!bnWriteMem(L.at + 0x80, words.data(), size_t(L.n) * 8) ||
        (hdr_changed && (!bnWriteMem(L.at + 0x60, hdr + 0x60, 12) || !bnWriteMem(L.at + 0x70, hdr + 0x70, 12)))) {
        util::log("bn6 mesh: piece %u lod %p write faulted (%s)", L.el, reinterpret_cast<void*>(L.at), why);
        std::vector<uint64_t> now(L.n);
        if (bnCopyMem(now.data(), L.at + 0x80, size_t(L.n) * 8) && now != L.orig) {
            if (g_bnLost.size() >= 256 && !g_bnLost.count(L.at)) g_bnLost.erase(g_bnLost.begin());
            g_bnLost[L.at] = bnHashWords(now);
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
        BnMeshBackup& b = g_bnMine[L.at];
        b.orig = L.orig;
        b.cur = L.cur;
        std::memcpy(b.orig_hdr, L.orig_hdr, 0x80);
        std::memcpy(b.cur_hdr, L.cur_hdr, 0x80);
    } else {
        g_bnMine.erase(L.at);
    }
    return true;
}

static int bnRestorePiece(BnMeshPiece& P, const char* why) {
    int n = 0;
    for (BnMeshLod& L : P.lods) {
        if (!L.mine) continue;
        if (bnPutLod(L, L.orig, L.orig_hdr, why)) ++n;
        else { bnLose(L.at, L.orig, L.cur); L.mine = false; }
    }
    P.applied_step = -1;
    P.applied_widen = false;
    return n;
}

static void bnMeshRestoreAll(const char* why) {
    int total = 0;
    for (BnMeshPiece& P : g_bnPieces) total += bnRestorePiece(P, why);
    if (total > 0) util::log("bn6 mesh: restored %d LOD block(s) (%s)", total, why);
    g_bnPieces.clear();
    g_bnMine.clear();
    g_bnTel.mesh_status = 0;
    g_bnTel.mesh_lods = 0;
    g_bnTel.mesh_verts_moved = 0;
    g_bnTel.mesh_verts_clamped = 0;
    g_bnTel.mesh_piece_id = 0;
}

struct BnMeshCand { uint32_t el, slot; uintptr_t at; uint32_t place; };

static bool bnWalkGarmentBlocks(uintptr_t ped, std::vector<BnMeshCand>& out) {
    out.clear();
    auto plain = [](uint64_t v) { return v >= 0x10000 && v < 0x00007FFFFFFFFFFFull && !(v & 7); };
    uint64_t handler = 0, app = 0, arr = 0, list = 0;
    uint32_t cnt = 0, lcnt = 0;
    if (!ped || !bnCopyMem(&handler, ped + 0x28, 8) || !plain(handler) ||
        !bnCopyMem(&app, handler + 0x150, 8) || !plain(app) ||
        !bnCopyMem(&cnt, app + 0x28, 4) || !bnCopyMem(&arr, app + 0x30, 8) ||
        cnt == 0 || cnt > 64 || !plain(arr))
        return false;
    if (!bnCopyMem(&lcnt, app + 0x1C, 4) || lcnt > 64 ||
        !bnCopyMem(&list, app + 0x20, 8) || !plain(list)) {
        lcnt = 0;
        list = 0;
    }

    std::vector<uint64_t> el(size_t(cnt) * 10);
    if (!bnCopyMem(el.data(), arr, el.size() * 8)) return false;

    auto read_node = [](uintptr_t at, uint64_t* o) -> size_t {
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
            if (!plain(model)) continue;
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

static BnMeshPiece* bnPickTargetPiece(std::vector<BnMeshPiece>& pieces) {
    BnMeshPiece* best = nullptr;
    for (BnMeshPiece& p : pieces) {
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

static void bnBuildGarmentPieces(const std::vector<BnMeshCand>& cands, std::vector<BnMeshPiece>& out, bool diag_dump) {
    out.clear();
    std::map<uintptr_t, std::unordered_set<uint32_t>> owners;
    for (const auto& c : cands) owners[c.at].insert(c.el);
    std::map<uint32_t, std::vector<BnMeshCand>> by_el;
    for (const auto& c : cands) by_el[c.el].push_back(c);

    for (auto& [e, list] : by_el) {
        std::map<uint32_t, std::vector<uintptr_t>> by_slot;
        for (const auto& x : list) by_slot[x.slot].push_back(x.at);
        BnMeshPiece P;
        P.el = e;
        P.place = list.empty() ? 0u : list[0].place;
        bool ok = true;
        for (auto& [sl, ats] : by_slot) {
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

            const auto mine_it = g_bnMine.find(L.at);
            if (mine_it != g_bnMine.end() && mine_it->second.cur == L.orig &&
                std::memcmp(mine_it->second.cur_hdr, L.orig_hdr, 0x80) == 0 && mine_it->second.orig.size() == L.n) {
                L.cur = L.orig;
                L.orig = mine_it->second.orig;
                std::memcpy(L.orig_hdr, mine_it->second.orig_hdr, 0x80);
                L.mine = true;
            } else if (mine_it != g_bnMine.end() && mine_it->second.cur != mine_it->second.orig &&
                       mine_it->second.cur == L.orig) {
                ok = false; break;
            }
            if (!L.mine) {
                const auto lost_it = g_bnLost.find(L.at);
                if (lost_it != g_bnLost.end()) {
                    if (lost_it->second == bnHashWords(L.orig)) { ok = false; break; }
                    g_bnLost.erase(lost_it);
                }
            }
            P.lods.push_back(std::move(L));
        }
        if (!ok || P.lods.size() < 2) continue;
        std::sort(P.lods.begin(), P.lods.end(), [](const BnMeshLod& a, const BnMeshLod& b) { return a.n > b.n; });
        for (size_t i = 1; i < P.lods.size(); ++i)
            if (P.lods[i].n == P.lods[i - 1].n) { ok = false; break; }
        if (!ok) continue;

        std::vector<std::array<float, 6>> boxes;
        for (const BnMeshLod& L : P.lods) {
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
                util::log("bn6 mesh piece %u: skipped body/skin place=%08X", P.el, P.place);
            continue;
        }
        if (pr >= 2) {
            P.kind = (pr == 3) ? 4 : 3;
            P.place_rank = pr;
        } else {
            P.kind = bngarment::classify_garment_box(P.lo, P.hi);
            P.place_rank = (P.kind == 3 || P.kind == 4) ? 1 : 0;
        }
        const BnMeshLod& L0 = P.lods[0];
        uint64_t id = 0xCBF29CE484222325ull;
        id = bngarment::fnv1a(id, &L0.n, 4);
        id = bngarment::fnv1a(id, L0.orig_hdr + 0x60, 0x1C);
        P.id = bngarment::fnv1a(id, L0.orig.data(), L0.orig.size() * 8);

        if (diag_dump) {
            uint32_t axis = 1;
            float base[3], step[3];
            std::memcpy(&axis, L0.orig_hdr + 0x6C, 4);
            std::memcpy(base, L0.orig_hdr + 0x60, 12);
            std::memcpy(step, L0.orig_hdr + 0x70, 12);
            double box_lo[3] = {}, box_hi[3] = {};
            if (axis <= 2u) {
                for (int l = 0; l < 3; ++l) {
                    const int a = bngarment::kLaneAxes[axis][l];
                    box_lo[a] = double(base[l]);
                    box_hi[a] = double(base[l]) + double(step[l]) * bngarment::kLaneMax[l];
                }
            }
            util::log("bn6 mesh piece %u: place=%08X rank=%d kind=%d id=%016llX lods=%zu v0=%u axis=%u X[%.3f..%.3f] Y[%.3f..%.3f] Z[%.3f..%.3f] room(+Y %.1fmm, -Z %.1fmm)",
                      P.el, P.place, P.place_rank, P.kind, static_cast<unsigned long long>(P.id), P.lods.size(), L0.n, axis,
                      P.lo[0], P.hi[0], P.lo[1], P.hi[1], P.lo[2], P.hi[2],
                      std::max(0.0, box_hi[1] - double(P.hi[1])) * 1000.0,
                      std::max(0.0, double(P.lo[2]) - box_lo[2]) * 1000.0);
        }
        if (P.kind == 3 || P.kind == 4) out.push_back(std::move(P));
    }
}

static bool g_bnRealGap = false;
static bool g_bnDiaperObjChecked = false;
static bngarment::CustomObjSurface g_bnDiaperCleanSurf;
static bngarment::CustomObjSurface g_bnDiaperMessySurf;

static bool bnReadFileTextKero(const wchar_t* path, std::string& out) {
    out.clear();
    FILE* f = _wfopen(path, L"rb");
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

static void bnLoadDiaperSurfacesKero(bool announce) {
    if (g_bnDiaperObjChecked && !announce) return;
    g_bnDiaperObjChecked = true;
    g_bnDiaperCleanSurf = bngarment::CustomObjSurface{};
    g_bnDiaperMessySurf = bngarment::CustomObjSurface{};

    wchar_t dir[1024];
    if (!bnGetModDataDir(dir)) return;
    wchar_t p_clean[1200], p_messy[1200];
    swprintf(p_clean, 1200, L"%ls\\diaper.obj", dir);
    swprintf(p_messy, 1200, L"%ls\\diaper_messy.obj", dir);

    std::string txt;
    if (bnReadFileTextKero(p_clean, txt))
        bngarment::parse_obj_surface(txt.data(), txt.size(), g_bnDiaperCleanSurf);
    if (bnReadFileTextKero(p_messy, txt))
        bngarment::parse_obj_surface(txt.data(), txt.size(), g_bnDiaperMessySurf);
    if (announce) {
        if (!g_bnDiaperCleanSurf.empty() || !g_bnDiaperMessySurf.empty())
            util::toast("Loaded custom diaper.obj (%zu/%zu tris)!",
                        g_bnDiaperCleanSurf.triCount(), g_bnDiaperMessySurf.triCount());
        else
            util::toast("Reloaded morphs (drop diaper.obj in mods/BathroomNeeds/ to shrinkwrap).");
    }
}

static void bnMeshTick(uintptr_t ped, int who, double now, float amount, float intensity, uint32_t flags, bool diag_dump) {
    // Handle one-shot commands from BathroomNeeds.asi (Equip Sweatpants / White Diaper Base / Export .obj / Reload Morph)
    const uint32_t cseq = g_bnRx.cmdSeq();
    if (cseq && cseq != g_bnLastCmdSeq && ped && who >= 0) {
        g_bnLastCmdSeq = cseq;
        const uint32_t code = g_bnRx.cmdCode();
        if (code == BN_CMD_EQUIP_HERO || code == BN_CMD_EQUIP_DIAPER_BASE) {
            if (!g_bnMine.empty()) bnMeshRestoreAll("equip showcase bottoms");
            bnTintRestore("equip showcase bottoms", ped);
            const bool diaper_base = (code == BN_CMD_EQUIP_DIAPER_BASE);
            const uint32_t item = diaper_base
                ? (who == JASON ? 0xA5EAA271u : 0xB0E525BAu)
                : (who == JASON ? 0xBD4DF054u : 0xF5DB24BEu);
            const char* lbl = diaper_base
                ? (who == JASON ? "White Diaper Base (Swim Shorts)" : "White Diaper Base (Cycle Shorts)")
                : (who == JASON ? "Showcase Sweatpants (Classic Joggers)" : "Showcase Sweatpants (Terry Sweatpants)");
            wardrobe::wearItem(game::me(), item);
            util::log("bn6 equip: equipping %s (%08X) for %s", lbl, item, who == JASON ? "Jason" : "Lucia");
            util::toast("Equipping %s...", lbl);
            g_bnMeshQuietUntil = now + 2.0;
            g_bnMeshNextScan = 0.0;
            return;
        } else if (code == BN_CMD_EXPORT_OBJ) {
            g_bnPendingExport = true;
        } else if (code == BN_CMD_RELOAD_MORPH) {
            g_bnMorphChecked = false;
            g_bnMorphVerts.clear();
            bnLoadDiaperSurfacesKero(true);
            g_bnPendingReload = true;
            util::log("bn6 morph: reload requested");
        }
    }

    const bool gap = g_bnRealGap;
    g_bnRealGap = false;

    if (gap || !ped || who < 0) {
        const bool had_any = !g_bnMine.empty() || g_bnTintActive;
        if (g_bnTintActive) bnTintRestore(gap ? "time gap / reload" : "actor unavailable", ped);
        if (!g_bnMine.empty()) bnMeshRestoreAll(gap ? "time gap / reload" : "actor unavailable");
        if (gap && had_any) g_bnMeshQuietUntil = now + 3.0;
        g_bnMeshPed = ped;
        g_bnMeshWho = who;
        return;
    }
    if (ped != g_bnMeshPed || who != g_bnMeshWho) {
        const bool had_ped = g_bnMeshPed != 0;
        if (g_bnTintActive) bnTintRestore(ped != g_bnMeshPed ? "ped changed" : "actor changed", ped);
        if (!g_bnMine.empty()) bnMeshRestoreAll(ped != g_bnMeshPed ? "ped changed" : "actor changed");
        g_bnRearSign.store(0, std::memory_order_relaxed);
        g_bnMeshPed = ped;
        g_bnMeshWho = who;
        if (had_ped && ped != 0) g_bnMeshQuietUntil = now + 2.0;
        g_bnMeshNextScan = 0.0;
    }
    if (now < g_bnMeshQuietUntil) return;

    const float wet_amount = g_bnRx.wetAmount(who);
    const uint32_t mess_type = g_bnRx.messType();
    const uint32_t wet_type = g_bnRx.wetType();
    const uint32_t mess_stage = g_bnRx.messStage();
    const bool want_mess = amount > 0.f && mess_type != BN_MESS_NONE;
    const bool want_wet = wet_amount > 0.f && wet_type != BN_WET_NONE;
    const bool want_diaper = (flags & BN_FLAG_DIAPER_SHELL) != 0;
    if (!g_bnDiaperObjChecked && (want_diaper || want_mess || want_wet))
        bnLoadDiaperSurfacesKero(false);
    const bool has_diaper_obj = !g_bnDiaperCleanSurf.empty() || !g_bnDiaperMessySurf.empty();
    const bool want = (want_mess || want_wet || want_diaper) && intensity > 0.f && (flags & BN_FLAG_MESH) != 0;
    const bool may_widen = (flags & BN_FLAG_WIDEN_BOX) != 0;
    const bool want_export = g_bnPendingExport;
    const bool force_reapply = g_bnPendingReload;

    // Run pants-only material darkening independently of mesh sculpting (zero global wetness).
    bnTintTick(ped, who, want_mess ? amount : 0.f, mess_type, mess_stage,
               want_wet ? wet_amount : 0.f, wet_type, intensity, flags, diag_dump);

    if (!want && g_bnMine.empty() && !diag_dump && !want_export) {
        g_bnTel.mesh_status = 0;
        g_bnTel.mesh_lods = 0;
        g_bnTel.mesh_verts_moved = 0;
        g_bnTel.mesh_verts_clamped = 0;
        return;
    }

    if (now >= g_bnMeshNextScan || diag_dump || want_export || (want && g_bnPieces.empty())) {
        g_bnMeshNextScan = now + 1.0;
        std::vector<BnMeshCand> cands;
        if (!bnWalkGarmentBlocks(ped, cands)) {
            g_bnTel.mesh_status = want ? -1 : 0;
            return;
        }
        std::vector<BnMeshPiece> scanned;
        bnBuildGarmentPieces(cands, scanned, diag_dump);

        auto same_piece = [](const BnMeshPiece& a, const BnMeshPiece& b) {
            return a.id == b.id && a.lods.size() == b.lods.size() &&
                   std::equal(a.lods.begin(), a.lods.end(), b.lods.begin(),
                              [](const BnMeshLod& x, const BnMeshLod& y) { return x.at == y.at; });
        };

        for (BnMeshPiece& old : g_bnPieces) {
            const bool kept = std::any_of(scanned.begin(), scanned.end(), [&](const BnMeshPiece& p) { return same_piece(p, old); });
            if (!kept && std::any_of(old.lods.begin(), old.lods.end(), [](const BnMeshLod& l) { return l.mine; })) {
                bnRestorePiece(old, "piece unequipped");
            }
        }
        for (BnMeshPiece& p : scanned) {
            auto it = std::find_if(g_bnPieces.begin(), g_bnPieces.end(), [&](const BnMeshPiece& o) { return same_piece(o, p); });
            if (it != g_bnPieces.end()) {
                const uint32_t el = p.el;
                p = std::move(*it);
                p.el = el;
                for (BnMeshLod& l : p.lods) l.el = el;
            }
        }
        g_bnPieces = std::move(scanned);

        for (size_t i = 0; i < g_bnPieces.size();) {
            bool all_ok = true, game_reset = false;
            for (BnMeshLod& L : g_bnPieces[i].lods) {
                if (bnHolds(L, L.mine ? L.cur_hdr : L.orig_hdr, L.mine ? L.cur : L.orig)) continue;
                if (L.mine && bnHolds(L, L.orig_hdr, L.orig)) {
                    L.mine = false;
                    g_bnMine.erase(L.at);
                    game_reset = true;
                    continue;
                }
                all_ok = false;
                break;
            }
            if (!all_ok) {
                bnRestorePiece(g_bnPieces[i], "level changed by game");
                g_bnPieces.erase(g_bnPieces.begin() + std::ptrdiff_t(i));
                g_bnMeshNextScan = 0.0;
                continue;
            }
            if (game_reset) g_bnPieces[i].applied_step = -1;
            ++i;
        }
    }

    BnMeshPiece* target = bnPickTargetPiece(g_bnPieces);

    if (want_export) {
        g_bnPendingExport = false;
        if (target) bnExportPantsObj(*target);
        else util::toast("No pants mesh detected to export yet.");
    }
    g_bnPendingReload = false;

    for (BnMeshPiece& p : g_bnPieces) {
        if (&p != target && std::any_of(p.lods.begin(), p.lods.end(), [](const BnMeshLod& l) { return l.mine; }))
            bnRestorePiece(p, "switched target piece");
    }

    if (!want) {
        if (target && std::any_of(target->lods.begin(), target->lods.end(), [](const BnMeshLod& l) { return l.mine; }))
            bnRestorePiece(*target, "cleaned / preview ended");
        g_bnTel.mesh_status = 0;
        g_bnTel.mesh_lods = 0;
        g_bnTel.mesh_verts_moved = 0;
        g_bnTel.mesh_verts_clamped = 0;
        g_bnTel.mesh_piece_id = target ? target->id : 0;
        return;
    }

    if (!target) {
        g_bnTel.mesh_status = -2;
        g_bnTel.mesh_lods = 0;
        g_bnTel.mesh_verts_moved = 0;
        g_bnTel.mesh_verts_clamped = 0;
        g_bnTel.mesh_piece_id = 0;
        return;
    }

    const int m_step = want_mess ? std::max(1, int(std::lround(double(amount) * double(intensity) * 20.0))) : 0;
    const int w_step = want_wet ? std::max(1, int(std::lround(double(wet_amount) * double(intensity) * 20.0))) : 0;
    const int sig = (m_step & 0xFF) | ((w_step & 0xFF) << 8) |
                    ((int(mess_type) & 3) << 16) | ((int(wet_type) & 3) << 18) |
                    ((int(mess_stage) & 3) << 20) | ((want_diaper ? 1 : 0) << 22) |
                    ((has_diaper_obj ? 1 : 0) << 23);
    if (target->applied_step == sig && target->applied_widen == may_widen && !diag_dump && !force_reapply) {
        const bool morph_match = want_mess && g_bnMorphPieceId == target->id && g_bnMorphType == mess_type &&
                                 g_bnMorphVerts.size() == size_t(target->lods[0].n) * 3;
        g_bnTel.mesh_status = morph_match ? 2 : (has_diaper_obj ? 3 : 1);
        return;
    }

    const bool has_morph = want_mess && bnLoadMorphObj(target->id, mess_type, target->lods[0].n);
    const bngarment::CustomObjSurface* surf_ptr = nullptr;
    if (want_mess && !g_bnDiaperMessySurf.empty()) surf_ptr = &g_bnDiaperMessySurf;
    else if (!g_bnDiaperCleanSurf.empty()) surf_ptr = &g_bnDiaperCleanSurf;
    else if (!g_bnDiaperMessySurf.empty() && want_diaper) surf_ptr = &g_bnDiaperMessySurf;

    const int rear_hint = g_bnRearSign.load(std::memory_order_relaxed);
    uint32_t done = 0, moved0 = 0, clamped0 = 0;
    float max_mm = 0.f;
    bool widened_any = false, used_morph0 = false, used_surf0 = false;
    for (size_t li = 0; li < target->lods.size(); ++li) {
        BnMeshLod& L = target->lods[li];
        std::vector<uint64_t> words;
        uint8_t hdr[0x80];
        bngarment::MeshDeformStats st{};
        const std::vector<double>* morph_ptr = (li == 0 && has_morph) ? &g_bnMorphVerts : nullptr;
        if (!bngarment::build_mesh_words(L.orig_hdr, L.orig,
                                         want_mess ? amount : 0.f, mess_type, mess_stage,
                                         want_wet ? wet_amount : 0.f, wet_type,
                                         intensity, may_widen, words, hdr, st, morph_ptr, rear_hint,
                                         want_diaper, surf_ptr)) {
            if (L.mine) bnPutLod(L, L.orig, L.orig_hdr, "lod zeroed");
            continue;
        }
        if (bnPutLod(L, words, hdr, "pants deform")) {
            ++done;
            if (li == 0) {
                moved0 = st.moved;
                clamped0 = st.clamped;
                max_mm = st.max_disp * 1000.f;
                used_morph0 = st.used_custom_morph;
                used_surf0 = st.used_custom_surface;
            }
            widened_any = widened_any || st.box_widened;
        }
    }
    target->applied_step = done ? sig : -1;
    target->applied_widen = may_widen;
    g_bnTel.mesh_status = done ? (used_morph0 ? 2 : used_surf0 ? 3 : 1) : -3;
    g_bnTel.mesh_lods = done;
    g_bnTel.mesh_verts_moved = moved0;
    g_bnTel.mesh_verts_clamped = clamped0;
    g_bnTel.mesh_piece_id = target->id;

    if (diag_dump || (flags & BN_FLAG_DIAG)) {
        util::log("bn6 mesh: applied piece %016llX (%u/%zu LODs) mtype=%u(st=%u) wtype=%u moved=%u clamped=%u max=%.1fmm widen=%d morph=%d surf=%d",
                  static_cast<unsigned long long>(target->id), done, target->lods.size(),
                  mess_type, mess_stage, wet_type, moved0, clamped0, max_mm, int(widened_any), int(used_morph0), int(used_surf0));
    }
}

// ---- Unified integration helpers called from bodyshape.cpp ----
static uintptr_t g_bnBoundPed = 0;
static int g_bnBoundWho = -1;
static float g_bnBoundAmt = -1.f;
static float g_bnBoundWet = -1.f;
static float g_bnBoundInt = -1.f;
static uint32_t g_bnBoundTypes = 0xFFFFFFFFu;
static uint32_t g_bnBoundFlags = 0xFFFFFFFFu;

static void bnClearLiveBones() {
    g_bnBones.live.store(nullptr, std::memory_order_release);
    g_bnBoundPed = 0;
    g_bnBoundWho = -1;
}

static bool bnWantsBones(int who) {
    return (g_bnRx.amount(who) > 0.f || g_bnRx.wetAmount(who) > 0.f) && (g_bnRx.flags() & BN_FLAG_BONES) != 0;
}
static bool bnHasLiveBones() {
    return g_bnBones.live.load(std::memory_order_acquire) != nullptr;
}
static bool bnWantsAny() {
    return (g_bnRx.cmdSeq() != 0 && g_bnRx.cmdSeq() != g_bnLastCmdSeq) ||
           g_bnPendingExport || g_bnPendingReload ||
           (g_bnRx.frame.who >= 0 &&
            (g_bnRx.frame.amount > 0.f || g_bnRx.frame.wet_amount > 0.f || g_bnRx.diaperShell()) &&
            g_bnRx.frame.intensity > 0.f && (g_bnRx.frame.flags & (BN_FLAG_BONES | BN_FLAG_MESH | BN_FLAG_TINT)) != 0);
}
static bool bnHasAnyApplied() {
    return bnHasLiveBones() || !g_bnMine.empty() || g_bnTintActive;
}
static uint32_t bnPackTypes() {
    return (g_bnRx.messType() & 7u) | ((g_bnRx.wetType() & 7u) << 4) | ((g_bnRx.messStage() & 7u) << 8);
}
static bool bnBonesChanged(uintptr_t ped, int who, bool diag_dump) {
    const float amt = bnWantsBones(who) ? g_bnRx.amount(who) : 0.f;
    const float wet = bnWantsBones(who) ? g_bnRx.wetAmount(who) : 0.f;
    const float inten = g_bnRx.intensity();
    const uint32_t ty = bnPackTypes();
    const uint32_t fl = g_bnRx.flags() & (BN_FLAG_BONES | BN_FLAG_SPRING | BN_FLAG_DIAG);
    return diag_dump || ped != g_bnBoundPed || who != g_bnBoundWho ||
           std::fabs(amt - g_bnBoundAmt) > 1e-3f ||
           std::fabs(wet - g_bnBoundWet) > 1e-3f ||
           std::fabs(inten - g_bnBoundInt) > 1e-3f || ty != g_bnBoundTypes || fl != g_bnBoundFlags;
}
static int g_bnRuntimeFaults = 0;

static void bnBonesSyncInner(uintptr_t ped, int who, bool diag_dump) {
    try {
        const float amt = bnWantsBones(who) ? g_bnRx.amount(who) : 0.f;
        const float wet = bnWantsBones(who) ? g_bnRx.wetAmount(who) : 0.f;
        const float inten = g_bnRx.intensity();
        const uint32_t fl = g_bnRx.flags();
        bnBindBones(ped, amt, g_bnRx.messType(), g_bnRx.messStage(), wet, g_bnRx.wetType(), inten, fl, diag_dump);
        if (!bnWantsBones(who) || bnHasLiveBones()) {
            g_bnBoundPed = ped;
            g_bnBoundWho = who;
            g_bnBoundAmt = amt;
            g_bnBoundWet = wet;
            g_bnBoundInt = inten;
            g_bnBoundTypes = bnPackTypes();
            g_bnBoundFlags = fl & (BN_FLAG_BONES | BN_FLAG_SPRING | BN_FLAG_DIAG);
        } else {
            g_bnBoundPed = 0;
        }
    } catch (...) {
        g_bnTel.bone_status = -1;
    }
}

static void bnBonesSync(uintptr_t ped, int who, bool diag_dump) {
    if (g_bnRuntimeFaults >= 5) return;
    __try {
        bnBonesSyncInner(ped, who, diag_dump);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        bnClearLiveBones();
        g_bnTel.bone_status = -1;
        ++g_bnRuntimeFaults;
        util::log("bn6 guard: caught SEH fault in bnBonesSync (count=%d) — Kerosene menu kept alive", g_bnRuntimeFaults);
    }
}

static void bnMeshTickInner(uintptr_t ped, int who, double now, float amount, float intensity, uint32_t flags, bool diag_dump) {
    try {
        bnMeshTick(ped, who, now, amount, intensity, flags, diag_dump);
    } catch (...) {
        g_bnTel.mesh_status = -1;
    }
}

static void bnMeshTickSafe(uintptr_t ped, int who, double now, float amount, float intensity, uint32_t flags, bool diag_dump) {
    if (g_bnRuntimeFaults >= 5) return;
    __try {
        bnMeshTickInner(ped, who, now, amount, intensity, flags, diag_dump);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_bnTel.mesh_status = -1;
        ++g_bnRuntimeFaults;
        util::log("bn6 guard: caught SEH fault in bnMeshTick (count=%d) — Kerosene menu kept alive", g_bnRuntimeFaults);
    }
}

static void bnPollIpc(double now) {
    if (g_bnLastFrameNow > 0.0 && (now - g_bnLastFrameNow > 1.5)) g_bnRealGap = true;
    g_bnLastFrameNow = now;
    __try {
        BNFrame packet{};
        packet.who = -1;
        const int sig = bn_read(&packet, &g_bnTel, 650);
        g_bnRx.accept(sig, packet, GetTickCount64());
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Keep Kerosene uiMain menu fiber alive even if IPC mapping fails.
    }
}
static bool bnConsumeDiag() {
    const uint32_t seq = g_bnRx.diagSeq();
    if (seq && seq != g_bnLastDiagSeq) {
        g_bnLastDiagSeq = seq;
        return true;
    }
    return false;
}
static void bnGarmentOffInner(bool close_ipc) {
    try {
        bnClearLiveBones();
        if (g_bnTintActive)
            bnTintRestore("off / unload", uintptr_t(metaped::pedObject(game::me())));
        bnMeshRestoreAll("off / unload");
        g_bnTintOwned.clear();
        g_bnLost.clear();
        g_bnMorphChecked = false;
        g_bnMorphVerts.clear();
        g_bnDiaperObjChecked = false;
        g_bnDiaperCleanSurf = bngarment::CustomObjSurface{};
        g_bnDiaperMessySurf = bngarment::CustomObjSurface{};
        g_bnMeshQuietUntil = 0.0;
        g_bnMeshNextScan = 0.0;
        g_bnMeshPed = 0;
        g_bnMeshWho = -1;
        g_bnLastFrameNow = 0.0;
        g_bnRealGap = false;
        g_bnPendingExport = false;
        g_bnPendingReload = false;
        g_bnRearSign.store(0, std::memory_order_relaxed);
        g_bnRx = bngarment::Receiver{};
        g_bnTel = BNTelemetry{};
        g_bnBoundAmt = -1.f;
        g_bnBoundWet = -1.f;
        g_bnBoundInt = -1.f;
        g_bnBoundTypes = 0xFFFFFFFFu;
        g_bnBoundFlags = 0xFFFFFFFFu;
        g_bnRuntimeFaults = 0;
        if (close_ipc) bn_close();
    } catch (...) {
    }
}
static void bnGarmentOff(bool close_ipc) {
    __try {
        bnGarmentOffInner(close_ipc);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        bnClearLiveBones();
    }
}
static void bnShutdownUnloadInner() {
    try {
        bnClearLiveBones();
        if (g_bnTintActive && g_bnTintApplied.route == BN_TINT_BARE) {
            bnTintRestore("unload", g_bnTintApplied.ped, true);
        }
        for (BnMeshPiece& P : g_bnPieces) {
            for (BnMeshLod& L : P.lods) {
                if (L.mine) {
                    const bool hdr_changed = std::memcmp(L.orig_hdr, L.cur_hdr, 0x80) != 0;
                    if (bnHolds(L, L.cur_hdr, L.cur)) {
                        bnWriteMem(L.at + 0x80, L.orig.data(), size_t(L.n) * 8);
                        if (hdr_changed) {
                            bnWriteMem(L.at + 0x60, L.orig_hdr + 0x60, 12);
                            bnWriteMem(L.at + 0x70, L.orig_hdr + 0x70, 12);
                        }
                    }
                    L.mine = false;
                }
            }
        }
        g_bnPieces.clear();
        g_bnMine.clear();
        bn_close();
    } catch (...) {
    }
}
static void bnShutdownUnload() {
    __try {
        bnShutdownUnloadInner();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

#endif // _WIN32 && _MSC_VER
