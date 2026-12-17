#ifndef BATHROOM_VISUAL_LINK_H
#define BATHROOM_VISUAL_LINK_H
#include <stdint.h>
#include <string.h>

/* Shared local-process IPC between BathroomNeeds.asi and the optional
   Kerosene 0.12.1-alpha+bn6 garment deformation build.
   Zero ReShade, zero screen overlays, zero global ped wetness, zero body-fat enlargement. */

enum {
    BN_FLAG_BONES        = 1u << 0, /* Localized rear/crotch gm_l01_* bone deformation */
    BN_FLAG_MESH         = 1u << 1, /* Localized pants 0x4042 vertex deformation */
    BN_FLAG_WIDEN_BOX    = 1u << 2, /* Expand pants quantization header box (+0x60/+0x70) */
    BN_FLAG_SPRING       = 1u << 3, /* Weighted damped-spring motion during animations */
    BN_FLAG_DIAG         = 1u << 4, /* Verbose diagnostics to ViceHook.log */
    BN_FLAG_TINT         = 1u << 5, /* Pants-only material darkening via 0x4d36f0 tiletint */
    BN_FLAG_DIAPER_SHELL = 1u << 6  /* Padded diaper shell / custom diaper.obj shrinkwrap even while clean */
};

typedef enum {
    BN_MESS_NONE  = 0,
    BN_MESS_HEAVY = 1, /* Low-slung heavy downward pouch sag & tight hip-to-seat pull folds */
    BN_MESS_BULKY = 2, /* Wide, unmistakable asymmetric multi-lobe blowout below the glutes */
    BN_MESS_LOOSE = 3  /* Soft, low pooling droop extending into upper-rear & inner thighs */
} BNMessType;

typedef enum {
    BN_WET_NONE   = 0,
    BN_WET_LEAK   = 1, /* Stage 1: localized crotch damp dip + light pants-only darkening */
    BN_WET_FULL   = 2, /* Stage 2: wet crotch droop, thigh cling creases + medium pants darkening */
    BN_WET_DRENCH = 3  /* Stage 3: heavy soaked leg drag + deep pants-only darkening */
} BNWetType;

typedef enum {
    BN_CMD_NONE              = 0,
    BN_CMD_EQUIP_HERO        = 1, /* Equip Showcase Light Gray Sweatpants (Jason/Lucia) */
    BN_CMD_EXPORT_OBJ        = 2, /* Export currently worn pants LOD0 vertices to .obj */
    BN_CMD_RELOAD_MORPH      = 3, /* Reload custom Blender .obj morph or diaper.obj shrinkwrap */
    BN_CMD_EQUIP_DIAPER_BASE = 4  /* Equip smooth white full-coverage bottoms for diaper shell / diaper.obj */
} BNCmdCode;

typedef enum {
    BN_ACT_NONE = 0,
    BN_ACT_HOLD = 1, /* 100% desperation slight tuck / restless knees-in posture */
    BN_ACT_PEE  = 2, /* Wetting release slight knee bend & hip drop */
    BN_ACT_MESS = 3  /* Messing release squat/hunch & rhythmic pushing shudder */
} BNActionKind;

typedef struct BNFrame {
    int32_t who;         /* 0 = Jason, 1 = Lucia, -1 = none */
    float amount;        /* 0.0 .. 1.0 progressive messing deformation */
    float wet_amount;    /* 0.0 .. 1.0 progressive wetting garment cling & darkening */
    float intensity;     /* 0.0 .. 2.0 user strength scale (default 1.15) */
    uint32_t mess_type;  /* BNMessType (0..3) */
    uint32_t wet_type;   /* BNWetType (0..3) */
    uint32_t mess_stage; /* 1 = initial/standard, 2 = heavy/double, 3 = overloaded */
    uint32_t flags;      /* BN_FLAG_* bitmask */
    uint32_t diag_seq;   /* Monotonic counter requesting a one-shot diagnostic dump */
    uint32_t cmd_seq;    /* Monotonic counter for one-shot Kerosene commands */
    uint32_t cmd_code;   /* BNCmdCode */
    float action_pose;   /* 0.0 .. 1.0 procedural squat/hunch/strain posture weight */
    uint32_t action_kind;/* BNActionKind (0..3) */
    float action_pulse;  /* -1.0 .. +1.0 rhythmic pushing/shudder wave */
} BNFrame;

