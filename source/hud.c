#include "host.h"
#include <math.h>
#include <string.h>

/* ============================================================================
   GTA-Style Bottom-Left Yellow (Bladder) & Brown (Bowels) Bars +
   50% / 80% / 100% Desperation Pulse & Active 100% "HOLD IT!" Timing Minigame +
   Overflow-Falling-Out-Of-Bar + ONE BIG Drunk/High-Style Screen Splat Overlay
   (Pure native ViceHook drawImage RGBA PNGs + drawRect/drawText — zero ReShade!)
   ============================================================================ */

/* HUD palette */
#define BAR_BG         0x090D14D8u
#define BAR_BORDER     0x202A38C8u
#define WHITE          0xF8F9FFFFu
#define MUTED          0xB8C5D4FFu
#define READY_GREEN    0x6BE6A8FFu
#define ALERT_RED      0xFF5A5AFFu
#define ALERT_AMBER    0xFFB84DFFu

/* Yellow Bladder palette */
#define YEL_TRACK      0x27210CE8u
#define YEL_FILL       0xECC82CFFu
#define YEL_HIGH       0xFFE042FFu
#define YEL_SHINE      0xFFF7A8AAu
#define YEL_GLOB_OUT   0xE6C2289Au
#define YEL_GLOB_CORE  0xCFA214CCu

/* Brown Bowels palette */
#define BRN_TRACK      0x20140AE8u
#define BRN_FILL       0x8C5222FFu
#define BRN_HIGH       0xA8642BFFu
#define BRN_SHINE      0xC88A5290u
#define BRN_GLOB_OUT   0x5E3313C8u
#define BRN_GLOB_CORE  0x3D1E0AEBu

#define MAX_POUR       14

typedef struct {
    bool active;
    bool is_mess;
    float x, y, vx, vy, size, life, max_life;
} PourDrop;

typedef struct {
    bool active;
    float start_x, start_y;
    float age;
    float flight;
} BigSplatLayer;

static struct {
    bool tex_tried;
    int tex_yellow;
    int tex_brown;
    uint64_t last_ms;
    uint32_t last_seq;
    unsigned last_mask;
    int last_who;
    float burst_bar[NEED_COUNT];
    float pour_cd[NEED_COUNT];
    BigSplatLayer layer[NEED_COUNT]; /* 0 = big yellow pee splat, 1 = big brown mess splat */
    PourDrop pour[MAX_POUR];
    uint32_t rng;
} fx = {.tex_yellow = -1, .tex_brown = -1};

static uint32_t next_rng(void) {
    uint32_t x = fx.rng ? fx.rng : 0x5A17C3E1u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    fx.rng = x;
    return x;
}
static float rand01(void) {
    return (float)(next_rng() & 0xFFFFu) / 65535.0f;
}

static void ensure_textures(void) {
    if (fx.tex_tried) return;
    fx.tex_tried = true;
    fx.tex_yellow = createTexture("BathroomNeeds/fx/splat_yellow.png");
    fx.tex_brown  = createTexture("BathroomNeeds/fx/splat_brown.png");
}

static void safe_rect(float x, float y, float w, float h, uint32_t color) {
    if (w <= 0.0004f || h <= 0.0004f || !color) return;
    if (x < 0.0f) { w += x; x = 0.0f; }
    if (y < 0.0f) { h += y; y = 0.0f; }
    if (x >= 1.0f || y >= 1.0f) return;
    if (x + w > 1.0f) w = 1.0f - x;
    if (y + h > 1.0f) h = 1.0f - y;
    if (w <= 0.0004f || h <= 0.0004f) return;
    drawRect(x, y, w, h, color);
}

static void draw_blob(float cx, float cy, float rx, float ry, uint32_t color) {
    safe_rect(cx - rx * 0.68f, cy - ry,         rx * 1.36f, ry * 2.0f,  color);
    safe_rect(cx - rx,         cy - ry * 0.65f, rx * 2.0f,  ry * 1.30f, color);
    safe_rect(cx - rx * 0.86f, cy - ry * 0.86f, rx * 1.72f, ry * 1.72f, color);
}

