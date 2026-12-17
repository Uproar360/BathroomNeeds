#include "../Shape/garment_deform.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static void write_hdr(uint8_t hdr[0x80], uint32_t count, uint32_t axis,
                      const float base[3], const float step[3]) {
    std::memset(hdr, 0, 0x80);
    const uint32_t magic = 0x4042u;
    const uint32_t desc1 = (((0x80u + count * 8u) / 2u) << 8) | 0x01u;
    const uint32_t flag = 0x200u;
    const float four = 4.0f;
    std::memcpy(hdr + 0x00, &magic, 4);
    std::memcpy(hdr + 0x04, &desc1, 4);
    std::memcpy(hdr + 0x5C, &flag, 4);
    std::memcpy(hdr + 0x60, base, 12);
    std::memcpy(hdr + 0x6C, &axis, 4);
    std::memcpy(hdr + 0x70, step, 12);
    std::memcpy(hdr + 0x7C, &four, 4);
}

static void test_lane_codec() {
    for (uint32_t axis = 0; axis <= 2; ++axis) {
        uint8_t hdr[0x80];
        const float base[3] = {-1.0f, -0.5f, -0.3f};
        const float step[3] = {1.2f / float(0xFFFFFFu), 1.0f / float(0xFFFFFFu), 0.6f / float(0xFFFFu)};
        write_hdr(hdr, 100, axis, base, step);
        bngarment::QuantBlock qb{};
        assert(bngarment::parse_header(hdr, qb));
        assert(qb.axis == axis && qb.count == 100);

        const uint32_t samples[][3] = {
            {0u, 0u, 0u}, {0xFFFFFFu, 0xFFFFFFu, 0xFFFFu},
            {0x123456u, 0xABCDEFu, 0x5A3Cu}, {0x000001u, 0x800000u, 0x00FFu}
        };
        for (const auto& s : samples) {
            const uint64_t w = bngarment::pack_lanes(s[0], s[1], s[2]);
            uint32_t o0 = 0, o1 = 0, o2 = 0;
            bngarment::unpack_lanes(w, o0, o1, o2);
            assert(o0 == s[0] && o1 == s[1] && o2 == s[2]);
        }

        const double pt[3] = {0.11, -0.07, -0.22};
        uint32_t clamped = 0;
        const uint64_t w = bngarment::encode_vertex(hdr, pt, clamped);
        assert(!clamped);
        double dec[3] = {};
        bngarment::decode_vertex(hdr, w, dec);
        for (int a = 0; a < 3; ++a) assert(std::fabs(dec[a] - pt[a]) < 1e-4);
    }
    uint8_t bad[0x80] = {};
    bngarment::QuantBlock qb{};
    assert(!bngarment::parse_header(bad, qb));
    puts("PASS  0x4042 header validation and RDNA2 8-byte lane codec across all 3 axis modes");
}

static void test_classify_garments() {
    { const float lo[3] = {-0.23f, -0.14f, -0.92f}, hi[3] = {0.23f, 0.16f, 0.08f};
      assert(bngarment::classify_garment_box(lo, hi) == 3); }
    { const float lo[3] = {-0.22f, -0.13f, -0.36f}, hi[3] = {0.22f, 0.15f, 0.06f};
      assert(bngarment::classify_garment_box(lo, hi) == 3); }
    // Short cycle/swim shorts (White Diaper Base) & high-waisted pants
    { const float lo[3] = {-0.21f, -0.13f, -0.18f}, hi[3] = {0.21f, 0.14f, 0.06f};
      assert(bngarment::classify_garment_box(lo, hi) == 3); }
    { const float lo[3] = {-0.23f, -0.14f, -0.86f}, hi[3] = {0.23f, 0.16f, 0.28f};
      assert(bngarment::classify_garment_box(lo, hi) == 3); }
    { const float lo[3] = {-0.48f, -0.18f, -0.90f}, hi[3] = {0.48f, 0.20f, 0.62f};
      assert(bngarment::classify_garment_box(lo, hi) == 4); }
    { const float lo[3] = {-0.45f, -0.16f, -0.05f}, hi[3] = {0.45f, 0.18f, 0.56f};
      assert(bngarment::classify_garment_box(lo, hi) == 0); }
    { const float lo[3] = {-0.18f, -0.12f, -0.95f}, hi[3] = {0.18f, 0.20f, -0.78f};
      assert(bngarment::classify_garment_box(lo, hi) == 0); }
    // MetaPed place category filter: hard-excludes skin meshes, ranks outer bottoms > dress > undies
    assert(bngarment::classify_metaped_place(0x4E347DC1u) == -1); // basebottoms
    assert(bngarment::classify_metaped_place(0x44925BFDu) == -1); // bodylowers
    assert(bngarment::classify_metaped_place(0x1D4C528Au) == 4);  // pants
    assert(bngarment::classify_metaped_place(0x917311A8u) == 4);  // shorts
    assert(bngarment::classify_metaped_place(0xE067789Fu) == 3);  // dress
    assert(bngarment::classify_metaped_place(0x768BC00Au) == 2);  // undies
    assert(bngarment::classify_metaped_place(0x12345678u) == 0);  // unknown -> box fallback
    puts("PASS  garment AABB & MetaPed place classification accepts pants/shorts/dresses and excludes skin/tops/shoes");
}