typedef struct BNTelemetry {
    int32_t bone_status;         /* 0 idle, 1 active, -1 pose hook unavailable, -2 no gm_l01 bones */
    int32_t mesh_status;         /* 0 idle, 1 active, 2 custom morph, 3 custom diaper.obj shrinkwrap */
    int32_t tint_status;         /* 0 idle, 1 pants-only darkened, -1 unsupported, -2 no tint layer */
    uint32_t bone_count;         /* Bound lower-rear/crotch gm_l01_* bone count */
    uint32_t mesh_lods;          /* Modified LOD count on active pants piece */
    uint32_t mesh_verts_moved;   /* Vertices moved on highest LOD */
    uint32_t mesh_verts_clamped; /* Vertices clamped to original box on highest LOD */
    uint64_t mesh_piece_id;      /* FNV-1a ID of currently targeted pants mesh */
} BNTelemetry;

static inline float bn_clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

static inline float bn_effective_amount(const BNFrame *f, int actor) {
    if (!f || actor < 0 || actor > 1 || actor != f->who) return 0.f;
    if (!(f->amount > 0.f) || !(f->intensity > 0.f)) return 0.f;
    if (!(f->flags & (BN_FLAG_BONES | BN_FLAG_MESH | BN_FLAG_TINT))) return 0.f;
    return bn_clampf(f->amount, 0.f, 1.f);
}

static inline float bn_effective_wet(const BNFrame *f, int actor) {
    if (!f || actor < 0 || actor > 1 || actor != f->who) return 0.f;
    if (!(f->wet_amount > 0.f) || !(f->intensity > 0.f)) return 0.f;
    if (!(f->flags & (BN_FLAG_BONES | BN_FLAG_MESH | BN_FLAG_TINT))) return 0.f;
    return bn_clampf(f->wet_amount, 0.f, 1.f);
}

static inline float bn_effective_intensity(const BNFrame *f) {
    if (!f || !(f->intensity > 0.f)) return 0.f;
    return bn_clampf(f->intensity, 0.f, 2.0f);
}

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
typedef struct BNChannel {
    uint64_t stamp, kero;
    uint32_t revision;
    uint32_t pad;
    BNFrame frame;
    BNTelemetry tel;
} BNChannel;

#define BN_TAG 0x08424150u
static HANDLE bn_mapping, bn_mutex;
static BNChannel *bn_channel;

static inline void bn_close(void) {
    if (bn_channel) UnmapViewOfFile(bn_channel);
    if (bn_mapping) CloseHandle(bn_mapping);
    if (bn_mutex) CloseHandle(bn_mutex);
    bn_channel = NULL;
    bn_mapping = bn_mutex = NULL;
}

static inline BNChannel *bn_lock(void) {
    if (!bn_channel) {
        wchar_t name[84];
        swprintf(name, 84, L"Local\\BathroomVisual08_%lu_gate", (unsigned long)GetCurrentProcessId());
        bn_mutex = CreateMutexW(NULL, FALSE, name);
        swprintf(name, 84, L"Local\\BathroomVisual08_%lu", (unsigned long)GetCurrentProcessId());
        bn_mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(BNChannel), name);
        if (bn_mapping) bn_channel = (BNChannel *)MapViewOfFile(bn_mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(BNChannel));
        if (!bn_channel || !bn_mutex) { bn_close(); return NULL; }
    }
    DWORD rc = WaitForSingleObject(bn_mutex, 0);
    if (rc != WAIT_OBJECT_0 && rc != WAIT_ABANDONED) return NULL;
    if (rc == WAIT_ABANDONED || bn_channel->revision != BN_TAG) {
        memset(bn_channel, 0, sizeof *bn_channel);
        bn_channel->revision = BN_TAG;
    }
    return bn_channel;
}

static inline void bn_unlock(void) { ReleaseMutex(bn_mutex); }

static inline int bn_read(BNFrame *out, const BNTelemetry *tel, int expiry) {
    BNChannel *c = bn_lock();
    if (!c) return -1;
    uint64_t now = GetTickCount64();
    c->kero = now;
    if (tel) c->tel = *tel;
    int ok = c->stamp && now - c->stamp <= (uint64_t)expiry;
    if (ok && out) *out = c->frame;
    bn_unlock();
    return ok;
}
#endif
#endif