static void clear_splats(void) {
    memset(fx.layer, 0, sizeof fx.layer);
    memset(fx.pour, 0, sizeof fx.pour);
    fx.burst_bar[0] = fx.burst_bar[1] = 0.0f;
}

static void bar_geometry(const Needs *s, float *bx, float *by, float *bw) {
    if (s->cfg.hud_pos == 1u) {
        *bx = 0.168f; *by = 0.946f; *bw = 0.138f;
    } else if (s->cfg.hud_pos == 2u) {
        *bx = 0.015f; *by = 0.728f; *bw = 0.142f;
    } else {
        *bx = 0.015f; *by = 0.946f; *bw = 0.142f;
    }
}

static void spawn_pour_drop(bool is_mess, float bx, float by, float bw) {
    for (int i = 0; i < MAX_POUR; ++i) {
        if (!fx.pour[i].active) {
            PourDrop *d = &fx.pour[i];
            d->active = true;
            d->is_mess = is_mess;
            d->x = bx + bw * (0.94f + 0.08f * rand01());
            d->y = by + (is_mess ? 0.031f : 0.019f);
            d->vx = 0.014f + 0.046f * rand01();
            d->vy = -0.028f - 0.044f * rand01();
            d->size = is_mess ? (0.0046f + 0.0032f * rand01()) : (0.0036f + 0.0024f * rand01());
            d->life = 0.0f;
            d->max_life = 0.55f + 0.35f * rand01();
            return;
        }
    }
}

static void activate_big_splat(int which, bool animate_launch, float bx, float by, float bw) {
    BigSplatLayer *L = &fx.layer[which];
    L->active = true;
    L->start_x = bx + bw * 0.92f;
    L->start_y = by + (which == BOWELS ? 0.030f : 0.018f);
    L->flight = animate_launch ? 0.34f : 0.0f;
    L->age = animate_launch ? 0.0f : 0.60f;
    if (animate_launch) fx.burst_bar[which] = 1.75f;
}

static void draw_fallback_big_splat(bool is_mess, float opacity, float scale, float ox, float oy) {
    uint32_t wash = is_mess ? 0x5A301238u : 0xE8C42834u;
    uint32_t mid  = is_mess ? 0x5E331368u : 0xE6C22858u;
    uint32_t core = is_mess ? 0x45220A72u : 0xD2A81866u;
    if (opacity < 0.50f) {
        wash = (wash & 0xFFFFFF00u) | 0x22u;
        mid  = (mid  & 0xFFFFFF00u) | 0x3Eu;
        core = (core & 0xFFFFFF00u) | 0x44u;
    }
    safe_rect(0.0f, 0.0f, 1.0f, 1.0f, wash);
    float cx = 0.50f + ox, cy = 0.50f + oy;
    float rx = 0.24f * scale, ry = 0.34f * scale;
    draw_blob(cx, cy, rx, ry, mid);
    draw_blob(cx - rx * 0.42f, cy - ry * 0.28f, rx * 0.45f, ry * 0.42f, mid);
    draw_blob(cx + rx * 0.46f, cy + ry * 0.22f, rx * 0.48f, ry * 0.44f, mid);
    draw_blob(cx, cy + ry * 0.10f, rx * 0.65f, ry * 0.65f, core);
}