static void test_prominent_mess_and_wet_types() {
    uint8_t hdr[0x80];
    const float base[3] = {-0.92f, -0.24f, -0.14f};
    const float step[3] = {1.00f / float(0xFFFFFFu), 0.48f / float(0xFFFFFFu), 0.285f / float(0xFFFFu)};
    std::vector<std::array<double, 3>> pts;
    for (int iz = 0; iz <= 28; ++iz) {
        const double z = -0.90 + 0.96 * double(iz) / 28.0;
        for (int ia = 0; ia < 24; ++ia) {
            const double ang = 2.0 * 3.14159265358979323846 * double(ia) / 24.0;
            pts.push_back({0.185 * std::cos(ang), 0.125 * std::sin(ang), z});
        }
    }
    write_hdr(hdr, uint32_t(pts.size()), 1u, base, step);
    std::vector<uint64_t> orig(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        uint32_t cl = 0;
        orig[i] = bngarment::encode_vertex(hdr, pts[i].data(), cl);
        assert(!cl);
    }

    auto measure = [&](float ma, uint32_t mt, uint32_t stg, float wa, uint32_t wt, float inten, bool widen,
                       double& max_sag, double& max_bulge, double& low_thigh_sag, double& front_cling,
                       bngarment::MeshDeformStats& st) {
        std::vector<uint64_t> out;
        uint8_t out_hdr[0x80];
        bool ok = bngarment::build_mesh_words(hdr, orig, ma, mt, stg, wa, wt, inten, widen, out, out_hdr, st);
        assert(ok);
        max_sag = 0.0; max_bulge = 0.0; low_thigh_sag = 0.0; front_cling = 0.0;
        for (size_t i = 0; i < pts.size(); ++i) {
            double p0[3], p1[3];
            bngarment::decode_vertex(hdr, orig[i], p0);
            bngarment::decode_vertex(out_hdr, out[i], p1);
            const double dy = p1[1] - p0[1], dz = p1[2] - p0[2];
            if (p0[2] < -0.78 || p0[2] > 0.05) {
                assert(std::fabs(p1[0] - p0[0]) < 1e-3 && std::fabs(dy) < 1e-3 && std::fabs(dz) < 1e-3);
            }
            max_sag = std::min(max_sag, dz);
            max_bulge = std::max(max_bulge, dy);
            if (p0[2] < -0.27 && p0[2] > -0.40 && p0[1] > 0.04) low_thigh_sag = std::min(low_thigh_sag, dz);
            if (p0[1] < -0.05 && p0[2] < -0.10 && p0[2] > -0.55) front_cling = std::max(front_cling, dy);
        }
    };

    double h_sag, h_bulge, h_low, h_fc; bngarment::MeshDeformStats h_st;
    double b_sag, b_bulge, b_low, b_fc; bngarment::MeshDeformStats b_st;
    double l_sag, l_bulge, l_low, l_fc; bngarment::MeshDeformStats l_st;
    double d_sag, d_bulge, d_low, d_fc; bngarment::MeshDeformStats d_st;
    double o_sag, o_bulge, o_low, o_fc; bngarment::MeshDeformStats o_st;

    measure(1.f, BN_MESS_HEAVY, 1, 0.f, BN_WET_NONE, 1.15f, true, h_sag, h_bulge, h_low, h_fc, h_st);
    measure(1.f, BN_MESS_BULKY, 1, 0.f, BN_WET_NONE, 1.15f, true, b_sag, b_bulge, b_low, b_fc, b_st);
    measure(1.f, BN_MESS_LOOSE, 1, 0.f, BN_WET_NONE, 1.15f, true, l_sag, l_bulge, l_low, l_fc, l_st);
    measure(1.f, BN_MESS_BULKY, 2, 0.f, BN_WET_NONE, 1.15f, true, d_sag, d_bulge, d_low, d_fc, d_st);
    measure(1.f, BN_MESS_BULKY, 3, 0.f, BN_WET_NONE, 1.15f, true, o_sag, o_bulge, o_low, o_fc, o_st);

    // Omogatari-inspired low-slung pouch & 3-stage progression:
    assert(h_sag < -0.055 && h_bulge > 0.045);             // Heavy: deep low-slung pouch drop
    assert(b_bulge > h_bulge + 0.015 && b_bulge > 0.075);  // Bulky: biggest rear volume
    assert(l_low < h_low - 0.010);                         // Loose: pools further down upper-rear thighs
    assert(d_bulge > b_bulge + 0.015 && d_sag < b_sag);    // Double mess (stage 2) amplifies cleanly
    assert(o_bulge > d_bulge + 0.010 && o_sag < d_sag);    // Overloaded (stage 3) drops & fills even deeper
    assert(o_st.box_widened && o_st.clamped == 0);

    // Wetting 3D fabric cling/droop differentiates Leak < Full < Drench cleanly:
    double wl_sag, wl_b, wl_l, wl_fc; bngarment::MeshDeformStats wl_st;
    double wf_sag, wf_b, wf_l, wf_fc; bngarment::MeshDeformStats wf_st;
    double wd_sag, wd_b, wd_l, wd_fc; bngarment::MeshDeformStats wd_st;
    measure(0.f, BN_MESS_NONE, 1, 1.f, BN_WET_LEAK,   1.15f, true, wl_sag, wl_b, wl_l, wl_fc, wl_st);
    measure(0.f, BN_MESS_NONE, 1, 1.f, BN_WET_FULL,   1.15f, true, wf_sag, wf_b, wf_l, wf_fc, wf_st);
    measure(0.f, BN_MESS_NONE, 1, 1.f, BN_WET_DRENCH, 1.15f, true, wd_sag, wd_b, wd_l, wd_fc, wd_st);
    assert(wl_sag < -0.008 && wf_sag < wl_sag && wd_sag < wf_sag);
    assert(wf_fc > wl_fc && wd_fc > wf_fc);
    assert(wd_st.moved > wf_st.moved && wf_st.moved > wl_st.moved);

    // Custom Blender .obj morph blending via build_mesh_words + box widening + zero-weight restore:
    std::vector<double> morph_xyz(pts.size() * 3);
    for (size_t i = 0; i < pts.size(); ++i) {
        morph_xyz[3 * i + 0] = pts[i][0];
        morph_xyz[3 * i + 1] = pts[i][1] + (pts[i][2] < -0.05 && pts[i][2] > -0.35 && pts[i][1] > 0.05 ? 0.07 : 0.0);
        morph_xyz[3 * i + 2] = pts[i][2] + (pts[i][2] < -0.05 && pts[i][2] > -0.35 && pts[i][1] > 0.05 ? -0.08 : 0.0);
    }
    std::vector<uint64_t> mout; uint8_t mhdr[0x80]; bngarment::MeshDeformStats mst{};
    assert(bngarment::build_mesh_words(hdr, orig, 1.0f, BN_MESS_HEAVY, 1, 0.f, BN_WET_NONE, 1.0f, true, mout, mhdr, mst, &morph_xyz));
    assert(mst.used_custom_morph && mst.moved > 20 && mst.box_widened && mst.clamped == 0);
    std::vector<uint64_t> mzero; uint8_t mzhdr[0x80]; bngarment::MeshDeformStats mzst{};
    assert(!bngarment::build_mesh_words(hdr, orig, 0.0f, BN_MESS_HEAVY, 1, 0.f, BN_WET_NONE, 1.0f, true, mzero, mzhdr, mzst, &morph_xyz));
    assert(mzero == orig && std::memcmp(mzhdr, hdr, 0x80) == 0);

    // Zero returns false with exact original bytes and header.
    std::vector<uint64_t> zout; uint8_t zhdr[0x80]; bngarment::MeshDeformStats zst{};
    assert(!bngarment::build_mesh_words(hdr, orig, 0.f, BN_MESS_NONE, 1, 0.f, BN_WET_NONE, 1.15f, true, zout, zhdr, zst));
    assert(zout == orig && std::memcmp(zhdr, hdr, 0x80) == 0);
    puts("PASS  Omogatari 3-stage pouch sculpting, wetting cling, and custom Blender morph blending");
}

