#include "tracking.h"
#include <math.h>

/* All global PED::*WETNESS* natives have been permanently REMOVED (live testing in 1.0.2.1
   confirmed they soak the entire character model, head to toe).
   Pants-only wet/mess darkening runs strictly on the equipped pants material slot via
   the verified 0x4D36F0 tiletint path (built-in standalone engine for stock Kerosene OR
   optional Shape/Kerosene.asi companion) — zero wet head/shirt/skin, zero ReShade. */
#define ENTITY_EXISTS   UINT64_C(0xD1F0E9882BD42914) /* ENTITY::DOES_ENTITY_EXIST */
#define DIRT_ZONE_SET   UINT64_C(0x5599F0AA2537F0C7) /* PERSCHAR::_SET_PERSCHAR_DIRT_ZONE_LEVEL */
#define DIRT_ZONE_RESET UINT64_C(0x1BEBB141206D576B) /* PERSCHAR::_RESET_SPECIFIC_PERSCHAR_DIRT_ZONE_BY_HASH */
#define MOVE_RATE_SET   UINT64_C(0x5AF5C62EF7A407F0) /* PED::SET_PED_MOVE_RATE_OVERRIDE (verified in Kerosene) */
#define STAMINA_DEP_SET UINT64_C(0x7A276DB410A5C2DD) /* PED::_SET_STAMINA_DEPLETION_MULTIPLIER (verified in natives.h) */
#define CAM_SHAKE       UINT64_C(0xAFADFAD6264CE4B9) /* CAM::SHAKE_GAMEPLAY_CAM (verified 1.0.2.1 with JOLT_SHAKE) */
#define SHAKE_JOLT      0x08C64645u                  /* joaat("jolt_shake") */
#define ZONE_LOWER      0x186C51D3u                  /* joaat("lowerzone") */
#define CHAR_JASON      0x072B3FF4u
#define CHAR_LUCIA      0xD058819Fu

static struct {
    bool known, active, debug;
    bool can_dirt_zone, can_dirt_reset, can_move_rate, can_stamina_dep, can_cam_shake;
    bool dirt_applied, debuff_applied;
    int who, kero_live, dirt_who;
    int last_dirt_step, last_stam_step;
    uint32_t sent_diag, sent_cmd, sent_cmd_code;
    uint64_t last_idle;
    Ref actor;
    unsigned prior;
    BNTelemetry tel;
    char report[144];
} fx;

static inline void push_f32(float v) {
    uint32_t bits = 0;
    memcpy(&bits, &v, sizeof bits);
    nativePush64((uint64_t)bits);
}

static bool ped_exists(Ref ped) {
    if (!(ped.a | ped.b)) return false;
    begin_entity(ENTITY_EXISTS, ped);
    return (uint32_t)nativeCall()[0] != 0;
}

static uint32_t char_hash_for(int who) {
    return who == JASON ? CHAR_JASON : CHAR_LUCIA;
}

static void format_report(int live, const BNTelemetry *t) {
    if (live <= 0) {
        snprintf(fx.report, sizeof fx.report, "Garment engine unavailable (needs 1.0.2.1)");
        return;
    }
    char bones[32], mesh[44], tint[28];
    if (t->bone_status > 0) snprintf(bones, sizeof bones, "Bones(%u)", t->bone_count);
    else if (t->bone_status == -1) snprintf(bones, sizeof bones, "Bones skipped");
    else if (t->bone_status == -2) snprintf(bones, sizeof bones, "Bones none");
    else snprintf(bones, sizeof bones, "Bones ready");

    if (t->mesh_status == 3) snprintf(mesh, sizeof mesh, "DiaperOBJ(%uv)", t->mesh_verts_moved);
    else if (t->mesh_status == 2) snprintf(mesh, sizeof mesh, "Morph(%uv)", t->mesh_verts_moved);
    else if (t->mesh_status > 0) snprintf(mesh, sizeof mesh, "Mesh(%uL %uv)", t->mesh_lods, t->mesh_verts_moved);
    else if (t->mesh_status == -1) snprintf(mesh, sizeof mesh, "Mesh unreadable");
    else if (t->mesh_status == -2) snprintf(mesh, sizeof mesh, "No pants mesh");
    else if (t->mesh_status == -3) snprintf(mesh, sizeof mesh, "Mesh guarded");
    else snprintf(mesh, sizeof mesh, "Mesh ready");

    if (t->tint_status > 0) snprintf(tint, sizeof tint, "Tint on");
    else if (t->tint_status == -2) snprintf(tint, sizeof tint, "Tint n/a");
    else if (t->tint_status == -1) snprintf(tint, sizeof tint, "Tint off");
    else snprintf(tint, sizeof tint, "Tint ready");

    if (live == 2)
        snprintf(fx.report, sizeof fx.report, "%s | %s | %s (Standalone)", bones, mesh, tint);
    else
        snprintf(fx.report, sizeof fx.report, "%s | %s | %s", bones, mesh, tint);
}