static void draw_big_splat_layer(int which, float target_opacity, float dt) {
    BigSplatLayer *L = &fx.layer[which];
    if (!L->active) return;
    L->age += dt;
    bool is_mess = (which == BOWELS);

    if (L->flight > 0.001f && L->age < L->flight) {
        float t = L->age / L->flight;
        float omt = 1.0f - t;
        float ctrl_x = 0.30f;
        float ctrl_y = 0.18f;
        float x = omt * omt * L->start_x + 2.0f * omt * t * ctrl_x + t * t * 0.50f;
        float y = omt * omt * L->start_y + 2.0f * omt * t * ctrl_y + t * t * 0.50f;
        float r = 0.020f + 0.095f * t * t;
        uint32_t c_out = is_mess ? BRN_GLOB_OUT : YEL_GLOB_OUT;
        uint32_t c_in  = is_mess ? BRN_GLOB_CORE : YEL_GLOB_CORE;
        draw_blob(x, y, r / 1.777f, r, c_out);
        draw_blob(x, y, r * 0.58f / 1.777f, r * 0.62f, c_in);
        return;
    }

    float after = L->age - L->flight;
    float impact = after < 0.18f
        ? (0.42f + 0.63f * sinf((after / 0.18f) * 1.570796f))
        : (after < 0.32f ? (1.05f - 0.05f * ((after - 0.18f) / 0.14f)) : 1.0f);

    float phase = is_mess ? 1.7f : 0.0f;
    float sway_x = 0.016f * sinf(after * 1.15f + phase);
    float sway_y = 0.011f * cosf(after * 0.85f + phase);
    float breathe = 0.90f + 0.10f * sinf(after * 1.65f + phase);
    float slow_drip = fminf(0.032f, after * (is_mess ? 0.0018f : 0.0032f));

    float scale = 1.05f * impact;
    float w = scale;
    float h = scale;
    float x = 0.5f - w * 0.5f + sway_x;
    float y = 0.5f - h * 0.5f + sway_y + slow_drip;
    float op = fminf(0.94f, fmaxf(0.08f, target_opacity * breathe));

    int tex = is_mess ? fx.tex_brown : fx.tex_yellow;
    if (tex >= 0) {
        drawImage(tex, x, y, w, h, op);
    } else {
        draw_fallback_big_splat(is_mess, op, impact, sway_x, sway_y + slow_drip);
    }
}

