#ifndef BATHROOM_NEEDS_H
#define BATHROOM_NEEDS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { JASON=0, LUCIA, PLAYERS, MAX_SPOTS=128, PUBLIC_COUNT=3 };
enum { BLADDER=0, BOWELS, NEED_COUNT };
enum { WET=1, SOILED=2 };
typedef enum { MESS_NONE=0, MESS_HEAVY=1, MESS_BULKY=2, MESS_LOOSE=3 } MessKind;
typedef enum { WET_NONE=0, WET_LEAK=1, WET_FULL=2, WET_DRENCH=3 } WetKind;
typedef enum {
    NO_ACTION, MARK, USE_BOTH, USE_BLADDER, TOGGLE_HUD, PAUSE_SIM, ACCIDENT,
    LOG_MEAL, LOG_DRINK, PREVIEW, SHAPE_DOWN, SHAPE_UP, HIDE_METERS, PREVIEW_WET, VISUAL_STATUS,
    TOGGLE_PREVIEW, CLEAR_PREVIEW, INSTANT_CLEAN, ACCIDENT_WET, CYCLE_MESS_TYPE, CYCLE_WET_TYPE,
    EQUIP_HERO_PANTS, EQUIP_DIAPER_BASE, EXPORT_PANTS_OBJ, RELOAD_MORPH,
    TOGGLE_MESH, TOGGLE_BONES, TOGGLE_SPRING, TOGGLE_WIDEN_BOX,
    TOGGLE_PANTS_TINT, TOGGLE_LOWER_DIRT, TOGGLE_DIAPER_MODE, DIAG_DUMP,
    CYCLE_HUD_POS, TOGGLE_SCREEN_SPLAT, TOGGLE_DEBUFF,
    TOGGLE_MINIGAME, HOLD_TAP
} Action;
typedef enum {
    QUIET=-1, B50, G50, B80, G80, B100, G100,
    GOT_LEAK, GOT_WET, GOT_DRENCH, GOT_SOILED, GOT_OVERLOAD, GOT_BOTH,
    RELIEF, CLEANED, LINE_COUNT
} Cue;
static inline bool is_wet_cue(Cue c) { return c==GOT_LEAK || c==GOT_WET || c==GOT_DRENCH; }
static inline bool is_mess_cue(Cue c) { return c==GOT_SOILED || c==GOT_OVERLOAD; }
static inline bool is_accident_cue(Cue c) { return c>=GOT_LEAK && c<=GOT_BOTH; }
typedef enum { NONE, TOILET, PORTABLE, URINAL, STALL, WASH } Fixture;
typedef enum { NO_ITEM, MEAL, SNACK, DRINK, COFFEE, SHAKE } Serving;
typedef struct { float x, y, z; } Vec;
typedef struct {
    double level[NEED_COUNT];
    uint32_t full_ms[NEED_COUNT];
    unsigned stains;
} Profile;
typedef struct {
    Profile player[PLAYERS];
    unsigned count;
    Vec spots[MAX_SPOTS];
} Save;
typedef struct {
    unsigned minutes[NEED_COUNT], grace_sec;
    bool always_show, public_areas, camera;
    unsigned mark_key, use_key, accident_key, wet_accident_key, hold_key;
    bool watch_items, watch_stats, watch_fixtures, debug;
    int deform_strength;      /* 0..200 percent (default 115) */
    unsigned mess_pref;       /* 0 auto, 1 heavy, 2 bulky, 3 loose */
    unsigned wet_pref;        /* 0 auto, 1 leak, 2 full, 3 drench */
    bool garment_mesh;        /* Localized pants 0x4042 vertex deformation */
    bool garment_bones;       /* Localized rear/crotch gm_l01_* bone deformation */
    bool garment_spring;      /* Weighted damped-spring motion during animations */
    bool mesh_widen_box;      /* Expand pants quantization header box for bold rear volume */
    bool pants_tint;          /* Pants-only material darkening via 0x4d36f0 (zero global wetness!) */
    bool lower_dirt_zone;     /* Experimental: native PERSCHAR lowerzone dirt (OFF by default) */
    bool diaper_mode;         /* Padded Diaper Shell / custom diaper.obj shrinkwrap even while clean */
    unsigned hud_pos;         /* 0 = below Health/Stamina, 1 = right of Health/Stamina, 2 = above radar */
    bool screen_splat;        /* Bar overfill + falling globs + screen splat debuff */
    bool accident_debuff;     /* Gentle reversible movement/stamina debuff while desperate, wet, or messy */
    bool minigame;            /* Active 100% Hold-It timing minigame (default ON) */
    bool foley, immersive, hide_meters;
    bool subtitles, gestures;
    unsigned preview_key, preview_toggle_key, clean_key;
} Config;
typedef struct {
    bool active, on_foot;
    int who;
    Vec pos;
    uint32_t ms;
    Fixture fixture;
    unsigned portions[SHAKE+1];
} Sample;
typedef struct {
    int id;
    bool inside;
    float meters;
    char place[40], direction[4];
} Nearby;
typedef struct {
    bool active, both, wash;
    int spot;
    Vec start;
    uint32_t ms, duration;
} Visit;
typedef struct {
    bool active;
    unsigned need_mask;       /* WET (bit 0) = bladder at 100%, SOILED (bit 1) = bowels at 100% */
    float control;            /* 0.0 .. 100.0 remaining hold stability */
    float max_control;        /* starts 100.0, decays over time so you still must reach a bathroom */
    float cursor;             /* 0.0 .. 1.0 sweeping marker position */
    float cursor_dir;         /* +1.0 or -1.0 */
    float cursor_speed;       /* sweeps per second */
    float zone_pos;           /* 0.16 .. 0.84 center of green hold zone */
    float zone_width;         /* width of green hold zone (tightens each wave) */
    unsigned hits;            /* successful holds in current crisis */
    unsigned misses;          /* missed/panic taps in current crisis */
    int last_result;          /* 0 none, +1 held, -1 slipped */
    uint32_t result_ms;       /* remaining flash time for HELD! / SLIPPED! */
    uint32_t jolt_ms;         /* countdown to next cramp camera jolt */
    uint32_t rng;             /* deterministic PRNG for shifting target zone */
    uint64_t last_wall_ms;    /* frame-rate cursor update timestamp */
} HoldGame;
typedef struct {
    Config cfg;
    Save save;
    Sample prev;
    Nearby nearest;
    Visit visit;
    HoldGame hold;
    int confirm, last_who;
    uint32_t confirm_ms, reveal_ms, dirty_ms, spasm_ms;
    bool paused, dirty, flush, preview_requested, menu_open;
    float jolt_amp;           /* one-shot desperation/minigame camera jolt amplitude (>0 triggers JOLT_SHAKE) */
    MessKind mess_kind[PLAYERS];
    WetKind wet_kind[PLAYERS];
    unsigned mess_stage[PLAYERS];     /* 1 = standard, 2 = double mess, 3 = overloaded */
    unsigned intake_solid[PLAYERS];
    unsigned intake_liquid[PLAYERS];
    unsigned preview_mode;            /* 0 off, 1..8 cycling all wet & mess looks */
    unsigned preview_hold;
    MessKind preview_mess;
    WetKind preview_wet;
    unsigned preview_stage;
    uint32_t diag_seq;
    uint32_t cmd_seq;
    uint32_t cmd_code;
    uint32_t splat_seq;               /* Increments each time bar overfills / accident bursts onto screen */
    unsigned splat_mask;              /* WET | SOILED bitmask of most recent burst */
    Cue cue;
    struct {
        bool running, queued, preview;
        Cue kind;
        uint32_t start;
        unsigned before;
        MessKind mess;
        WetKind wet;
    } scene;
    char notice[160];
} Needs;

void needs_init(Needs *s);
void needs_step(Needs *s, Sample p, Action button);
void needs_hold_frame(Needs *s, uint64_t wall_ms, bool menu_open);
bool valid_pos(Vec v);
bool read_state(FILE *f, Save *out);
bool write_state(FILE *f, const Save *data);
int percent(double level);
const char *player_name(int who);
const char *mess_type_name(MessKind k);
const char *wet_type_name(WetKind k);
#endif