static bool transmit(const BNFrame *frame) {
    BNTelemetry tel = {0};
    int live = visual_write(frame, &tel);
    if (live < 0) return false;
    bool changed = live != fx.kero_live || memcmp(&tel, &fx.tel, sizeof tel) != 0;
    fx.kero_live = live;
    fx.tel = tel;
    if (changed) {
        format_report(live, &tel);
        if (fx.debug) logLine(fx.report);
    }
    return true;
}

static void clear_lower_dirt(void) {
    if (!fx.dirt_applied) return;
    uint32_t ch = char_hash_for(fx.dirt_who);
    if (fx.can_dirt_reset) {
        nativeInit(DIRT_ZONE_RESET);
        nativePush64(ch);
        nativePush64(ZONE_LOWER);
        nativeCall();
    } else if (fx.can_dirt_zone) {
        nativeInit(DIRT_ZONE_SET);
        nativePush64(ch);
        nativePush64(ZONE_LOWER);
        push_f32(0.0f);
        nativeCall();
    }
    fx.dirt_applied = false;
    fx.last_dirt_step = -1;
}

static void clear_movement_debuff(Ref ped) {
    if (!fx.debuff_applied) return;
    if (ped_exists(ped)) {
        if (fx.can_move_rate) {
            begin_entity(MOVE_RATE_SET, ped);
            push_f32(1.0f);
            nativeCall();
        }
        if (fx.can_stamina_dep) {
            begin_entity(STAMINA_DEP_SET, ped);
            push_f32(1.0f);
            nativeCall();
        }
    }
    fx.debuff_applied = false;
    fx.last_stam_step = -1;
}