static void step_and_draw_splats(const Needs *s, unsigned visible_stains,
                                 float bx, float by, float bw, uint64_t wall_ms) {
    float dt = 0.016f;
    if (fx.last_ms && wall_ms > fx.last_ms) {
        uint64_t diff = wall_ms - fx.last_ms;
        dt = diff > 120u ? 0.12f : (float)diff * 0.001f;
    }
    fx.last_ms = wall_ms;

    if (!s->cfg.screen_splat) {
        clear_splats();
        return;
    }
    ensure_textures();

    int who = s->prev.who;
    const Profile *p = &s->save.player[who];
    if (who != fx.last_who) {
        fx.last_who = who;
        fx.last_mask = 0;
        clear_splats();
    }

    if (visible_stains == 0) {
        if (fx.last_mask != 0) clear_splats();
        fx.last_mask = 0;
        fx.last_seq = s->splat_seq;
    } else if (s->splat_seq != fx.last_seq) {
        fx.last_seq = s->splat_seq;
        fx.last_mask = visible_stains;
        bool launch_wet = (s->splat_mask & WET) != 0;
        bool launch_mess = (s->splat_mask & SOILED) != 0;
        if (visible_stains & WET) {
            if (launch_wet || !fx.layer[BLADDER].active)
                activate_big_splat(BLADDER, launch_wet, bx, by, bw);
        } else fx.layer[BLADDER].active = false;
        if (visible_stains & SOILED) {
            if (launch_mess || !fx.layer[BOWELS].active)
                activate_big_splat(BOWELS, launch_mess, bx, by, bw);
        } else fx.layer[BOWELS].active = false;
    } else if (visible_stains != fx.last_mask) {
        fx.last_mask = visible_stains;
        if ((visible_stains & WET) && !fx.layer[BLADDER].active) activate_big_splat(BLADDER, false, bx, by, bw);
        if (!(visible_stains & WET)) fx.layer[BLADDER].active = false;
        if ((visible_stains & SOILED) && !fx.layer[BOWELS].active) activate_big_splat(BOWELS, false, bx, by, bw);
        if (!(visible_stains & SOILED)) fx.layer[BOWELS].active = false;
    }

    /* Per-bit resolution so mixing real stains + Alt+7 preview never corrupts either layer */
    WetKind wk   = (s->preview_hold & WET)    ? s->preview_wet   : ((p->stains & WET)    ? s->wet_kind[who]   : WET_NONE);
    MessKind mk  = (s->preview_hold & SOILED) ? s->preview_mess  : ((p->stains & SOILED) ? s->mess_kind[who]  : MESS_NONE);
    unsigned stg = (s->preview_hold & SOILED) ? s->preview_stage : ((p->stains & SOILED) ? s->mess_stage[who] : 1u);
    if ((visible_stains & WET) && wk == WET_NONE) wk = WET_FULL;
    if ((visible_stains & SOILED) && mk == MESS_NONE) mk = MESS_BULKY;

    float wet_op  = wk == WET_DRENCH ? 0.90f : wk == WET_FULL ? 0.68f : 0.44f;
    float mess_op = stg >= 3u ? 0.92f : stg == 2u ? 0.82f : (mk == MESS_BULKY ? 0.74f : 0.66f);

    draw_big_splat_layer(BLADDER, wet_op, dt);
    draw_big_splat_layer(BOWELS, mess_op, dt);

    for (int i = 0; i < NEED_COUNT; ++i) {
        if (fx.burst_bar[i] > 0.0f) {
            fx.burst_bar[i] -= dt;
            if (fx.burst_bar[i] < 0.0f) fx.burst_bar[i] = 0.0f;
        }
        bool spilling = p->level[i] >= 97.0 || fx.burst_bar[i] > 0.0f;
        if (spilling) {
            fx.pour_cd[i] -= dt;
            if (fx.pour_cd[i] <= 0.0f) {
                spawn_pour_drop(i == BOWELS, bx, by, bw);
                fx.pour_cd[i] = fx.burst_bar[i] > 0.0f ? 0.055f : 0.15f;
            }
        }
    }

    for (int i = 0; i < MAX_POUR; ++i) {
        PourDrop *d = &fx.pour[i];
        if (!d->active) continue;
        d->life += dt;
        if (d->life >= d->max_life || d->y > 0.995f) {
            d->active = false;
            continue;
        }
        d->vy += 0.55f * dt;
        d->x += d->vx * dt;
        d->y += d->vy * dt;
        uint32_t col = d->is_mess ? BRN_GLOB_OUT : YEL_HIGH;
        float stretch = 1.0f + fminf(1.6f, fabsf(d->vy) * 4.5f);
        draw_blob(d->x, d->y, d->size / 1.777f, d->size * stretch, col);
    }
}

static void key_name_short(unsigned vk, char *out, size_t cap) {
    if (vk >= 'A' && vk <= 'Z') snprintf(out, cap, "%c", (char)vk);
    else if (vk >= '0' && vk <= '9') snprintf(out, cap, "%c", (char)vk);
    else if (vk == 32) snprintf(out, cap, "SPACE");
    else snprintf(out, cap, "KEY");
}

/* Pulsing screen-edge distraction border at 80%+ desperation (stronger at 100%) */
static void draw_desperation_edges(const Needs *s, double bld, double bwl, uint64_t wall_ms) {
    double peak = fmax(bld, bwl);
    if (peak < 80.0) return;
    bool is_mess = bwl > bld;
    float freq = peak >= 100.0 ? 0.011f : 0.006f;
    float pulse = 0.5f + 0.5f * sinf((float)(wall_ms % 10000u) * freq);
    float strength = peak >= 100.0
        ? (0.35f + 0.45f * pulse + (s->hold.active ? (1.0f - s->hold.control * 0.01f) * 0.35f : 0.0f))
        : (0.14f + 0.16f * pulse);
    if (strength > 0.85f) strength = 0.85f;
    unsigned alpha = (unsigned)(strength * 145.0f);
    if (alpha < 12u) return;
    if (alpha > 150u) alpha = 150u;
    uint32_t rgb = is_mess ? 0x8C4A1800u : 0xE6BC1E00u;
    uint32_t edge = rgb | alpha;
    float th = peak >= 100.0 ? 0.012f : 0.006f;
    safe_rect(0.0f, 0.0f, 1.0f, th, edge);
    safe_rect(0.0f, 1.0f - th, 1.0f, th, edge);
    safe_rect(0.0f, th, th * 0.7f, 1.0f - 2.0f * th, edge);
    safe_rect(1.0f - th * 0.7f, th, th * 0.7f, 1.0f - 2.0f * th, edge);
}