static void test_pants_tint() {
    const uint32_t base_gray = 0xC8C8C8u; // Light Gray Heather Sweatpants
    auto luma = [](uint32_t rgb) {
        return int((rgb >> 16) & 0xFFu) + int((rgb >> 8) & 0xFFu) + int(rgb & 0xFFu);
    };
    const uint32_t clean  = bngarment::compute_pants_tint_rgb(base_gray, 0.f, BN_WET_NONE,   0.f, BN_MESS_NONE,  1, 1.15f);
    const uint32_t leak   = bngarment::compute_pants_tint_rgb(base_gray, 1.f, BN_WET_LEAK,   0.f, BN_MESS_NONE,  1, 1.15f);
    const uint32_t full   = bngarment::compute_pants_tint_rgb(base_gray, 1.f, BN_WET_FULL,   0.f, BN_MESS_NONE,  1, 1.15f);
    const uint32_t drench = bngarment::compute_pants_tint_rgb(base_gray, 1.f, BN_WET_DRENCH, 0.f, BN_MESS_NONE,  1, 1.15f);
    const uint32_t mess1  = bngarment::compute_pants_tint_rgb(base_gray, 0.f, BN_WET_NONE,   1.f, BN_MESS_HEAVY, 1, 1.15f);
    const uint32_t mess3  = bngarment::compute_pants_tint_rgb(base_gray, 0.f, BN_WET_NONE,   1.f, BN_MESS_BULKY, 3, 1.15f);
    const uint32_t both   = bngarment::compute_pants_tint_rgb(base_gray, 1.f, BN_WET_DRENCH, 1.f, BN_MESS_BULKY, 2, 1.15f);

    assert(clean == base_gray);
    assert(luma(leak) < luma(base_gray) && luma(full) < luma(leak) && luma(drench) < luma(full));
    assert(luma(mess1) < luma(base_gray) && luma(mess3) < luma(mess1));
    assert(luma(both) < luma(drench) && luma(both) > 120);
    puts("PASS  pants-only 0x4D36F0 tint RGB darkening curves (Leak/Full/Drench & 3-stage mess)");
}