static void apply_movement_debuff(const Needs *s, Ref ped, unsigned saved_stains, int who) {
    if (!s->cfg.accident_debuff || !(ped.a | ped.b) || who < 0 || who >= PLAYERS) {
        clear_movement_debuff(ped);
        return;
    }
    const Profile *pr = &s->save.player[who];
    double bld = pr->level[BLADDER];
    double bwl = pr->level[BOWELS];
    double peak = fmax(bld, bwl);

    float penalty = 0.0f;
    float stam_mult = 1.0f;

    /* Escalating desperation strain (50% mild stamina, 80% noticeable drag, 100% heavy clenching) */
    if (peak >= 100.0) {
        penalty += (bwl >= 100.0 ? 0.17f : 0.14f);
        if (bld >= 100.0 && bwl >= 100.0) penalty += 0.03f;
        stam_mult += 0.65f;
    } else if (peak >= 80.0) {
        penalty += (bwl >= 80.0 ? 0.10f : 0.07f);
        if (bld >= 80.0 && bwl >= 80.0) penalty += 0.02f;
        stam_mult += (bwl >= 80.0 ? 0.42f : 0.35f);
    } else if (peak >= 50.0) {
        stam_mult += 0.12f;
    }

    /* Post-accident soggy/heavy stain drag */
    if (saved_stains & WET) {
        WetKind wk = s->wet_kind[who];
        penalty += wk == WET_DRENCH ? 0.12f : wk == WET_FULL ? 0.08f : 0.05f;
        stam_mult += wk == WET_DRENCH ? 0.40f : wk == WET_FULL ? 0.25f : 0.15f;
    }
    if (saved_stains & SOILED) {
        unsigned stg = s->mess_stage[who];
        penalty += stg >= 3u ? 0.22f : stg == 2u ? 0.17f : 0.12f;
        stam_mult += stg >= 3u ? 0.75f : stg == 2u ? 0.55f : 0.35f;
    }

    /* Involuntary stumble/halt during peak active accident release so the character visibly stops to go */
    bool peak_release = false;
    if (s->scene.running && !s->scene.preview) {
        uint32_t age = s->prev.ms - s->scene.start;
        if (age >= 120u && age <= 3100u) {
            float stop_p = is_wet_cue(s->scene.kind) ? 0.52f : 0.74f;
            if (stop_p > penalty) penalty = stop_p;
            stam_mult += 0.45f;
            peak_release = true;
        }
    }

    if (penalty <= 0.0f && stam_mult <= 1.001f) {
        clear_movement_debuff(ped);
        return;
    }
    float max_pen = peak_release ? 0.76f : 0.26f;
    if (penalty > max_pen) penalty = max_pen;
    if (stam_mult > 1.95f) stam_mult = 1.95f;

    if (fx.can_move_rate && penalty > 0.0f) {
        begin_entity(MOVE_RATE_SET, ped);
        push_f32(1.0f - penalty);
        nativeCall();
    } else if (fx.can_move_rate && fx.debuff_applied) {
        begin_entity(MOVE_RATE_SET, ped);
        push_f32(1.0f);
        nativeCall();
    }
    int stam_step = (int)(stam_mult * 20.0f + 0.5f);
    if (fx.can_stamina_dep && (!fx.debuff_applied || stam_step != fx.last_stam_step)) {
        begin_entity(STAMINA_DEP_SET, ped);
        push_f32(stam_mult);
        nativeCall();
        fx.last_stam_step = stam_step;
    }
    fx.debuff_applied = fx.can_move_rate || fx.can_stamina_dep;
}

static void apply_experimental_dirt(const Config *cfg, int who,
                                    float wet, WetKind wtype, float mess, MessKind mtype) {
    float mess_dirt = mtype == MESS_LOOSE ? 0.92f : mtype == MESS_BULKY ? 0.82f : 0.70f;
    float wet_dirt = wtype == WET_DRENCH ? 0.42f : wtype == WET_FULL ? 0.30f : 0.16f;
    float dirt = fmaxf(mtype != MESS_NONE ? mess * mess_dirt : 0.0f,
                       wtype != WET_NONE ? wet * wet_dirt : 0.0f);
    if (cfg->lower_dirt_zone && fx.can_dirt_zone && dirt > 0.01f) {
        if (fx.dirt_applied && fx.dirt_who != who) clear_lower_dirt();
        int step = (int)(dirt * 20.0f + 0.5f);
        if (!fx.dirt_applied || fx.dirt_who != who || step != fx.last_dirt_step) {
            nativeInit(DIRT_ZONE_SET);
            nativePush64(char_hash_for(who));
            nativePush64(ZONE_LOWER);
            push_f32(dirt);
            nativeCall();
            fx.dirt_applied = true;
            fx.dirt_who = who;
            fx.last_dirt_step = step;
        }
    } else if (fx.dirt_applied) {
        clear_lower_dirt();
    }
}

const char *clothes_status(void) { return fx.report; }

void clothes_clear_debuff(void) {
    if (fx.debuff_applied) clear_movement_debuff(fx.actor);
}

void clothes_clear(uint64_t now) {
    if (fx.dirt_applied) clear_lower_dirt();
    if (!fx.active && fx.last_idle && now - fx.last_idle < 450) return;
    fx.last_idle = now;
    visual_set_ped(0, 0);
    BNFrame blank = {
        .who = -1,
        .diag_seq = fx.sent_diag,
        .cmd_seq = fx.sent_cmd,
        .cmd_code = fx.sent_cmd_code
    };
    transmit(&blank);
    fx.active = false;
}