/* Crisp distracting "HOLD IT!" timing minigame overlay at 100% desperation */
static void draw_hold_minigame(const Needs *s, uint64_t wall_ms) {
    const HoldGame *h = &s->hold;
    if (!h->active) return;

    float pulse = 0.5f + 0.5f * sinf((float)(wall_ms % 10000u) * 0.014f);
    const float w = 0.28f;
    const float x = 0.5f - w * 0.5f;
    const float y = 0.742f;
    const float card_h = 0.076f;

    /* Card backing & pulsing border */
    uint32_t border = h->last_result > 0 ? READY_GREEN :
                      h->last_result < 0 ? ALERT_RED :
                      (h->control < 35.0f ? ALERT_RED : ((h->need_mask & SOILED) ? BRN_HIGH : YEL_HIGH));
    if (pulse < 0.45f && h->last_result == 0) border = (border & 0xFFFFFF00u) | 0x9Au;

    safe_rect(x - 0.003f, y - 0.003f, w + 0.006f, card_h + 0.006f, border);
    safe_rect(x, y, w, card_h, 0x0A0E16E8u);

    /* Header row */
    char keybuf[12], hdr[48];
    key_name_short(s->cfg.hold_key, keybuf, sizeof keybuf);
    snprintf(hdr, sizeof hdr, "HOLD IT!  [%s]", keybuf);
    drawText(hdr, x + 0.008f, y + 0.004f, 0.0155f, WHITE, 0);

    const char *tag = h->last_result > 0 ? "HELD!" :
                      h->last_result < 0 ? "SLIPPED!" :
                      h->need_mask == (WET | SOILED) ? "BOTH 100%!" :
                      (h->need_mask & SOILED) ? "BOWELS 100%" : "BLADDER 100%";
    uint32_t tag_col = h->last_result > 0 ? READY_GREEN :
                       h->last_result < 0 ? ALERT_RED :
                       ((h->need_mask & SOILED) ? BRN_HIGH : YEL_HIGH);
    drawText(tag, x + w - 0.008f, y + 0.004f, 0.0150f, tag_col, 2);

    /* Timing track with green HOLD ZONE & sweeping white cursor */
    const float tx = x + 0.010f;
    const float tw = w - 0.020f;
    const float ty = y + 0.029f;
    const float th = 0.017f;
    safe_rect(tx, ty, tw, th, 0x1B2230F0u);

    float z0 = h->zone_pos - h->zone_width * 0.5f;
    if (z0 < 0.0f) z0 = 0.0f;
    float zw = h->zone_width;
    if (z0 + zw > 1.0f) zw = 1.0f - z0;
    safe_rect(tx + tw * z0, ty, tw * zw, th, 0x35C97AE6u);

    float cx = tx + tw * h->cursor - 0.003f;
    safe_rect(cx, ty - 0.003f, 0.006f, th + 0.006f, WHITE);

    /* Control Stability bar */
    const float sy = y + 0.055f;
    const float sh = 0.011f;
    safe_rect(tx, sy, tw, sh, 0x161B24F0u);
    float ctrl = h->control < 0.0f ? 0.0f : (h->control > 100.0f ? 100.0f : h->control);
    uint32_t ccol = ctrl > 55.0f ? READY_GREEN : ctrl > 28.0f ? ALERT_AMBER : ALERT_RED;
    if (ctrl > 0.0f) safe_rect(tx, sy, tw * (ctrl * 0.01f), sh, ccol);
    /* Decaying max-control fatigue marker */
    float mcap = h->max_control * 0.01f;
    if (mcap > 0.05f && mcap < 0.99f) {
        safe_rect(tx + tw * mcap - 0.0012f, sy - 0.002f, 0.0024f, sh + 0.004f, 0xFFFFFFA0u);
    }
}