static void test_cheek_hiding() {
    // Test BOTH +Y=back and -Y=back pants meshes with realistic two-cheek contours:
    //   - Deep vertical buttcrack valley at x=0 (cleft = 4.5 cm inward)
    //   - Prominent left/right buttcheeks around z=-0.10, x=+/-0.09
    //   - Sharp horizontal under-butt crease tucking inward around z=-0.22
    for (int sign : {1, -1}) {
        uint8_t hdr[0x80];
        const float base[3] = {-0.92f, -0.24f, -0.22f};
        const float step[3] = {1.00f / float(0xFFFFFFu), 0.48f / float(0xFFFFFFu), 0.44f / float(0xFFFFu)};
        std::vector<std::array<double, 3>> pts;
        for (int iz = 0; iz <= 30; ++iz) {
            const double z = -0.90 + 0.96 * double(iz) / 30.0;
            for (int ia = 0; ia < 32; ++ia) {
                const double ang = 2.0 * 3.14159265358979323846 * double(ia) / 32.0;
                double x = 0.185 * std::cos(ang);
                double r = 0.105 * std::sin(ang); // +r = rear, -r = front
                if (r > 0.0 && z > -0.34 && z < 0.02) {
                    const double glute_z = std::exp(-std::pow((z + 0.10) / 0.075, 2.0));
                    const double cheek_l = std::exp(-std::pow((x + 0.085) / 0.055, 2.0));
                    const double cheek_r = std::exp(-std::pow((x - 0.085) / 0.055, 2.0));
                    const double cleft   = std::exp(-std::pow(x / 0.028, 2.0));
                    const double under   = std::exp(-std::pow((z + 0.22) / 0.045, 2.0));
                    // Two defined cheeks sticking out +5.5cm, midline cleft indented -4.5cm, under-butt crease indented -4cm!
                    r += 0.055 * glute_z * (cheek_l + cheek_r) - 0.045 * glute_z * cleft - 0.040 * under;
                }
                pts.push_back({x, r * double(sign), z});
            }
        }
        write_hdr(hdr, uint32_t(pts.size()), 1u, base, step);
        std::vector<uint64_t> orig(pts.size());
        for (size_t i = 0; i < pts.size(); ++i) {
            uint32_t cl = 0;
            orig[i] = bngarment::encode_vertex(hdr, pts[i].data(), cl);
            assert(!cl);
        }

        std::vector<uint64_t> out; uint8_t out_hdr[0x80]; bngarment::MeshDeformStats st{};
        // Note rear_hint=0 -> must auto-detect +Y vs -Y purely from the gluteal cleft!
        assert(bngarment::build_mesh_words(hdr, orig, 1.0f, BN_MESS_HEAVY, 1, 0.f, BN_WET_NONE, 1.15f, true, out, out_hdr, st));

        double orig_cleft_r = 1e9, after_cleft_r = -1e9;
        double orig_cheek_r = -1e9, after_cheek_r = -1e9;
        double orig_under_r = 1e9, after_under_r = -1e9;
        for (size_t i = 0; i < pts.size(); ++i) {
            double p0[3], p1[3];
            bngarment::decode_vertex(hdr, orig[i], p0);
            bngarment::decode_vertex(out_hdr, out[i], p1);
            const double r0 = p0[1] * double(sign);
            const double r1 = p1[1] * double(sign);
            if (r0 > 0.03) {
                // Rear midline at glute height (buttcrack!)
                if (std::fabs(p0[0]) < 0.025 && std::fabs(p0[2] + 0.10) < 0.025) {
                    orig_cleft_r = std::min(orig_cleft_r, r0);
                    after_cleft_r = std::max(after_cleft_r, r1);
                }
                // Upper cheek crest at glute height (x ~ +/-0.085)
                if (std::fabs(std::fabs(p0[0]) - 0.085) < 0.025 && std::fabs(p0[2] + 0.10) < 0.025) {
                    orig_cheek_r = std::max(orig_cheek_r, r0);
                    after_cheek_r = std::max(after_cheek_r, r1);
                }
                // Under-butt crease below glutes (z ~ -0.22)
                if (std::fabs(p0[0]) < 0.07 && std::fabs(p0[2] + 0.22) < 0.025) {
                    orig_under_r = std::min(orig_under_r, r0);
                    after_under_r = std::max(after_under_r, r1);
                }
            }
        }
        // 1. Original mesh clearly had deep cleft & under-butt crease:
        assert(orig_cheek_r - orig_cleft_r > 0.05);
        assert(orig_cheek_r - orig_under_r > 0.05);
        // 2. Buttcrack is COMPLETELY bridged/hidden (midline now >= cheek crest!):
        assert(after_cleft_r >= orig_cheek_r - 0.005);
        // 3. Under-butt crease is COMPLETELY bridged/hidden (hangs straight down at/past cheek crest!):
        assert(after_under_r >= orig_cheek_r - 0.005);
        // 4. Upper cheek crests did NOT inflate into a bigger butt!
        assert(after_cheek_r - orig_cheek_r < 0.020);
    }
    puts("PASS  2-pass Cheek-Hiding Envelope Bridge erases buttcrack & under-butt crease in both +Y and -Y spaces");
}