void clothes_init(const Config *cfg) {
    memset(&fx, 0, sizeof fx);
    fx.debug = cfg->debug;
    fx.kero_live = -1;
    fx.last_dirt_step = -1;
    fx.last_stam_step = -1;
    strcpy(fx.report, "Garment engine ready");
    fx.can_dirt_zone = nativeExists(DIRT_ZONE_SET);
    fx.can_dirt_reset = nativeExists(DIRT_ZONE_RESET);
    fx.can_move_rate = nativeExists(MOVE_RATE_SET);
    fx.can_stamina_dep = nativeExists(STAMINA_DEP_SET);
    fx.can_cam_shake = nativeExists(CAM_SHAKE);
    clothes_clear(0);
    logLine("Bathroom Needs 0.8.1 | Standalone garment engine + Diaper Shell/OBJ + strain pose active.");
}

static bool same_actor(const Sample *p, Ref ped) {
    return fx.known && fx.who == p->who && fx.actor.a == ped.a && fx.actor.b == ped.b;
}
static bool event(Cue c) { return is_accident_cue(c); }
static void cancel_scene(Needs *s) { memset(&s->scene, 0, sizeof s->scene); }

static const char *preview_label(const Needs *s) {
    if (!s->preview_hold) return "Off";
    if (s->preview_hold == (WET | SOILED)) return "Both";
    if (s->preview_hold & SOILED) return s->preview_stage >= 3u ? "Overloaded" : mess_type_name(s->preview_mess);
    return wet_type_name(s->preview_wet);
}

void clothes_sample(Needs *s, Ref ped, bool menu, Action button) {
    const Sample *p = &s->prev;
    if (button == INSTANT_CLEAN) {
        cancel_scene(s);
        clear_lower_dirt();
        clear_movement_debuff((ped.a | ped.b) ? ped : fx.actor);
        fx.active = true; /* force immediate clean frame transmit */
    }
    if (button == VISUAL_STATUS) {
        snprintf(s->notice, sizeof s->notice, "%.96s | %d%% | Prev: %.24s",
                 clothes_status(), s->cfg.deform_strength, preview_label(s));
        logLine(s->notice);
        char detail[240];
        snprintf(detail, sizeof detail,
                 "Bathroom Needs 0.8.1 diag | mesh=%d bones=%d spring=%d widen=%d tint=%d diaper=%d splat=%d debuff=%d piece=%016llX clamped=%u",
                 s->cfg.garment_mesh, s->cfg.garment_bones, s->cfg.garment_spring,
                 s->cfg.mesh_widen_box, s->cfg.pants_tint, s->cfg.diaper_mode, s->cfg.screen_splat, s->cfg.accident_debuff,
                 (unsigned long long)fx.tel.mesh_piece_id, fx.tel.mesh_verts_clamped);
        logLine(detail);
    }
    if (!p->active || !(ped.a | ped.b)) {
        cancel_scene(s);
        clear_movement_debuff(fx.actor);
        fx.known = false;
        return;
    }
    unsigned saved = s->save.player[p->who].stains;
    if (!same_actor(p, ped)) {
        cancel_scene(s);
        if (fx.dirt_applied) clear_lower_dirt();
        if (fx.debuff_applied) clear_movement_debuff(fx.actor);
        fx.actor = ped;
        fx.known = true;
        fx.who = p->who;
        fx.prior = event(s->cue) && !s->preview_requested ? 0 : saved;
    }
    if (s->scene.running && p->ms - s->scene.start >= 7200) cancel_scene(s);
    if (s->visit.active || s->cue == CLEANED) {
        cancel_scene(s);
        if (s->cue == CLEANED) {
            clear_lower_dirt();
            clear_movement_debuff(ped);
        }
    } else if (event(s->cue)) {
        MessKind keep_mess = s->scene.mess;
        WetKind keep_wet = s->scene.wet;
        s->scene.preview = s->preview_requested;
        s->scene.kind = s->cue;
        s->scene.before = s->scene.preview ? saved : fx.prior;
        s->scene.mess = s->scene.preview ? keep_mess : s->mess_kind[p->who];
        s->scene.wet = s->scene.preview ? keep_wet : s->wet_kind[p->who];
        s->scene.queued = true;
        s->scene.running = false;
    }
    fx.prior = saved;

    /* Desperation spasm / 100% minigame slip camera jolt */
    if (s->jolt_amp > 0.0f && !menu && fx.can_cam_shake && s->cfg.screen_splat) {
        float amp = s->jolt_amp > 0.85f ? 0.85f : s->jolt_amp;
        nativeInit(CAM_SHAKE);
        nativePush64(SHAKE_JOLT);
        push_f32(amp);
        nativeCall();
    }

    if (s->scene.queued) {
        if (menu) { s->cue = QUIET; return; }
        s->scene.queued = false;
        s->scene.running = true;
        s->scene.start = p->ms;
        s->cue = s->scene.kind;
        if (fx.can_cam_shake && s->cfg.screen_splat) {
            float amp = (s->scene.kind == GOT_DRENCH || s->scene.kind == GOT_OVERLOAD || s->scene.kind == GOT_BOTH)
                        ? 0.62f : (s->scene.kind == GOT_LEAK ? 0.34f : 0.46f);
            nativeInit(CAM_SHAKE);
            nativePush64(SHAKE_JOLT);
            push_f32(amp);
            nativeCall();
        }
        if (fx.debug) logLine(s->scene.preview ? "Bathroom Needs | Preview started." :
                                                 "Bathroom Needs | Accident started.");
    }
    if (!(saved | s->preview_hold) && !s->scene.running && !s->scene.queued) {
        clear_lower_dirt();
    }
    /* Apply desperation / stain movement & stamina strain (clears cleanly below 50% or in vehicles) */
    if (p->on_foot && !s->visit.active) {
        apply_movement_debuff(s, ped, saved, p->who);
    } else {
        clear_movement_debuff(ped);
    }
}