static const char *stain_label(const Needs *s, int who, unsigned mask, char *buf, size_t cap) {
    const Profile *p = &s->save.player[who];
    MessKind mk = (s->preview_hold & SOILED) ? s->preview_mess : ((p->stains & SOILED) ? s->mess_kind[who] : MESS_NONE);
    WetKind wk  = (s->preview_hold & WET)    ? s->preview_wet  : ((p->stains & WET)    ? s->wet_kind[who]  : WET_NONE);
    if ((mask & SOILED) && mk == MESS_NONE) mk = MESS_BULKY;
    if ((mask & WET) && wk == WET_NONE) wk = WET_FULL;

    if (s->preview_hold && !p->stains) {
        if (mask == (WET | SOILED)) snprintf(buf, cap, "Prev: Both");
        else if (mask & SOILED) snprintf(buf, cap, s->preview_stage >= 3u ? "Prev: Overloaded" : "Prev: %s", mess_type_name(mk));
        else snprintf(buf, cap, "Prev: %s", wet_type_name(wk));
        return buf;
    }
    if (mask == (WET | SOILED)) {
        const char *m = mk == MESS_HEAVY ? "heavy" : mk == MESS_LOOSE ? "loose" : "bulky";
        snprintf(buf, cap, "Soaked + %s", m);
        return buf;
    }
    if (mask & SOILED) {
        unsigned stg = (s->preview_hold & SOILED) ? s->preview_stage : s->mess_stage[who];
        if (stg >= 3u) return "Overloaded";
        if (stg == 2u) return "Double mess";
        return mess_type_name(mk);
    }
    if (mask & WET) return wet_type_name(wk);
    return NULL;
}

static int debuff_penalty_pct(const Needs *s, int who, unsigned real_stains) {
    if (!s->cfg.accident_debuff) return 0;
    const Profile *pr = &s->save.player[who];
    double bld = pr->level[BLADDER];
    double bwl = pr->level[BOWELS];
    double peak = fmax(bld, bwl);
    int pct = 0;
    if (peak >= 100.0) {
        pct += (bwl >= 100.0 ? 17 : 14);
        if (bld >= 100.0 && bwl >= 100.0) pct += 3;
    } else if (peak >= 80.0) {
        pct += (bwl >= 80.0 ? 10 : 7);
        if (bld >= 80.0 && bwl >= 80.0) pct += 2;
    }
    if (real_stains & WET) {
        WetKind wk = s->wet_kind[who];
        pct += wk == WET_DRENCH ? 12 : wk == WET_FULL ? 8 : 5;
    }
    if (real_stains & SOILED) {
        unsigned stg = s->mess_stage[who];
        pct += stg >= 3u ? 22 : stg == 2u ? 17 : 12;
    }
    return pct > 26 ? 26 : pct;
}