static void test_bones_and_spring() {
    for (int i = 0; i < bngarment::kPantsBoneCount; ++i)
        assert(std::strncmp(bngarment::kPantsBones[i].name, "gm_l01_", 7) == 0);

    const float gl[3] = {-0.10f, 0.0f, -0.05f}, gr[3] = {0.10f, 0.0f, -0.05f};
    const float gp[3] = {0.0f, 0.0f, 0.0f}, gs[3] = {0.0f, 0.0f, 0.14f};
    const float gcb[3] = {0.0f, 0.13f, -0.06f}, gcf[3] = {0.0f, -0.11f, -0.04f};
    float right[3], back[3], down[3];
    bngarment::compute_pelvis_basis(gl, gr, gp, gs, true, gcb, gcf, right, back, down);

    float h_off[3], b_off[3], w_off[3], lb_off[3], rb_off[3];
    float h_sc = 1.f, b_sc = 1.f, w_sc = 1.f, lb_sc = 1.f, rb_sc = 1.f;
    const float zs[3] = {0.f, 0.f, 0.f};
    bngarment::bone_displacement(1, 1.f, BN_MESS_HEAVY, 1, 0.f, BN_WET_NONE, 1.15f, right, back, down, zs, h_off, h_sc);
    bngarment::bone_displacement(1, 1.f, BN_MESS_BULKY, 1, 0.f, BN_WET_NONE, 1.15f, right, back, down, zs, b_off, b_sc);
    bngarment::bone_displacement(0, 0.f, BN_MESS_NONE,  1, 1.f, BN_WET_DRENCH, 1.15f, right, back, down, zs, w_off, w_sc);
    bngarment::bone_displacement(2, 1.f, BN_MESS_BULKY, 1, 0.f, BN_WET_NONE, 1.15f, right, back, down, zs, lb_off, lb_sc);
    bngarment::bone_displacement(3, 1.f, BN_MESS_BULKY, 1, 0.f, BN_WET_NONE, 1.15f, right, back, down, zs, rb_off, rb_sc);
    assert(h_off[2] < b_off[2]);     // Heavy drops lower
    assert(b_off[1] > h_off[1]);     // Bulky center cleft bridges further
    assert(b_sc > h_sc && b_sc <= 1.14f);
    assert(w_off[2] < -0.020f && w_off[1] == 0.f); // Drenched crotch droop without rear bulge
    // Left & right cheek bones (pelvis_lb / rb) must NOT inflate backward or scale up — they pull INWARD to merge cheeks!
    assert(lb_off[1] == 0.f && rb_off[1] == 0.f && lb_sc == 1.f && rb_sc == 1.f);
    assert(lb_off[0] > 0.010f && rb_off[0] < -0.010f);

    bngarment::PouchSpring sp;
    float p[3] = {0.f, 0.f, 0.f}, off[3] = {};
    sp.step(p, 0.016, 1.15f, BN_MESS_HEAVY, off);
    float peak = 0.f;
    for (int i = 1; i <= 45; ++i) {
        p[2] = 0.045f * std::sin(float(i) * 0.42f);
        sp.step(p, 0.016, 1.15f, BN_MESS_HEAVY, off);
        const float mag = std::sqrt(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
        assert(mag <= 0.049f);
        peak = std::max(peak, mag);
    }
    assert(peak > 0.003f);
    puts("PASS  cheek-hiding gm_l01_* bones (zero lb/rb bloat, inward cheek merge, low pouch drop) & spring");
}

static void test_diaper_shell_and_custom_obj() {
    // 1. Built-in Diaper Shell mode works cleanly even with amount == 0 and wet == 0
    std::vector<double> P;
    for (int iz = 0; iz < 20; ++iz) {
        const double z = -0.45 + 0.48 * double(iz) / 19.0;
        for (int ia = 0; ia < 32; ++ia) {
            const double ang = 6.28318530718 * double(ia) / 32.0;
            const double x = 0.17 * std::cos(ang);
            double y = 0.11 * std::sin(ang);
            if (y > 0.0 && std::fabs(x) < 0.04 && z > -0.22 && z < -0.04) y -= 0.032; // buttcrack cleft
            P.push_back(x); P.push_back(y); P.push_back(z);
        }
    }
    std::vector<double> Q;
    bngarment::MeshDeformStats st{};
    bngarment::sculpt_pants_vertices(P, 0.f, BN_MESS_NONE, 1, 0.f, BN_WET_NONE, 1.15f, Q, st, 1, true);
    assert(st.moved > 100 && st.max_disp > 0.025f);
    // Verify cleft bridged outward and front diaper panel puffed outward
    double cleft_push = 0.0, front_puff = 0.0;
    for (size_t i = 0; i < P.size() / 3; ++i) {
        const double x = P[3 * i + 0], y = P[3 * i + 1], z = P[3 * i + 2];
        if (z > -0.20 && z < -0.08 && std::fabs(x) < 0.03 && y > 0.04)
            cleft_push = std::max(cleft_push, Q[3 * i + 1] - y);
        if (z > -0.24 && z < -0.10 && std::fabs(x) < 0.06 && y < -0.08)
            front_puff = std::max(front_puff, y - Q[3 * i + 1]);
    }
    assert(cleft_push > 0.030 && front_puff > 0.015);

    // 2. Universal arbitrary-topology diaper.obj shrinkwrap (simple closed box/capsule .obj with only 8 verts & 6 quads!)
    const char* obj_text =
        "# Sample arbitrary-topology padded diaper shell .obj\n"
        "v -0.24 -0.19  0.02\n"
        "v  0.24 -0.19  0.02\n"
        "v  0.24  0.22  0.02\n"
        "v -0.24  0.22  0.02\n"
        "v -0.22 -0.18 -0.34\n"
        "v  0.22 -0.18 -0.34\n"
        "v  0.22  0.24 -0.34\n"
        "v -0.22  0.24 -0.34\n"
        "f 1 2 6 5\n"
        "f 2 3 7 6\n"
        "f 3 4 8 7\n"
        "f 4 1 5 8\n"
        "f 5 6 7 8\n"
        "f 1 4 3 2\n";
    bngarment::CustomObjSurface surf;
    assert(bngarment::parse_obj_surface(obj_text, std::strlen(obj_text), surf));
    assert(surf.vertCount() == 8 && surf.triCount() == 12);

    std::vector<double> Qs;
    bngarment::MeshDeformStats sts{};
    assert(bngarment::project_custom_obj_onto_garment(P, surf, 1.0f, 1, Qs, sts));
    assert(sts.used_custom_surface && sts.moved > 150 && sts.max_disp > 0.03f);
    // Ensure vertices only expand outward (never collapse inward through skin!)
    for (size_t i = 0; i < P.size() / 3; ++i) {
        const double r0 = std::hypot(P[3 * i + 0], P[3 * i + 1]);
        const double r1 = std::hypot(Qs[3 * i + 0], Qs[3 * i + 1]);
        assert(r1 + 1e-4 >= r0);
    }
    puts("PASS  built-in Diaper Shell mode & universal arbitrary-topology diaper.obj shrinkwrap");
}

static void test_receiver_ipc() {
    bngarment::Receiver rx;
    BNFrame f{};
    f.who = 1; f.amount = 0.9f; f.wet_amount = 0.8f; f.intensity = 1.4f;
    f.mess_type = BN_MESS_LOOSE; f.wet_type = BN_WET_DRENCH; f.mess_stage = 3;
    f.flags = BN_FLAG_BONES | BN_FLAG_MESH | BN_FLAG_SPRING | BN_FLAG_WIDEN_BOX | BN_FLAG_TINT | BN_FLAG_DIAPER_SHELL;
    f.diag_seq = 5; f.cmd_seq = 2; f.cmd_code = BN_CMD_EQUIP_DIAPER_BASE;
    f.action_pose = 0.85f; f.action_kind = BN_ACT_MESS; f.action_pulse = 0.5f;
    rx.accept(1, f, 1000);
    assert(rx.active(1) && !rx.active(0) && rx.messType() == BN_MESS_LOOSE && rx.wetType() == BN_WET_DRENCH);
    assert(rx.messStage() == 3 && (rx.flags() & BN_FLAG_TINT) && rx.diaperShell());
    assert(rx.cmdSeq() == 2 && rx.cmdCode() == BN_CMD_EQUIP_DIAPER_BASE);
    assert(std::fabs(rx.actionPose(1) - 0.85f) < 1e-4f && rx.actionKind() == BN_ACT_MESS);
    rx.accept(-1, f, 1260);
    assert(!rx.active(1));
    puts("PASS  IPC receiver 3-stage mess, Diaper Shell, strain pose, command dispatch & expiry");
}

int main() {
    test_lane_codec();
    test_classify_garments();
    test_prominent_mess_and_wet_types();
    test_cheek_hiding();
    test_diaper_shell_and_custom_obj();
    test_pants_tint();
    test_bones_and_spring();
    test_receiver_ipc();
    return 0;
}