bool clothes_wanted(const Needs *s) {
    const Sample *p = &s->prev;
    if (!p->active || !p->on_foot) return false;
    return s->scene.running || s->scene.queued || s->save.player[p->who].stains ||
           s->preview_hold != 0 || s->cfg.diaper_mode || s->hold.active ||
           visual_busy() || s->diag_seq != fx.sent_diag || s->cmd_seq != fx.sent_cmd;
}

static float ease(uint32_t t, uint32_t begin, uint32_t end) {
    if (t <= begin) return 0.0f;
    if (t >= end) return 1.0f;
    float x = (float)(t - begin) / (float)(end - begin);
    return x * x * (3.0f - 2.0f * x);
}

void clothes_frame(const Needs *s, Ref ped, uint32_t game_ms, uint64_t wall_ms) {
    const Sample *p = &s->prev;
    if (!same_actor(p, ped) || !clothes_wanted(s)) {
        clothes_clear(wall_ms);
        return;
    }
    unsigned saved = s->save.player[p->who].stains;
    unsigned mask = s->scene.queued ? s->scene.before : (saved | s->preview_hold);
    float wet = (mask & WET) != 0 ? 1.0f : 0.0f;
    float mess = (mask & SOILED) != 0 ? 1.0f : 0.0f;

    MessKind mtype = (s->preview_hold & SOILED) ? s->preview_mess :
                     (saved & SOILED) ? s->mess_kind[p->who] : MESS_NONE;
    WetKind wtype = (s->preview_hold & WET) ? s->preview_wet :
                    (saved & WET) ? s->wet_kind[p->who] : WET_NONE;
    unsigned stage = (s->preview_hold & SOILED) ? s->preview_stage :
                     (saved & SOILED) ? s->mess_stage[p->who] : 1u;

    /* Compute procedural going/strain posture (squat + hunched torso + rhythmic contractions) */
    float act_pose = 0.0f;
    uint32_t act_kind = BN_ACT_NONE;
    float act_pulse = 0.0f;

    uint32_t age = game_ms - s->scene.start;
    if (s->scene.running && age < 7200) {
        if (!(s->scene.before & SOILED) && !is_wet_cue(s->scene.kind)) {
            mess = (s->preview_hold & SOILED) ? 1.0f : (0.46f * ease(age, 550, 1450) + 0.54f * ease(age, 1650, 2750));
            if (mtype == MESS_NONE) mtype = s->scene.mess != MESS_NONE ? s->scene.mess : MESS_BULKY;
        }
        if (!(s->scene.before & WET) && !is_mess_cue(s->scene.kind)) {
            wet = (s->preview_hold & WET) ? 1.0f : ease(age, 250, 2100);
            if (wtype == WET_NONE) wtype = s->scene.wet != WET_NONE ? s->scene.wet : WET_FULL;
        }
        if (s->scene.preview) {
            float fade = 1.0f - ease(age, 6500, 7150);
            if (!((saved | s->preview_hold) & WET)) wet *= fade;
            if (!((saved | s->preview_hold) & SOILED)) mess *= fade;
        }
        if (s->cfg.gestures && age < 4400) {
            float up = ease(age, 60, 480);
            float dn = 1.0f - ease(age, 3150, 4300);
            act_pose = up * dn;
            act_kind = is_wet_cue(s->scene.kind) ? BN_ACT_PEE : BN_ACT_MESS;
            float sec = (float)age * 0.001f;
            /* Synced multi-wave straining pulse during release */
            act_pulse = sinf(sec * 5.6f) * 0.72f + sinf(sec * 11.8f) * 0.28f;
        }
    } else if (s->hold.active && s->cfg.gestures) {
        float urg = 1.0f - (s->hold.control * 0.01f);
        if (urg < 0.0f) urg = 0.0f;
        if (urg > 1.0f) urg = 1.0f;
        act_pose = 0.35f + 0.55f * urg;
        act_kind = BN_ACT_HOLD;
        act_pulse = sinf((float)(wall_ms % 60000u) * 0.0065f);
    }

    if (mess > 0.f && mtype == MESS_NONE) mtype = MESS_BULKY;
    if (wet > 0.f && wtype == WET_NONE) wtype = WET_FULL;
    if (stage < 1u) stage = 1u;

    uint32_t flags = 0;
    if (s->cfg.garment_bones) flags |= BN_FLAG_BONES;
    if (s->cfg.garment_mesh) flags |= BN_FLAG_MESH;
    if (s->cfg.garment_spring) flags |= BN_FLAG_SPRING;
    if (s->cfg.mesh_widen_box) flags |= BN_FLAG_WIDEN_BOX;
    if (s->cfg.pants_tint) flags |= BN_FLAG_TINT;
    if (s->cfg.diaper_mode) flags |= BN_FLAG_DIAPER_SHELL;
    if (s->cfg.debug) flags |= BN_FLAG_DIAG;

    BNFrame packet = {
        .who = p->who,
        .amount = mess,
        .wet_amount = wet,
        .intensity = (float)s->cfg.deform_strength * 0.01f,
        .mess_type = (uint32_t)mtype,
        .wet_type = (uint32_t)wtype,
        .mess_stage = stage,
        .flags = flags,
        .diag_seq = s->diag_seq,
        .cmd_seq = s->cmd_seq,
        .cmd_code = s->cmd_code,
        .action_pose = act_pose,
        .action_kind = act_kind,
        .action_pulse = act_pulse
    };
    visual_set_ped(ped.a, ped.b);
    if (transmit(&packet)) {
        fx.sent_diag = s->diag_seq;
        fx.sent_cmd = s->cmd_seq;
        fx.sent_cmd_code = s->cmd_code;
        fx.active = (mess > 0.0f || wet > 0.0f || s->cfg.diaper_mode || act_pose > 0.0f || visual_busy());
    }

    apply_experimental_dirt(&s->cfg, p->who, wet, wtype, mess, mtype);
    apply_movement_debuff(s, ped, saved, p->who);
}