void render(const Needs *s, uint64_t wall_ms, bool menu_open) {
    int who = s->prev.who;
    const Profile *p = &s->save.player[who];
    double peak = fmax(p->level[0], p->level[1]);
    const Nearby *n = &s->nearest;
    bool usable = s->prev.on_foot && n->inside;
    unsigned visible_stains = p->stains | s->preview_hold;

    float bx, by, bw;
    bar_geometry(s, &bx, &by, &bw);

    if (!s->cfg.screen_splat) {
        clear_splats();
        fx.last_mask = 0;
    } else if (!menu_open && (visible_stains || peak >= 97.0 || fx.burst_bar[0] > 0.0f || fx.burst_bar[1] > 0.0f)) {
        step_and_draw_splats(s, visible_stains, bx, by, bw, wall_ms);
    } else if (!visible_stains && fx.last_mask != 0) {
        clear_splats();
        fx.last_mask = 0;
    }

    if (!menu_open && !s->visit.active) {
        if (!visible_stains && peak >= 80.0)
            draw_desperation_edges(s, p->level[BLADDER], p->level[BOWELS], wall_ms);
        if (s->hold.active)
            draw_hold_minigame(s, wall_ms);
    }

    if (!s->cfg.always_show && !s->reveal_ms && !s->visit.active &&
        !visible_stains && peak < 50 && !usable && !s->hold.active) return;

    char buf[80], stbuf[48], pctbuf[12];
    const char *status = stain_label(s, who, visible_stains, stbuf, sizeof stbuf);
    if (!status) {
        status = s->hold.active ? "HOLD IT!" :
                 peak >= 100 ? "Overflowing!" :
                 peak >= 80 ? "Desperate!" : peak >= 50 ? "Getting full" : "All good";
    }
    if (peak >= 100 && s->cfg.grace_sec && !s->cfg.minigame && !s->visit.active && !visible_stains) {
        unsigned elapsed = p->full_ms[0] > p->full_ms[1] ? p->full_ms[0] : p->full_ms[1];
        unsigned sec = elapsed / 1000;
        snprintf(buf, sizeof buf, "Hold on %us", sec < s->cfg.grace_sec ? s->cfg.grace_sec - sec : 0);
        status = buf;
    }

    float pulse = 0.5f + 0.5f * sinf((float)(wall_ms % 10000u) * (peak >= 80 ? 0.012f : 0.007f));
    uint32_t st_col = (visible_stains & SOILED) ? BRN_HIGH :
                      (visible_stains & WET)    ? YEL_HIGH :
                      peak >= 100               ? ALERT_RED :
                      peak >= 80                ? YEL_HIGH : WHITE;

    /* Sleek Health/Stamina-style bar backing docked bottom-left */
    const float bar_h = 0.0085f;
    const float y_hdr = by - 0.002f;
    const float y_bld = by + 0.0155f;
    const float y_bwl = by + 0.0270f;
    safe_rect(bx - 0.004f, by - 0.004f, bw + 0.036f, 0.044f, BAR_BG);
    safe_rect(bx - 0.004f, by - 0.004f, bw + 0.036f, 0.0014f, peak >= 80 ? st_col : BAR_BORDER);

    drawText(player_name(who), bx, y_hdr, 0.0135f, WHITE, 0);
    drawText(status, bx + bw + 0.028f, y_hdr, 0.0135f, st_col, 2);

    /* ---- Bar 1: BLADDER (Yellow) ---- */
    float bld_frac = (float)(p->level[BLADDER] * 0.01);
    if (fx.burst_bar[BLADDER] > 0.0f) bld_frac = 1.0f;
    safe_rect(bx, y_bld, bw, bar_h, YEL_TRACK);
    if (bld_frac > 0.0f) {
        bool over = p->level[BLADDER] >= 98.0 || fx.burst_bar[BLADDER] > 0.0f;
        bool hot = p->level[BLADDER] >= 80.0;
        float bulge = over ? (0.004f + 0.003f * pulse) : (hot ? 0.0018f * pulse : 0.0f);
        uint32_t col = (over || p->level[BLADDER] >= 50.0) ? YEL_HIGH : YEL_FILL;
        safe_rect(bx, y_bld, bw * bld_frac + bulge, bar_h + (over ? 0.0016f : 0.0f), col);
        safe_rect(bx, y_bld, bw * bld_frac + bulge, 0.0020f, YEL_SHINE);
    }
    snprintf(pctbuf, sizeof pctbuf, "%d%%", percent(p->level[BLADDER]));
    drawText(pctbuf, bx + bw + 0.028f, y_bld - 0.0035f, 0.0125f, YEL_HIGH, 2);

    /* ---- Bar 2: BOWELS (Brown) ---- */
    float bwl_frac = (float)(p->level[BOWELS] * 0.01);
    if (fx.burst_bar[BOWELS] > 0.0f) bwl_frac = 1.0f;
    safe_rect(bx, y_bwl, bw, bar_h, BRN_TRACK);
    if (bwl_frac > 0.0f) {
        bool over = p->level[BOWELS] >= 98.0 || fx.burst_bar[BOWELS] > 0.0f;
        bool hot = p->level[BOWELS] >= 80.0;
        float bulge = over ? (0.004f + 0.003f * pulse) : (hot ? 0.0018f * pulse : 0.0f);
        uint32_t col = (over || p->level[BOWELS] >= 50.0) ? BRN_HIGH : BRN_FILL;
        safe_rect(bx, y_bwl, bw * bwl_frac + bulge, bar_h + (over ? 0.0016f : 0.0f), col);
        safe_rect(bx, y_bwl, bw * bwl_frac + bulge, 0.0020f, BRN_SHINE);
    }
    snprintf(pctbuf, sizeof pctbuf, "%d%%", percent(p->level[BOWELS]));
    drawText(pctbuf, bx + bw + 0.028f, y_bwl - 0.0035f, 0.0125f, BRN_SHINE, 2);

    /* ---- Compact Side Strip ---- */
    float sx = bx + bw + 0.038f;
    if (sx + 0.14f > 0.99f) sx = bx;

    if (s->visit.active) {
        const Visit *v = &s->visit;
        float fraction = v->duration ? (float)v->ms / (float)v->duration : 1.0f;
        safe_rect(sx, by - 0.004f, 0.138f, 0.044f, BAR_BG);
        drawText(v->wash ? "Washing up" : v->both ? "Using restroom" : "Quick leak",
                 sx + 0.006f, by + 0.001f, 0.0135f, WHITE, 0);
        snprintf(buf, sizeof buf, "%us", (v->duration - v->ms + 999) / 1000);
        drawText(buf, sx + 0.132f, by + 0.001f, 0.0135f, READY_GREEN, 2);
        safe_rect(sx + 0.006f, by + 0.024f, 0.126f, 0.007f, BAR_BORDER);
        if (fraction > 0.0f) safe_rect(sx + 0.006f, by + 0.024f, 0.126f * fraction, 0.007f, READY_GREEN);
        return;
    }

    int debuff_pct = debuff_penalty_pct(s, who, p->stains);
    bool show_side = usable || debuff_pct > 0 || (n->id >= 0 && (peak >= 50 || visible_stains || n->inside || s->confirm >= 0));
    if (!show_side) return;

    safe_rect(sx, by - 0.004f, 0.155f, 0.044f, BAR_BG);
    if (debuff_pct > 0) {
        snprintf(buf, sizeof buf, "DEBUFF: -%d%% SPD", debuff_pct);
        drawText(buf, sx + 0.006f, by + 0.001f, 0.0130f,
                 (visible_stains & SOILED) ? BRN_HIGH : YEL_HIGH, 0);
    } else if (n->id >= 0) {
        drawText(n->place, sx + 0.006f, by + 0.001f, 0.0130f, WHITE, 0);
    }

    const char *mark = s->cfg.mark_key == 33 ? "PgUp" : "Mark";
    const char *use  = s->cfg.use_key == 34 ? "PgDn" : "Use";
    if (s->confirm >= 0 && s->confirm_ms) {
        snprintf(buf, sizeof buf, "Tap %s to forget", mark);
    } else if (usable) {
        snprintf(buf, sizeof buf, "%s %s", use,
                 s->prev.fixture == WASH ? "Wash up" : s->prev.fixture == URINAL ? "Quick leak" : "Use restroom");
    } else if (n->id >= 0 && n->inside) {
        snprintf(buf, sizeof buf, "Hop out on foot");
    } else if (n->id >= 0) {
        if (n->meters >= 1000) snprintf(buf, sizeof buf, "%s %.1fkm", n->direction, n->meters / 1000);
        else snprintf(buf, sizeof buf, "%s %.0fm (%s)", n->direction, n->meters, n->place);
    } else {
        snprintf(buf, sizeof buf, "Alt+Bksp clean");
    }
    drawText(buf, sx + 0.006f, by + 0.019f, 0.0125f, usable ? READY_GREEN : MUTED, 0);
}
