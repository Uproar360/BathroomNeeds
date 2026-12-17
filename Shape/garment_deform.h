#pragma once
/* Pure platform-independent 0.6.0 garment-only deformation & pants-only tint math:
   1. Omogatari-inspired localized pants mesh sculpting for GTA VI 1.0.2.1 0x4042 clothing blocks:
      - Cleanly anchored waistband & upper hip seam (preserves natural anatomy)
      - Low-slung rounded pouch droop below the glutes + radiating hip-to-pouch tension folds
      - Distinct Messing types (HEAVY / BULKY / LOOSE) x 3 progressive stages (1..3)
      - Distinct Wetting types (LEAK / FULL / DRENCH) with front/under-crotch droop & thigh cling
      - Optional exact Blender-sculpted .obj vertex morph blending for a dedicated pants piece
   2. Localized lower-rear/crotch gm_l01_* garment bone weights, self-calibrating pelvis basis,
      and type-tuned weighted damped-spring motion during animations.
   3. Pants-only RGB material darkening math (for 0x4d36f0 tiletint — never touches shirt, hair, or skin).
   4. Zero global ped wetness, zero ReShade, zero body-fat/anatomy enlargement. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "visual_link.h"

namespace bngarment {

// ============================================================================
//  IPC Receiver (with expiry, actor guard, and one-shot commands)
// ============================================================================
struct Receiver {
    BNFrame frame{};
    uint64_t at = 0;

    void accept(int result, const BNFrame& incoming, uint64_t now_ms) {
        if (result > 0) {
            frame = incoming;
            at = now_ms;
        } else if (result == 0 || (at && now_ms - at > 250)) {
            frame = BNFrame{};
            frame.who = -1;
            at = 0;
        }
    }

    float amount(int actor) const { return bn_effective_amount(&frame, actor); }
    float wetAmount(int actor) const { return bn_effective_wet(&frame, actor); }
    float intensity() const { return bn_effective_intensity(&frame); }
    uint32_t messType() const { return frame.mess_type <= uint32_t(BN_MESS_LOOSE) ? frame.mess_type : uint32_t(BN_MESS_BULKY); }
    uint32_t wetType() const { return frame.wet_type <= uint32_t(BN_WET_DRENCH) ? frame.wet_type : uint32_t(BN_WET_FULL); }
    uint32_t messStage() const { return frame.mess_stage >= 3u ? 3u : frame.mess_stage == 2u ? 2u : 1u; }
    uint32_t flags() const { return frame.flags; }
    uint32_t diagSeq() const { return frame.diag_seq; }
    uint32_t cmdSeq() const { return frame.cmd_seq; }
    uint32_t cmdCode() const { return frame.cmd_code; }
    bool diaperShell() const { return (frame.flags & BN_FLAG_DIAPER_SHELL) != 0 && (frame.flags & BN_FLAG_MESH) != 0; }
    float actionPose(int actor) const {
        if (actor < 0 || actor > 1 || actor != frame.who) return 0.f;
        return frame.action_pose > 0.f ? bn_clampf(frame.action_pose, 0.f, 1.f) : 0.f;
    }
    uint32_t actionKind() const { return frame.action_kind <= uint32_t(BN_ACT_MESS) ? frame.action_kind : 0u; }
    float actionPulse() const { return bn_clampf(frame.action_pulse, -1.f, 1.f); }
    bool active(int actor) const {
        return amount(actor) > 0.f || wetAmount(actor) > 0.f ||
               (actor >= 0 && actor == frame.who && diaperShell()) ||
               actionPose(actor) > 0.f;
    }
};

// ============================================================================
//  Part 1: GTA VI 0x4042 Quantized Garment Mesh Vertex Encoding & Sculpting
// ============================================================================
struct QuantBlock {
    uint32_t count = 0;
    uint32_t axis = 1;       // 0:[Z,Y,X], 1:[Z,X,Y] (typical clothing), 2:[X,Y,Z]
    float origin[3] = {};    // +0x60
    float step[3] = {};      // +0x70
};

inline constexpr int kLaneAxes[3][3] = {
    {2, 1, 0},
    {2, 0, 1},
    {0, 1, 2},
};

inline constexpr double kLaneMax[3] = {16777215.0, 16777215.0, 65535.0};

inline void unpack_lanes(uint64_t word, uint32_t& a, uint32_t& b, uint32_t& c) {
    const uint32_t lo = static_cast<uint32_t>(word & 0xFFFFFFFFull);
    const uint32_t hi = static_cast<uint32_t>(word >> 32);
    a = lo >> 8;
    b = ((hi & 0xFFFFu) << 8) | (lo & 0xFFu);
    c = hi >> 16;
}

inline uint64_t pack_lanes(uint32_t a, uint32_t b, uint32_t c) {
    const uint32_t lo = ((a & 0xFFFFFFu) << 8) | (b & 0xFFu);
    const uint32_t hi = ((b >> 8) & 0xFFFFu) | ((c & 0xFFFFu) << 16);
    return static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
}

inline bool parse_header(const uint8_t hdr[0x80], QuantBlock& out) {
    uint32_t magic = 0, sentinel = 0, axis = 0;
    float w7c = 0.f;
    std::memcpy(&magic, hdr + 0x00, 4);
    std::memcpy(&sentinel, hdr + 0x5C, 4);
    std::memcpy(&axis, hdr + 0x6C, 4);
    std::memcpy(&w7c, hdr + 0x7C, 4);
    if (magic != 0x4042u || sentinel != 0x200u || axis > 2u || w7c != 4.0f) return false;

    uint32_t min_off = 0xFFFFFFFFu;
    for (int s = 1; s < 23; ++s) {
        uint32_t v = 0;
        std::memcpy(&v, hdr + s * 4, 4);
        const uint32_t off = (v >> 8) * 2u;
        if (v && off > 0x80u && off < min_off) min_off = off;
    }
    if (min_off == 0xFFFFFFFFu || min_off <= 0x80u) return false;
    const uint32_t n = (min_off - 0x80u) / 8u;
    if (n < 64u || n >= 200000u) return false;

    float base[3], step[3];
    std::memcpy(base, hdr + 0x60, 12);
    std::memcpy(step, hdr + 0x70, 12);
    for (int k = 0; k < 3; ++k) {
        if (!std::isfinite(base[k]) || !std::isfinite(step[k]) || !(step[k] > 0.f) ||
            std::fabs(base[k]) > 5.f || step[k] > 1e-3f)
            return false;
    }
    out.count = n;
    out.axis = axis;
    std::memcpy(out.origin, base, 12);
    std::memcpy(out.step, step, 12);
    return true;
}

inline void decode_vertex(const uint8_t hdr[0x80], uint64_t word, double xyz[3]) {
    uint32_t axis = 1;
    float base[3], step[3];
    std::memcpy(&axis, hdr + 0x6C, 4);
    std::memcpy(base, hdr + 0x60, 12);
    std::memcpy(step, hdr + 0x70, 12);
    if (axis > 2u) axis = 1u;
    uint32_t q[3];
    unpack_lanes(word, q[0], q[1], q[2]);
    for (int l = 0; l < 3; ++l) {
        xyz[kLaneAxes[axis][l]] = double(base[l]) + double(step[l]) * double(q[l]);
    }
}

inline uint64_t encode_vertex(const uint8_t hdr[0x80], const double xyz[3], uint32_t& clamped) {
    uint32_t axis = 1;
    float base[3], step[3];
    std::memcpy(&axis, hdr + 0x6C, 4);
    std::memcpy(base, hdr + 0x60, 12);
    std::memcpy(step, hdr + 0x70, 12);
    if (axis > 2u) axis = 1u;
    uint32_t q[3];
    for (int l = 0; l < 3; ++l) {
        const double v = xyz[kLaneAxes[axis][l]];
        double t = step[l] > 0.f ? std::round((v - double(base[l])) / double(step[l])) : 0.0;
        if (t < 0.0 || t > kLaneMax[l]) {
            ++clamped;
            t = t < 0.0 ? 0.0 : kLaneMax[l];
        }
        q[l] = static_cast<uint32_t>(t);
    }
    return pack_lanes(q[0], q[1], q[2]);
}

inline uint64_t fnv1a(uint64_t h, const void* data, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

// Exact MetaPed place category classifier (verified 1.0.2.1 hashes from Kerosene metaped.cpp):
//   -1 = body/skin mesh (basebottoms/bodylowers/basetops/fullbody) — NEVER deform!
//    4 = outer lower garment (pants, shorts, skirts, cycling, swimsuit)
//    3 = full-body dress / jumpsuit
//    2 = underwear fallback (undies)
//    0 = other / unknown (caller falls back to classify_garment_box)
inline int classify_metaped_place(uint32_t place) {
    switch (place) {
    case 0x34596CE1u: case 0xB094E700u: case 0x05DCC7A8u: // basetops / alt / proxy
    case 0x4E347DC1u: case 0x6EDE472Eu: case 0x121D2B2Bu: // basebottoms / alt / proxy
    case 0x3817131Du: case 0xCFDFF07Du: case 0x71D870ADu: // bodyuppers / alt / proxy
    case 0x44925BFDu: case 0x4B894C48u: case 0xA684DF51u: // bodylowers / alt / proxy
    case 0xAC82AD6Bu: case 0x20AAFA4Du: case 0x5E03C64Bu: // fullbody / alt / proxy
    case 0x378AD10Cu: case 0xC43CD230u: case 0x61326BC9u: // heads / alt / proxy
        return -1;
    case 0x1D4C528Au: case 0xC9A23663u: case 0xAED56539u: // pants / alt / proxy
    case 0x917311A8u: case 0x49C12CE0u: case 0xF5D208E9u: // shorts / alt / proxy
    case 0xA0E3AB7Fu: case 0xDAB87ACEu: case 0xFC364CF7u: // skirts / alt / proxy
    case 0xF6D4976Du:                                     // cycling
    case 0x1FA32872u: case 0x12E116B2u: case 0xDBF778A1u: // swimsuit / alt / proxy
        return 4;
    case 0xE067789Fu: case 0xF6DA9DB6u: case 0x98647411u: // dress / alt / proxy
        return 3;
    case 0x768BC00Au: case 0x3E3E663Eu: case 0xC78A7E1Bu: // undies / alt / proxy
        return 2;
    default:
        return 0;
    }
}

inline int classify_garment_box(const float lo[3], const float hi[3]) {
    if (lo[2] < -1.25f || hi[2] > 1.05f || std::fabs(lo[0]) > 1.0f || std::fabs(hi[0]) > 1.0f ||
        std::fabs(lo[1]) > 0.65f || std::fabs(hi[1]) > 0.65f)
        return 0;
    const float wx = hi[0] - lo[0];
    if (wx > 0.05f && std::fabs(lo[0] + hi[0]) / wx > 0.35f) return 0;
    const float top = hi[2], bot = lo[2];
    if (top - bot < 0.14f || bot > 0.45f || top < -0.55f) return 0;
    const bool upper = top > 0.34f;
    const bool lower = bot < -0.10f && top > -0.18f;
    if (upper && bot < -0.20f) return 4;
    if (!upper && lower) return 3;
    return 0;
}

inline double smoothstep(double e0, double e1, double x) {
    if (e1 == e0) return x >= e1 ? 1.0 : 0.0;
    double t = (x - e0) / (e1 - e0);
    t = t < 0.0 ? 0.0 : t > 1.0 ? 1.0 : t;
    return t * t * (3.0 - 2.0 * t);
}

struct MeshDeformStats {
    uint32_t moved = 0;
    uint32_t clamped = 0;
    float max_disp = 0.f;
    bool box_widened = false;
    bool used_custom_morph = false;
    bool used_custom_surface = false;
};

struct SculptProfile {
    double sag_z;         // peak downward pouch drop (-Z, metres)
    double pouch_r;       // low-slung pouch extension BELOW glutes (+rear, metres)
    double bridge_crown;  // extra center-midline crown over buttcrack so cleft vanishes completely
    double fold_amp;      // radiating hip-to-pouch diagonal tension folds (metres)
    double gather_x;      // upper-side hip fabric pulling inward toward heavy drop (metres)
    double z_bot;         // lower Z boundary of pouch region
    double z_peak;        // Z center of mass peak (kept BELOW anatomical glute peak)
    double width_spread;  // lateral lobe spread multiplier
    double asym_shift;    // subtle organic lateral asymmetry (metres)
};

inline SculptProfile profile_for_mess(uint32_t mess_type, uint32_t mess_stage) {
    SculptProfile pr{};
    switch (mess_type) {
    case BN_MESS_HEAVY: // Heavy low-slung seat drop — cheeks completely bridged, deep crotch sag
        pr = {0.112, 0.050, 0.032, 0.017, 0.022, -0.41, -0.26, 0.94, 0.012};
        break;
    case BN_MESS_LOOSE: // Low, wide pooling sag sinking deep between upper-rear & inner thighs
        pr = {0.108, 0.046, 0.028, 0.015, 0.016, -0.47, -0.29, 1.14, -0.010};
        break;
    case BN_MESS_BULKY: // Full unified loaded sack — erases all cheek contours into one broad full rear
    default:
        pr = {0.102, 0.072, 0.038, 0.019, 0.019, -0.42, -0.24, 1.08, 0.015};
        break;
    }
    const double stage_mul = mess_stage >= 3u ? 1.48 : mess_stage == 2u ? 1.25 : 1.0;
    pr.sag_z *= stage_mul;
    pr.pouch_r *= stage_mul;
    pr.bridge_crown *= (1.0 + 0.58 * (stage_mul - 1.0));
    pr.fold_amp *= (1.0 + 0.65 * (stage_mul - 1.0));
    pr.gather_x *= (1.0 + 0.55 * (stage_mul - 1.0));
    return pr;
}

// Detect which Y sign (+1 or -1) is the BACK of the pants by measuring the gluteal cleft concavity
// (on real pants, the back has a deep center valley between two cheeks; the front fly is convex/flat).
inline double detect_rear_sign(const std::vector<double>& P, double y_mid, double half_width, int rear_hint) {
    if (rear_hint > 0) return 1.0;
    if (rear_hint < 0) return -1.0;
    const size_t n = P.size() / 3;
    double pos_cheek = 0.0, pos_mid_sum = 0.0;
    double neg_cheek = 0.0, neg_mid_sum = 0.0;
    int pos_mid_n = 0, neg_mid_n = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = P[3 * i + 0], y = P[3 * i + 1], z = P[3 * i + 2];
        if (z < -0.24 || z > -0.02) continue;
        const double ax = std::fabs(x) / half_width;
        const double dy = y - y_mid;
        if (dy > 0.01) {
            if (ax >= 0.22 && ax <= 0.72) pos_cheek = std::max(pos_cheek, dy);
            if (ax <= 0.14) { pos_mid_sum += dy; ++pos_mid_n; }
        } else if (dy < -0.01) {
            const double ady = -dy;
            if (ax >= 0.22 && ax <= 0.72) neg_cheek = std::max(neg_cheek, ady);
            if (ax <= 0.14) { neg_mid_sum += ady; ++neg_mid_n; }
        }
    }
    const double pos_cleft = pos_mid_n ? (pos_cheek - pos_mid_sum / double(pos_mid_n)) : 0.0;
    const double neg_cleft = neg_mid_n ? (neg_cheek - neg_mid_sum / double(neg_mid_n)) : 0.0;
    if (neg_cleft > pos_cleft + 0.006) return -1.0;
    if (pos_cleft > neg_cleft + 0.006) return 1.0;
    return neg_cheek > pos_cheek + 0.015 ? -1.0 : 1.0;
}

// ============================================================================
//  Universal Arbitrary-Topology Custom Diaper .OBJ Surface Shrinkwrap
//  Loads ANY triangle/quad .obj (diaper.obj / diaper_messy.obj) regardless of
//  vertex count, aligns it to the worn garment's pelvis/crotch frame, and wraps
//  the live 0x4042 garment vertices smoothly onto the imported 3D surface while
//  keeping 100% valid GTA VI skinning weights, UVs, and GPU index buffers.
// ============================================================================
struct CustomObjSurface {
    std::vector<double> verts;   // flat x,y,z
    std::vector<uint32_t> tris;  // flat i0,i1,i2
    double lo[3] = {};
    double hi[3] = {};

    bool empty() const { return verts.size() < 12 || tris.size() < 12; }
    size_t vertCount() const { return verts.size() / 3; }
    size_t triCount() const { return tris.size() / 3; }
};

inline bool parse_obj_surface(const char* text, size_t len, CustomObjSurface& out) {
    out = CustomObjSurface{};
    if (!text || !len) return false;
    std::vector<double> verts;
    std::vector<uint32_t> tris;
    verts.reserve(2048 * 3);
    tris.reserve(4096 * 3);

    double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
    size_t pos = 0;
    while (pos < len) {
        size_t nl = pos;
        while (nl < len && text[nl] != '\n' && text[nl] != '\r') ++nl;
        const char* line = text + pos;
        const size_t ll = nl - pos;
        pos = nl;
        while (pos < len && (text[pos] == '\n' || text[pos] == '\r')) ++pos;
        if (ll < 4) continue;

        if (line[0] == 'v' && (line[1] == ' ' || line[1] == '\t')) {
            char buf[256];
            const size_t cp = std::min(ll, sizeof(buf) - 1);
            std::memcpy(buf, line, cp);
            buf[cp] = 0;
            double x = 0, y = 0, z = 0;
            if (std::sscanf(buf + 2, "%lf %lf %lf", &x, &y, &z) == 3 && std::isfinite(x + y + z)) {
                if (std::fabs(x) > 1000.0 || std::fabs(y) > 1000.0 || std::fabs(z) > 1000.0) continue;
                verts.push_back(x); verts.push_back(y); verts.push_back(z);
                lo[0] = std::min(lo[0], x); hi[0] = std::max(hi[0], x);
                lo[1] = std::min(lo[1], y); hi[1] = std::max(hi[1], y);
                lo[2] = std::min(lo[2], z); hi[2] = std::max(hi[2], z);
                if (verts.size() >= 65535u * 3u) break;
            }
        } else if (line[0] == 'f' && (line[1] == ' ' || line[1] == '\t')) {
            const int nv = int(verts.size() / 3);
            if (nv < 3) continue;
            uint32_t poly[16];
            int pc = 0;
            size_t i = 2;
            while (i < ll && pc < 16) {
                while (i < ll && (line[i] == ' ' || line[i] == '\t')) ++i;
                if (i >= ll) break;
                int sign = 1;
                if (line[i] == '-') { sign = -1; ++i; }
                int val = 0;
                bool any = false;
                while (i < ll && line[i] >= '0' && line[i] <= '9') {
                    val = val * 10 + (line[i] - '0');
                    any = true;
                    ++i;
                }
                while (i < ll && line[i] != ' ' && line[i] != '\t') ++i;
                if (!any || val == 0) continue;
                const int idx = sign > 0 ? (val - 1) : (nv + sign * val);
                if (idx >= 0 && idx < nv) poly[pc++] = uint32_t(idx);
            }
            for (int k = 1; k + 1 < pc; ++k) {
                tris.push_back(poly[0]);
                tris.push_back(poly[k]);
                tris.push_back(poly[k + 1]);
            }
        }
    }
    if (verts.size() < 12 || tris.size() < 12) return false;
    if (!(hi[0] > lo[0] + 1e-5) || !(hi[1] > lo[1] + 1e-5) || !(hi[2] > lo[2] + 1e-5)) return false;
    out.verts = std::move(verts);
    out.tris = std::move(tris);
    for (int k = 0; k < 3; ++k) { out.lo[k] = lo[k]; out.hi[k] = hi[k]; }
    return true;
}

inline bool ray_tri_hit(const double o[3], const double d[3],
                        const double v0[3], const double v1[3], const double v2[3],
                        double& t_out) {
    const double e1[3] = {v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2]};
    const double e2[3] = {v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2]};
    const double h[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
    const double a = e1[0] * h[0] + e1[1] * h[1] + e1[2] * h[2];
    if (std::fabs(a) < 1e-9) return false;
    const double f = 1.0 / a;
    const double s[3] = {o[0] - v0[0], o[1] - v0[1], o[2] - v0[2]};
    const double u = f * (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]);
    if (u < -1e-4 || u > 1.0 + 1e-4) return false;
    const double q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
    const double v = f * (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]);
    if (v < -1e-4 || u + v > 1.0 + 2e-4) return false;
    const double t = f * (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]);
    if (t <= 1e-4) return false;
    t_out = t;
    return true;
}

inline bool project_custom_obj_onto_garment(const std::vector<double>& P,
                                            const CustomObjSurface& surf,
                                            float weight, int rear_hint,
                                            std::vector<double>& Q,
                                            MeshDeformStats& stats) {
    const size_t n = P.size() / 3;
    Q = P;
    stats = MeshDeformStats{};
    const double w = std::clamp(double(weight), 0.0, 1.5);
    if (n < 32 || surf.empty() || w <= 1e-4) return false;

    double y_min = 1e9, y_max = -1e9, x_abs_max = 0.0, z_top = -1e9;
    int seat_count = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = P[3 * i + 0], y = P[3 * i + 1], z = P[3 * i + 2];
        if (z >= -0.28 && z <= 0.06) {
            y_min = std::min(y_min, y);
            y_max = std::max(y_max, y);
            x_abs_max = std::max(x_abs_max, std::fabs(x));
            z_top = std::max(z_top, z);
            ++seat_count;
        }
    }
    if (seat_count < 16 || !(y_max > y_min + 0.05) || !(x_abs_max > 0.08)) return false;

    const double y_mid = 0.5 * (y_min + y_max);
    const double y_half = std::max(0.06, 0.5 * (y_max - y_min));
    const double half_width = std::clamp(x_abs_max, 0.14, 0.28);
    const double rear_sign = detect_rear_sign(P, y_mid, half_width, rear_hint);
    const double z_waist = std::clamp(z_top, -0.02, 0.06);
    const double z_shell_bot = z_waist - 0.36;

    // Align imported .obj into the worn garment's pelvis/crotch coordinate frame
    const double sx_src = std::max(1e-5, surf.hi[0] - surf.lo[0]);
    const double sy_src = std::max(1e-5, surf.hi[1] - surf.lo[1]);
    const double sz_src = std::max(1e-5, surf.hi[2] - surf.lo[2]);
    const double cx_src = 0.5 * (surf.lo[0] + surf.hi[0]);
    const double cy_src = 0.5 * (surf.lo[1] + surf.hi[1]);
    const double cz_src = surf.hi[2];

    // Preserve aspect ratio gently while matching waist width & padded shell depth
    const double target_w = half_width * 2.16;
    const double target_d = std::max(y_half * 2.38, target_w * std::clamp(sy_src / sx_src, 0.62, 1.05));
    const double target_h = std::clamp(target_w * (sz_src / sx_src), 0.28, 0.42);
    const double scale_x = target_w / sx_src;
    const double scale_y = (target_d / sy_src) * rear_sign;
    const double scale_z = target_h / sz_src;

    const size_t nv = surf.vertCount();
    const size_t nt = surf.triCount();
    std::vector<double> av(nv * 3);
    for (size_t i = 0; i < nv; ++i) {
        av[3 * i + 0] = (surf.verts[3 * i + 0] - cx_src) * scale_x;
        av[3 * i + 1] = y_mid + (surf.verts[3 * i + 1] - cy_src) * scale_y;
        av[3 * i + 2] = z_waist + (surf.verts[3 * i + 2] - cz_src) * scale_z;
    }

    // Precompute per-triangle Z bounds for fast band filtering
    struct TriBox { uint32_t i0, i1, i2; double z0, z1; };
    std::vector<TriBox> tboxes;
    tboxes.reserve(nt);
    for (size_t t = 0; t < nt; ++t) {
        const uint32_t i0 = surf.tris[3 * t + 0];
        const uint32_t i1 = surf.tris[3 * t + 1];
        const uint32_t i2 = surf.tris[3 * t + 2];
        const double za = av[3 * i0 + 2], zb = av[3 * i1 + 2], zc = av[3 * i2 + 2];
        tboxes.push_back({i0, i1, i2, std::min({za, zb, zc}), std::max({za, zb, zc})});
    }

    const double z_center = z_waist - target_h * 0.44;
    const double z_low_gate = std::min(z_shell_bot, z_waist - target_h) - 0.04;

    for (size_t i = 0; i < n; ++i) {
        const double x = P[3 * i + 0];
        const double y = P[3 * i + 1];
        const double z = P[3 * i + 2];
        if (z > z_waist + 0.02 || z < z_low_gate) continue;

        const double waist_fade = 1.0 - smoothstep(z_waist - 0.045, z_waist + 0.01, z);
        const double leg_fade = smoothstep(z_low_gate, z_low_gate + 0.09, z);
        const double env = std::min(1.0, w) * waist_fade * leg_fade;
        if (env <= 1e-4) continue;

        // Cast outward radial ray from internal pelvis axis through garment vertex
        const double oz = std::clamp(z, z_waist - target_h * 0.72, z_waist - target_h * 0.22);
        const double orig[3] = {0.0, y_mid, 0.55 * oz + 0.45 * z_center};
        double dir[3] = {x - orig[0], y - orig[1], z - orig[2]};
        const double r0 = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
        if (r0 < 1e-4) continue;
        dir[0] /= r0; dir[1] /= r0; dir[2] /= r0;

        double best_t = -1.0;
        const double ray_z_lo = std::min(orig[2], orig[2] + dir[2] * 0.45) - 0.02;
        const double ray_z_hi = std::max(orig[2], orig[2] + dir[2] * 0.45) + 0.02;

        for (const TriBox& tb : tboxes) {
            if (tb.z1 < ray_z_lo || tb.z0 > ray_z_hi) continue;
            double t = 0.0;
            if (ray_tri_hit(orig, dir, &av[3 * tb.i0], &av[3 * tb.i1], &av[3 * tb.i2], t)) {
                if (t > best_t) best_t = t;
            }
        }
        if (best_t <= r0 + 1e-4) continue; // never pull inward past skin

        // Cap extreme outlier spikes to keep cloth smooth and tear-free
        const double delta_r = std::min(0.18, (best_t - r0) * std::min(1.35, w));
        const double dx = dir[0] * delta_r * env;
        const double dy = dir[1] * delta_r * env;
        const double dz = dir[2] * delta_r * env;
        const double disp = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(disp) || disp <= 1e-6) continue;

        Q[3 * i + 0] = x + dx;
        Q[3 * i + 1] = y + dy;
        Q[3 * i + 2] = z + dz;
        ++stats.moved;
        if (float(disp) > stats.max_disp) stats.max_disp = float(disp);
    }

    stats.used_custom_surface = stats.moved > 0;
    return stats.used_custom_surface;
}

// 2-Pass Cheek-Hiding Envelope Bridge + Optional Padded Diaper Shell for GTA VI 0x4042 pants meshes:
//   Pass 1: Scans the pants' own vertical cheek profile (glute peak & under-butt crease).
//   Pass 2: Bridges completely across the vertical buttcrack AND hangs a smooth unified curtain
//           straight down past the under-butt crease into a low-slung full pouch — hiding both
//           buttcheeks while holding the upper cheek crests & waistband flat (zero skin clipping!).
inline void sculpt_pants_vertices(const std::vector<double>& P,
                                  float mess_amount, uint32_t mess_type, uint32_t mess_stage,
                                  float wet_amount, uint32_t wet_type,
                                  float intensity,
                                  std::vector<double>& Q, MeshDeformStats& stats,
                                  int rear_hint = 0, bool diaper_shell = false) {
    const size_t n = P.size() / 3;
    Q = P;
    stats = MeshDeformStats{};
    const double inten = std::clamp(double(intensity), 0.0, 2.0);
    const double m_scale = std::clamp(double(mess_amount), 0.0, 1.0) * inten;
    const double w_scale = std::clamp(double(wet_amount), 0.0, 1.0) * inten;
    if (n < 32 || (m_scale <= 1e-4 && w_scale <= 1e-4 && !diaper_shell)) return;

    double y_min = 1e9, y_max = -1e9, x_abs_max = 0.0;
    int seat_count = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = P[3 * i + 0], y = P[3 * i + 1], z = P[3 * i + 2];
        if (z >= -0.28 && z <= 0.04) {
            y_min = std::min(y_min, y);
            y_max = std::max(y_max, y);
            x_abs_max = std::max(x_abs_max, std::fabs(x));
            ++seat_count;
        }
    }
    if (seat_count < 16 || !(y_max > y_min + 0.05) || !(x_abs_max > 0.08)) return;

    const double y_mid = 0.5 * (y_min + y_max);
    const double y_half = std::max(0.06, 0.5 * (y_max - y_min));
    const double half_width = std::clamp(x_abs_max, 0.14, 0.28);
    const double rear_sign = detect_rear_sign(P, y_mid, half_width, rear_hint);

    const bool do_mess = m_scale > 1e-4 && mess_type != BN_MESS_NONE;
    const bool do_wet = w_scale > 1e-4 && wet_type != BN_WET_NONE;
    const SculptProfile mp = profile_for_mess(mess_type, mess_stage);

    // ---- Pass 1: Measure actual cheek crest & slice-by-slice rear profile ----
    constexpr int kSlices = 24;
    constexpr double kSliceLo = -0.46, kSliceHi = 0.02;
    double slice_cheek[kSlices] = {};
    double glute_peak_r = y_half * 0.85;
    double z_glute_peak = -0.11;
    if (do_mess || diaper_shell) {
        for (size_t i = 0; i < n; ++i) {
            const double x = P[3 * i + 0], y = P[3 * i + 1], z = P[3 * i + 2];
            if (z < kSliceLo || z > kSliceHi) continue;
            const double r = (y - y_mid) * rear_sign;
            if (r <= 0.0) continue;
            const double ax = std::fabs(x) / half_width;
            if (ax > 0.86) continue;
            int bin = int((z - kSliceLo) / (kSliceHi - kSliceLo) * double(kSlices));
            bin = std::clamp(bin, 0, kSlices - 1);
            if (r > slice_cheek[bin]) slice_cheek[bin] = r;
            if (z >= -0.22 && z <= -0.02 && r > glute_peak_r) {
                glute_peak_r = r;
                z_glute_peak = z;
            }
        }
        for (int k = 1; k < kSlices; ++k)
            if (slice_cheek[k] <= 0.0) slice_cheek[k] = slice_cheek[k - 1];
        for (int k = kSlices - 2; k >= 0; --k)
            if (slice_cheek[k] <= 0.0) slice_cheek[k] = slice_cheek[k + 1];
    }

    auto sample_cheek_env = [&](double z) -> double {
        const double f = (z - kSliceLo) / (kSliceHi - kSliceLo) * double(kSlices - 1);
        const int i0 = std::clamp(int(std::floor(f)), 0, kSlices - 1);
        const int i1 = std::min(kSlices - 1, i0 + 1);
        const double t = std::clamp(f - double(i0), 0.0, 1.0);
        return slice_cheek[i0] * (1.0 - t) + slice_cheek[i1] * t;
    };

    const double hide_w = std::clamp(std::max(diaper_shell ? 0.92 : 0.0, double(mess_amount) * std::min(1.45, inten)), 0.0, 1.0);
    const double shell_scale = diaper_shell ? std::clamp(inten, 0.70, 1.50) : 0.0;

    // ---- Pass 2: Hide Buttcheeks (Erase Cleft + Erase Under-Butt Crease) & Drop Heavy Pouch ----
    for (size_t i = 0; i < n; ++i) {
        const double x = P[3 * i + 0];
        const double y = P[3 * i + 1];
        const double z = P[3 * i + 2];
        if (z > 0.04 || z < -0.74) continue;

        double dx = 0.0, dr = 0.0, dz = 0.0;
        const double r = (y - y_mid) * rear_sign; // +r = BACK, -r = FRONT
        const double r_norm = r / y_half;         // -1 front fly .. +1 rear seat
        const double ax = std::fabs(x) / half_width;

        // ---- 0. Built-in Padded Diaper Shell (thick puffy front/back/between-legs padding) ----
        if (diaper_shell && z <= 0.02 && z >= -0.38) {
            const double waist_a = 1.0 - smoothstep(-0.045, 0.012, z);
            const double leg_a = smoothstep(-0.37, -0.24, z);
            const double pad_env = waist_a * leg_a;
            const double pad_x = 1.0 - smoothstep(0.18, 0.92, ax);

            // Smooth seamless rear padding bridging the cleft completely
            if (r_norm > -0.18) {
                const double local_cheek = std::max(y_half * 0.50, sample_cheek_env(z));
                const double below_glute = 1.0 - smoothstep(z_glute_peak - 0.07, z_glute_peak + 0.03, z);
                const double rear_env = local_cheek * (1.0 - 0.75 * below_glute) + glute_peak_r * (0.75 * below_glute);
                const double arch_t = std::clamp(ax / 0.95, 0.0, 1.0);
                const double arch_x = std::pow(std::cos(arch_t * 1.57079632679), 0.58);
                const double target_r = (rear_env + 0.036 * shell_scale) * arch_x;
                if (target_r > r) {
                    const double gate = smoothstep(-0.16, 0.16, r_norm);
                    dr += pad_env * gate * (target_r - r);
                }
            }
            // Puffy rounded front diaper panel (never pushes inward)
            if (r_norm < 0.10) {
                const double front_gate = smoothstep(0.08, -0.35, r_norm);
                const double front_z = smoothstep(-0.34, -0.16, z) * waist_a;
                dr -= (0.030 * shell_scale) * front_gate * front_z * pad_x;
            }
            // Thick between-the-legs crotch padding + slight rounded side hip fullness
            const double crotch_z = smoothstep(-0.35, -0.22, z) * (1.0 - smoothstep(-0.14, -0.02, z));
            const double crotch_x = 1.0 - smoothstep(0.05, 0.56, ax);
            dz -= (0.036 * shell_scale) * crotch_z * crotch_x;
            const double side_sign = x >= 0.0 ? 1.0 : -1.0;
            const double hip_band = smoothstep(0.35, 0.85, ax) * smoothstep(-0.28, -0.10, z) * waist_a;
            dx += side_sign * (0.016 * shell_scale) * hip_band;
        }

        // ---- A. Cheek-Hiding Unified Full-Seat & Low-Slung Pouch Deformation ----
        if (do_mess && z <= 0.02 && z >= mp.z_bot - 0.05) {
            const double waist_anchor = 1.0 - smoothstep(-0.052, 0.006, z);
            const double wx_curtain = 1.0 - smoothstep(0.70 * mp.width_spread, 0.97, ax);
            const double wx_pouch = 1.0 - smoothstep(0.10 * mp.width_spread, 0.80 * mp.width_spread, ax);

            // 1. CHEEK-HIDING CURTAIN SURFACE (erases both vertical buttcrack & horizontal under-butt crease!)
            if (r_norm > -0.22) {
                const double local_cheek = std::max(y_half * 0.48, sample_cheek_env(z));
                const double below_glute = 1.0 - smoothstep(z_glute_peak - 0.065, z_glute_peak + 0.03, z);
                const double low_taper = smoothstep(mp.z_bot - 0.03, mp.z_peak - 0.02, z);
                const double pouch_bell = smoothstep(mp.z_bot - 0.02, mp.z_peak, z) *
                                          (1.0 - smoothstep(z_glute_peak - 0.04, z_glute_peak + 0.04, z));

                const double held_curtain = local_cheek * (1.0 - below_glute * low_taper)
                                          + glute_peak_r * (below_glute * low_taper);
                // Strong midline crown bridges deep vertical cleft completely even on ribbed/tight pants
                const double center_crown = (mp.bridge_crown * m_scale) * (1.0 - smoothstep(0.0, 0.52, ax)) * waist_anchor * low_taper;
                const double low_fullness = (mp.pouch_r * m_scale) * pouch_bell * (1.0 - smoothstep(0.14, 0.86, ax));
                const double env_r = held_curtain + center_crown + low_fullness;

                // Broad unified dome across X (highest at x = 0 midline — ZERO two-cheek separation!)
                const double arch_t = std::clamp(ax / 0.95, 0.0, 1.0);
                const double arch_x = std::pow(std::cos(arch_t * 1.57079632679), 0.62);
                const double target_r = env_r * arch_x;

                const double cur_r = r + dr;
                if (target_r > cur_r) {
                    const double rear_gate = smoothstep(-0.20, 0.16, r_norm);
                    const double bridge_w = hide_w * waist_anchor * rear_gate * wx_curtain *
                                            smoothstep(mp.z_bot - 0.04, mp.z_bot + 0.06, z);
                    dr += bridge_w * (target_r - cur_r);
                }
            }

            // 2. Heavy gravity droop (-Z): drags the bridged center seat & under-crotch deeply down between thighs!
            const double wy_rear = smoothstep(-0.32, 0.28, r_norm);
            const double wy_crotch = smoothstep(-0.58, 0.12, r_norm);
            const double wz_crotch = smoothstep(mp.z_bot, mp.z_peak - 0.02, z) * waist_anchor;
            const double wz_low = smoothstep(mp.z_bot, mp.z_peak, z) * (1.0 - smoothstep(z_glute_peak - 0.02, 0.01, z));
            const double x_shift = x - mp.asym_shift;
            const double asym = 1.0 + 0.18 * std::sin(x_shift * 20.0 + 0.5) * std::cos((z - mp.z_peak) * 18.0);

            const double sag_w = 0.88 * wz_crotch * wy_crotch * wx_pouch + 0.48 * wz_low * wy_rear * wx_curtain;
            dz -= (mp.sag_z * m_scale) * std::min(1.28, sag_w) * std::clamp(asym, 0.78, 1.26);

            // Extra inner-thigh / under-crotch pooling so the loaded sack fills the gap between upper thighs
            const double inner_gap = 1.0 - smoothstep(0.06, 0.52, ax);
            if (mess_type == BN_MESS_LOOSE) {
                dz -= (0.036 * m_scale) * wz_low * wy_crotch * inner_gap;
                dr += (0.018 * m_scale) * wz_low * wy_rear * inner_gap;
            } else {
                dz -= (0.020 * m_scale) * wz_low * wy_crotch * inner_gap;
            }

            // 3. Radiating diagonal tension folds pulling from outer hips into the heavy low pouch
            const double fold_band = smoothstep(mp.z_bot + 0.04, -0.18, z) * (1.0 - smoothstep(-0.02, 0.02, z))
                                   * smoothstep(0.04, 0.48, r_norm)
                                   * smoothstep(0.16, 0.36, ax) * (1.0 - smoothstep(0.76, 0.96, ax));
            const double diag_coord = std::fabs(x) * 0.72 + (z - mp.z_peak) * 0.69;
            const double fold_wave = std::sin(diag_coord * 86.0) * 0.65 + std::sin(diag_coord * 165.0 + 1.1) * 0.35;
            dr += (mp.fold_amp * m_scale) * fold_band * fold_wave;
            dz += 0.35 * (mp.fold_amp * m_scale) * fold_band * std::cos(diag_coord * 86.0);

            // 4. Upper-hip inward fabric gather (pulls sides slightly inward so silhouette reads sagging, not wide hips!)
            const double side_sign = x >= 0.0 ? 1.0 : -1.0;
            const double wz_tension = smoothstep(-0.28, -0.10, z) * (1.0 - smoothstep(-0.02, 0.02, z));
            const double side_band = smoothstep(0.24, 0.56, ax) * (1.0 - smoothstep(0.78, 0.98, ax));
            dx -= side_sign * (mp.gather_x * m_scale) * wz_tension * wy_rear * side_band;
        }

        // ---- B. Wetting 3D Fabric Cling & Crotch Droop (front crotch + inner/front thighs) ----
        if (do_wet) {
            const double w_z_bot  = wet_type == BN_WET_DRENCH ? -0.72 : wet_type == BN_WET_FULL ? -0.54 : -0.34;
            const double w_sag    = wet_type == BN_WET_DRENCH ? 0.088 : wet_type == BN_WET_FULL ? 0.062 : 0.036;
            const double w_cling  = wet_type == BN_WET_DRENCH ? 0.040 : wet_type == BN_WET_FULL ? 0.028 : 0.016;
            const double w_crease = wet_type == BN_WET_DRENCH ? 0.018 : wet_type == BN_WET_FULL ? 0.013 : 0.008;

            if (z <= 0.02 && z >= w_z_bot) {
                const double wz_wcrotch = smoothstep(-0.34, -0.15, z) * (1.0 - smoothstep(-0.04, 0.01, z));
                const double wx_wcrotch = 1.0 - smoothstep(0.08, 0.62, ax);
                const double wy_wcrotch = 1.0 - smoothstep(0.18, 0.78, r_norm);
                dz -= (w_sag * w_scale) * wz_wcrotch * wx_wcrotch * wy_wcrotch;
                if (diaper_shell && r_norm < 0.15) {
                    // Swollen front diaper pad when wet
                    dr -= (0.024 * w_scale) * wz_wcrotch * wx_wcrotch * smoothstep(0.12, -0.32, r_norm);
                }

                const double wz_leg = smoothstep(w_z_bot, w_z_bot + 0.14, z) * (1.0 - smoothstep(-0.03, 0.02, z));
                const double wy_front_inner = 1.0 - smoothstep(-0.08, 0.62, r_norm);
                const double wx_inner = 1.0 - smoothstep(0.10, 0.84, ax);
                const double wet_w = wz_leg * wy_front_inner * wx_inner;
                if (r_norm < 0.0 && !diaper_shell) {
                    dr += (w_cling * w_scale) * wet_w * smoothstep(0.0, 0.55, -r_norm);
                }
                const double v_ripple = std::sin(x * 78.0 + z * 22.0) * 0.6 + std::cos(x * 135.0 - z * 16.0) * 0.4;
                dr += (w_crease * w_scale) * wet_w * v_ripple;
                dz -= (0.022 * w_scale) * wet_w * (wet_type == BN_WET_DRENCH ? 1.0 : wet_type == BN_WET_FULL ? 0.72 : 0.45);
            }
        }

        const double dy = dr * rear_sign;
        const double disp = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(disp) || disp <= 1e-6) continue;

        Q[3 * i + 0] = x + dx;
        Q[3 * i + 1] = y + dy;
        Q[3 * i + 2] = z + dz;
        ++stats.moved;
        if (float(disp) > stats.max_disp) stats.max_disp = float(disp);
    }
}

// Blend a custom Blender-sculpted vertex array (exact same vertex count as orig_words) smoothly onto P.
inline bool apply_custom_morph(const std::vector<double>& P, const std::vector<double>& target_xyz,
                               float amount, float intensity,
                               std::vector<double>& Q, MeshDeformStats& stats) {
    const size_t n = P.size() / 3;
    if (n < 32 || target_xyz.size() != P.size()) return false;
    const double w = std::clamp(double(amount), 0.0, 1.0) * std::clamp(double(intensity), 0.0, 2.0);
    Q = P;
    stats = MeshDeformStats{};
    if (w <= 1e-4) return false;
    for (size_t i = 0; i < n; ++i) {
        const double dx = (target_xyz[3 * i + 0] - P[3 * i + 0]) * w;
        const double dy = (target_xyz[3 * i + 1] - P[3 * i + 1]) * w;
        const double dz = (target_xyz[3 * i + 2] - P[3 * i + 2]) * w;
        const double disp = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(disp) || disp <= 1e-6) continue;
        Q[3 * i + 0] = P[3 * i + 0] + dx;
        Q[3 * i + 1] = P[3 * i + 1] + dy;
        Q[3 * i + 2] = P[3 * i + 2] + dz;
        ++stats.moved;
        if (float(disp) > stats.max_disp) stats.max_disp = float(disp);
    }
    stats.used_custom_morph = stats.moved > 0;
    return stats.used_custom_morph;
}

inline bool build_mesh_words(const uint8_t orig_hdr[0x80], const std::vector<uint64_t>& orig_words,
                             float mess_amount, uint32_t mess_type, uint32_t mess_stage,
                             float wet_amount, uint32_t wet_type,
                             float intensity, bool may_widen,
                             std::vector<uint64_t>& out_words, uint8_t out_hdr[0x80],
                             MeshDeformStats& stats,
                             const std::vector<double>* custom_morph_xyz = nullptr,
                             int rear_hint = 0,
                             bool diaper_shell = false,
                             const CustomObjSurface* custom_surface = nullptr) {
    std::memcpy(out_hdr, orig_hdr, 0x80);
    const size_t n = orig_words.size();
    std::vector<double> P(n * 3), Q;
    for (size_t i = 0; i < n; ++i) decode_vertex(orig_hdr, orig_words[i], &P[3 * i]);

    const bool use_morph = custom_morph_xyz && custom_morph_xyz->size() == P.size() &&
                           mess_amount > 0.f && mess_type != BN_MESS_NONE;
    const bool use_surface = !use_morph && custom_surface && !custom_surface->empty() &&
                             (diaper_shell || (mess_amount > 0.f && mess_type != BN_MESS_NONE) ||
                              (wet_amount > 0.f && wet_type != BN_WET_NONE));

    if (use_morph) {
        apply_custom_morph(P, *custom_morph_xyz, mess_amount, intensity, Q, stats);
    } else if (use_surface) {
        const float surf_w = diaper_shell ? std::max(0.88f, intensity) :
                             std::max(mess_amount, wet_amount * 0.7f) * intensity;
        project_custom_obj_onto_garment(P, *custom_surface, surf_w, rear_hint, Q, stats);
        // Layer progressive wet/mess sag on top of the imported diaper shell!
        if ((mess_amount > 0.f && mess_type != BN_MESS_NONE) || (wet_amount > 0.f && wet_type != BN_WET_NONE)) {
            std::vector<double> Q2;
            MeshDeformStats st2{};
            sculpt_pants_vertices(Q, mess_amount, mess_type, mess_stage, wet_amount, wet_type,
                                  intensity * 0.78f, Q2, st2, rear_hint, false);
            if (st2.moved > 0) {
                Q = std::move(Q2);
                stats.moved = std::max(stats.moved, st2.moved);
                stats.max_disp = std::max(stats.max_disp, st2.max_disp);
            }
        }
    } else {
        sculpt_pants_vertices(P, mess_amount, mess_type, mess_stage, wet_amount, wet_type,
                              intensity, Q, stats, rear_hint, diaper_shell);
    }
    out_words = orig_words;
    if (!stats.moved) return false;

    uint32_t axis = 1;
    float base[3], step[3];
    std::memcpy(&axis, orig_hdr + 0x6C, 4);
    std::memcpy(base, orig_hdr + 0x60, 12);
    std::memcpy(step, orig_hdr + 0x70, 12);
    if (axis > 2u) axis = 1u;

    double need_lo[3], need_hi[3];
    for (int l = 0; l < 3; ++l) {
        need_lo[l] = double(base[l]);
        need_hi[l] = double(base[l]) + double(step[l]) * kLaneMax[l];
    }
    bool out_of_box = false;
    for (size_t i = 0; i < n; ++i) {
        for (int l = 0; l < 3; ++l) {
            const double val = Q[3 * i + kLaneAxes[axis][l]];
            if (val < need_lo[l] || val > need_hi[l]) {
                out_of_box = true;
                need_lo[l] = std::min(need_lo[l], val);
                need_hi[l] = std::max(need_hi[l], val);
            }
        }
    }
    if (out_of_box && may_widen) {
        for (int l = 0; l < 3; ++l) {
            const double old_hi = double(base[l]) + double(step[l]) * kLaneMax[l];
            if (need_lo[l] >= double(base[l]) && need_hi[l] <= old_hi) continue;
            const double lo = need_lo[l] < double(base[l]) ? need_lo[l] - 0.005 : double(base[l]);
            const double hi = need_hi[l] > old_hi ? need_hi[l] + 0.005 : old_hi;
            const float nb = float(lo);
            const float ns = float((hi - lo) / kLaneMax[l]);
            if (std::isfinite(nb) && std::isfinite(ns) && ns > 0.f && std::fabs(nb) <= 5.f && ns <= 1e-3f) {
                std::memcpy(out_hdr + 0x60 + 4 * l, &nb, 4);
                std::memcpy(out_hdr + 0x70 + 4 * l, &ns, 4);
            }
        }
        stats.box_widened = std::memcmp(out_hdr, orig_hdr, 0x80) != 0;
    }

    for (size_t i = 0; i < n; ++i) {
        const double* q = &Q[3 * i];
        const double* p = &P[3 * i];
        if (!stats.box_widened && q[0] == p[0] && q[1] == p[1] && q[2] == p[2]) continue;
        out_words[i] = encode_vertex(out_hdr, q, stats.clamped);
    }
    return true;
}

// ============================================================================
//  Part 2: Pants-Only RGB Material Darkening Math (for 0x4d36f0 tiletint)
//  Applies ONLY to the equipped pants piece — never touches shirt, hair, or skin.
// ============================================================================
inline uint32_t compute_pants_tint_rgb(uint32_t orig_rgb,
                                       float wet_amount, uint32_t wet_type,
                                       float mess_amount, uint32_t mess_type, uint32_t mess_stage,
                                       float intensity) {
    double r = double((orig_rgb >> 16) & 0xFFu);
    double g = double((orig_rgb >> 8) & 0xFFu);
    double b = double(orig_rgb & 0xFFu);
    const double inten = std::clamp(double(intensity), 0.25, 1.6);

    if (wet_amount > 0.f && wet_type != BN_WET_NONE) {
        const double w = std::clamp(double(wet_amount), 0.0, 1.0);
        const double base_dark = wet_type == BN_WET_DRENCH ? 0.58 : wet_type == BN_WET_FULL ? 0.44 : 0.26;
        const double dark = std::min(0.66, base_dark * w * std::min(1.25, inten));
        // Soaked pants darken unmistakably with a subtle warm-yellow damp contrast (never touches shirt/skin).
        r *= (1.0 - dark * 0.90);
        g *= (1.0 - dark * 0.98);
        b *= (1.0 - dark * 1.24);
    }
    if (mess_amount > 0.f && mess_type != BN_MESS_NONE) {
        const double m = std::clamp(double(mess_amount), 0.0, 1.0);
        const double st = mess_stage >= 3u ? 1.32 : mess_stage == 2u ? 1.18 : 1.0;
        const double base_m = mess_type == BN_MESS_LOOSE ? 0.34 : mess_type == BN_MESS_BULKY ? 0.28 : 0.22;
        const double dark = std::min(0.52, base_m * m * st);
        // Warm earthy-brown darkening visible even on white/light fabrics.
        r *= (1.0 - dark * 0.72);
        g *= (1.0 - dark * 1.04);
        b *= (1.0 - dark * 1.32);
    }
    const auto clamp8 = [](double v) -> uint32_t {
        const int x = int(std::lround(v));
        return uint32_t(x < 0 ? 0 : x > 255 ? 255 : x);
    };
    return (clamp8(r) << 16) | (clamp8(g) << 8) | clamp8(b);
}

// ============================================================================
//  Part 3: Localized gm_l01_* Garment Bone Deformation & Type-Tuned Spring
// ============================================================================
struct GarmentBoneSpec {
    const char* name;
    float sag_down;
    float bulge_back;
    float asym_right;
    float spring_w;
    float scale_add;
    float wet_sag;
};

// Cheek-hiding garment bone profile:
//   - pelvis_lb / pelvis_rb (left & right cheeks): ZERO rear inflation or scale bloat; pull INWARD & DOWN to merge cheeks!
//   - pelvis_cb (vertical buttcrack): bridges OUTWARD & DOWN to flatten the cleft between cheeks!
//   - pelvis_cm (under-crotch center): drops heavily DOWN into a low-slung weighted pouch!
//   - thighbutt_cb (under-butt crease): pulls INWARD, OUTWARD & DOWN to erase the under-cheek fold!
inline constexpr GarmentBoneSpec kPantsBones[] = {
    {"gm_l01_c_pelvis_cm",    1.60f, 0.72f,  0.04f, 1.00f, 0.06f, 1.00f},
    {"gm_l01_c_pelvis_cb",    1.15f, 0.96f,  0.06f, 0.95f, 0.04f, 0.30f},
    {"gm_l01_c_pelvis_lb",    0.55f, 0.00f,  0.55f, 0.45f, 0.00f, 0.08f},
    {"gm_l01_c_pelvis_rb",    0.55f, 0.00f, -0.55f, 0.45f, 0.00f, 0.08f},
    {"gm_l01_l_thighbutt_cb", 1.25f, 1.08f,  0.42f, 0.96f, 0.05f, 0.40f},
    {"gm_l01_r_thighbutt_cb", 1.25f, 1.08f, -0.42f, 0.96f, 0.05f, 0.40f},
    {"gm_l01_l_thigh01_cb",   0.65f, 0.56f,  0.22f, 0.55f, 0.00f, 0.30f},
    {"gm_l01_r_thigh01_cb",   0.65f, 0.56f, -0.22f, 0.55f, 0.00f, 0.30f},
    {"gm_l01_l_thigh01_i",    0.72f, 0.36f,  0.25f, 0.55f, 0.00f, 0.85f},
    {"gm_l01_r_thigh01_i",    0.72f, 0.36f, -0.25f, 0.55f, 0.00f, 0.85f},
};
inline constexpr int kPantsBoneCount = int(sizeof(kPantsBones) / sizeof(kPantsBones[0]));

struct PouchSpring {
    float x[3] = {};
    float v[3] = {};
    bool init = false;

    void reset() {
        x[0] = x[1] = x[2] = 0.f;
        v[0] = v[1] = v[2] = 0.f;
        init = false;
    }

    void step(const float pt[3], double dt, float strength, uint32_t mess_type, float out_off[3]) {
        out_off[0] = out_off[1] = out_off[2] = 0.f;
        if (!std::isfinite(pt[0] + pt[1] + pt[2]) || strength <= 0.f) {
            reset();
            return;
        }
        const bool fresh = !init || dt <= 0.0 || dt > 0.25;
        const float dx = x[0] - pt[0], dy = x[1] - pt[1], dz = x[2] - pt[2];
        if (fresh || dx * dx + dy * dy + dz * dz > 0.14f) {
            x[0] = pt[0]; x[1] = pt[1]; x[2] = pt[2];
            v[0] = v[1] = v[2] = 0.f;
            init = true;
            return;
        }
        if (dt >= 0.002) {
            const double clamped_dt = std::min(dt, 1.0 / 30.0);
            const float hz = mess_type == BN_MESS_LOOSE ? 2.0f : mess_type == BN_MESS_HEAVY ? 2.2f : 2.6f;
            const float zeta = mess_type == BN_MESS_LOOSE ? 0.24f : mess_type == BN_MESS_HEAVY ? 0.28f : 0.32f;
            const float w = 6.2831853f * hz;
            const float k = w * w;
            const float c = 2.f * zeta * w;
            const int steps = std::max(1, int(std::ceil(clamped_dt * 240.0)));
            const float h = float(clamped_dt / steps);
            for (int s = 0; s < steps; ++s) {
                for (int a = 0; a < 3; ++a) {
                    v[a] += (-k * (x[a] - pt[a]) - c * v[a]) * h;
                    x[a] += v[a] * h;
                }
            }
        }
        float off[3] = {(x[0] - pt[0]) * strength, (x[1] - pt[1]) * strength, (x[2] - pt[2]) * strength};
        const float len = std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
        if (!std::isfinite(len)) { reset(); return; }
        constexpr float kMaxLag = 0.048f;
        if (len > kMaxLag) {
            const float s = kMaxLag / len;
            off[0] *= s; off[1] *= s; off[2] *= s;
        }
        out_off[0] = off[0]; out_off[1] = off[1]; out_off[2] = off[2];
    }
};

inline bool normalize3(float v[3]) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!std::isfinite(l) || l < 1e-5f) return false;
    v[0] /= l; v[1] /= l; v[2] /= l;
    return true;
}

inline void compute_pelvis_basis(const float l_thigh[3], const float r_thigh[3],
                                 const float pelvis[3], const float spine0[3],
                                 bool has_fb, const float gm_cb[3], const float gm_cf[3],
                                 float right_out[3], float back_out[3], float down_out[3]) {
    float up[3] = {spine0[0] - pelvis[0], spine0[1] - pelvis[1], spine0[2] - pelvis[2]};
    if (!normalize3(up)) { up[0] = 0.f; up[1] = 0.f; up[2] = 1.f; }
    down_out[0] = -up[0]; down_out[1] = -up[1]; down_out[2] = -up[2];

    float rt[3] = {r_thigh[0] - l_thigh[0], r_thigh[1] - l_thigh[1], r_thigh[2] - l_thigh[2]};
    const float d_ru = rt[0] * up[0] + rt[1] * up[1] + rt[2] * up[2];
    for (int a = 0; a < 3; ++a) rt[a] -= up[a] * d_ru;
    if (!normalize3(rt)) { rt[0] = 1.f; rt[1] = 0.f; rt[2] = 0.f; }
    right_out[0] = rt[0]; right_out[1] = rt[1]; right_out[2] = rt[2];

    float bk[3] = {0.f, 1.f, 0.f};
    bool ok = false;
    if (has_fb) {
        bk[0] = gm_cb[0] - gm_cf[0];
        bk[1] = gm_cb[1] - gm_cf[1];
        bk[2] = gm_cb[2] - gm_cf[2];
        const float d_bu = bk[0] * up[0] + bk[1] * up[1] + bk[2] * up[2];
        for (int a = 0; a < 3; ++a) bk[a] -= up[a] * d_bu;
        ok = normalize3(bk);
    }
    if (!ok) {
        bk[0] = up[1] * rt[2] - up[2] * rt[1];
        bk[1] = up[2] * rt[0] - up[0] * rt[2];
        bk[2] = up[0] * rt[1] - up[1] * rt[0];
        if (!normalize3(bk)) { bk[0] = 0.f; bk[1] = 1.f; bk[2] = 0.f; }
    }
    back_out[0] = bk[0]; back_out[1] = bk[1]; back_out[2] = bk[2];
}

inline void bone_displacement(int idx, float mess_amount, uint32_t mess_type, uint32_t mess_stage,
                              float wet_amount, uint32_t wet_type, float intensity,
                              const float right[3], const float back[3], const float down[3],
                              const float spring_off[3],
                              float out_obj_offset[3], float& out_scale) {
    const GarmentBoneSpec& sp = kPantsBones[idx];
    const float inten = bn_clampf(intensity, 0.f, 2.0f);
    const float stage_mul = mess_stage >= 3u ? 1.42f : mess_stage == 2u ? 1.24f : 1.0f;
    const float ms = (mess_type != BN_MESS_NONE ? bn_clampf(mess_amount, 0.f, 1.f) : 0.f) * inten * stage_mul;
    const float ws = (wet_type != BN_WET_NONE ? bn_clampf(wet_amount, 0.f, 1.f) : 0.f) * inten;

    float sag_base = 0.062f, bck_base = 0.044f, scale_mul = 1.0f;
    if (mess_type == BN_MESS_HEAVY) { sag_base = 0.072f; bck_base = 0.038f; scale_mul = 0.85f; }
    else if (mess_type == BN_MESS_BULKY) { sag_base = 0.064f; bck_base = 0.052f; scale_mul = 1.15f; }
    else if (mess_type == BN_MESS_LOOSE) { sag_base = 0.070f; bck_base = 0.036f; scale_mul = 0.85f; }

    const float wet_droop = (wet_type == BN_WET_DRENCH ? 0.038f : wet_type == BN_WET_FULL ? 0.026f : 0.014f) * sp.wet_sag * ws;
    const float sag = sag_base * sp.sag_down * ms + wet_droop;
    const float bck = bck_base * sp.bulge_back * ms;
    const float lat = 0.026f * sp.asym_right * ms;
    for (int a = 0; a < 3; ++a) {
        out_obj_offset[a] = sag * down[a] + bck * back[a] + lat * right[a]
                          + spring_off[a] * sp.spring_w;
    }
    out_scale = 1.f + std::min(0.14f, sp.scale_add * scale_mul * ms);
}

} // namespace bngarment
