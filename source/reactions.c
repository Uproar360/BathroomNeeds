#include "tracking.h"
#include "dialogue.h"
#include <math.h>

/* Speech and scenario conditions are queried only while an event is pending.
   Uses verified GTA VI 1.0.2.1 Group 0 (Stand) scenarios from Kerosene animations_data.inc.
   Requests finite scenarios without clearing unrelated tasks; releases only confirmed own idles. */
#define TALKING      UINT64_C(0xA05C61368D6F8DCA)
#define CONVERSATION UINT64_C(0x0FE6A1905D353621)
#define PHONE        UINT64_C(0x7D0DA88AD501AD08)
#define CINEMA       UINT64_C(0xCE552407408387F8)
#define STANDING     UINT64_C(0x1070FE7F53D6DAC1)
#define SCENARIO     UINT64_C(0x7F07AEBCA854B5CF)
#define INTERACTION  UINT64_C(0x0742F4121381B7F0)
#define START        UINT64_C(0xEDD6EAB0ADB4ABC9)
#define WANTED       UINT64_C(0xF6740262543ACD06)
#define ENT_AIR      UINT64_C(0xB68DFF497791C813)
#define CLIMBING     UINT64_C(0xB74019DCAC1734B0)
#define FALLING      UINT64_C(0x0E3B205C046D5EFD)
#define RAGDOLL      UINT64_C(0xA7E3A4AAB81B1688)
#define SWIM         UINT64_C(0xED6A4B3D621CD89C)
#define GET_IN       UINT64_C(0xA8DDB87144F9D4D4)
#define GET_UP       UINT64_C(0x0D0FF113D58B1E2A)
#define ACTION_MODE  UINT64_C(0x2F7A08BAFF18CB97)
#define IN_MELEE     UINT64_C(0xE152AEA6B1DF64D3)
#define IN_COMBAT    UINT64_C(0x9959D871B7A60E03)
#define IN_PAIN      UINT64_C(0xD91829BF21492ADE)
#define USING_IDLE   UINT64_C(0xA837DD93CB2953EE)
#define EXITING      UINT64_C(0xFF376882F3C34D19)
#define LEAVE_IDLE   UINT64_C(0xE9500D321E10C3ED)
#define COUNT_OF(a) (sizeof(a)/sizeof(a[0]))

static const uint64_t conditions[]={WANTED,ENT_AIR,CLIMBING,FALLING,RAGDOLL,SWIM,GET_IN,GET_UP,ACTION_MODE,IN_MELEE,IN_PAIN};

/* Verified 1.0.2.1 Stand scenarios (from Kerosene animations_data.inc) */
static const uint32_t wait_idle1  = 0x27800188u; /* Wait (Female, Male) #1 */
static const uint32_t wait_idle2  = 0xC6315488u; /* Wait (Female, Male) #2 */
static const uint32_t stressed    = 0x151CCB19u; /* Stressed (Female, Male) */
static const uint32_t ill         = 0xCEAEE720u; /* Ill (Female, Male) */
static const uint32_t spent       = 0xCFC20DF1u; /* Exhausted (Female, Male) */
static const uint32_t tweak_male  = 0x5FD414D0u; /* Tweak (Male) — frantic restless fidget */
static const uint32_t pee_male    = 0xA1FE7ED0u; /* Pee (Male) — urinal/quick-leak visit */
static const uint32_t wash_female = 0x1F808E07u; /* Mirror Oversink (Female) — sink wash-up */
static const uint32_t wash_tall   = 0x9A394245u; /* Mirror Tall (Female, Male) — sink wash-up */

static struct {
    bool speech_ok, motion_ok, active, pending, gesture, playing, stationary, preview;
    bool visit_anim;
    int who;
    Ref ped;
    Cue line;
    uint32_t since, last, last_sample, stationary_at, remind, stain_idle_at, subtitle_at, anim_at;
    bool acted, confirmed, foley, staged;
    unsigned variations, anim_toggle;
    uint32_t own_idle, duration;
    const char *caption;
    unsigned takes[PLAYERS][LINE_COUNT];
} r;

void react_init(void) {
    memset(&r,0,sizeof r);
    r.speech_ok=nativeExists(TALKING) && nativeExists(CONVERSATION) && nativeExists(PHONE) && nativeExists(CINEMA);
    r.motion_ok=r.speech_ok && nativeExists(STANDING) && nativeExists(SCENARIO) &&
                nativeExists(INTERACTION) && nativeExists(START) && nativeExists(IN_COMBAT) &&
                nativeExists(USING_IDLE) && nativeExists(EXITING) && nativeExists(LEAVE_IDLE);
    for (unsigned i=0;i<COUNT_OF(conditions);i++)
        if (!nativeExists(conditions[i])) r.motion_ok=false;
    if (!r.speech_ok) logLine("Bathroom Needs | Speech checks unavailable. Subtitles only.");
    else if (!r.motion_ok) logLine("Bathroom Needs | Scenario checks unavailable. Gestures disabled.");
}
static bool ped_test(Ref ped,uint64_t n,bool flag) {
    begin_entity(n,ped);
    if (flag) nativePush64(0);
    return (uint32_t)nativeCall()[0]!=0;
}
static bool interrupted(Ref ped) {
    if (!r.speech_ok) return false;
    nativeInit(CINEMA);
    if ((uint32_t)nativeCall()[0]) return true;
    nativeInit(CONVERSATION);
    nativePush64(0);
    if ((uint32_t)nativeCall()[0]) return true;
    return ped_test(ped,TALKING,false) || ped_test(ped,PHONE,true);
}
static bool available(Ref ped,bool starting) {
    if (!ped_test(ped,STANDING,false) || (starting && ped_test(ped,SCENARIO,true)) ||
        ped_test(ped,INTERACTION,true)) return false;
    for (unsigned i=0;i<COUNT_OF(conditions);i++) if (ped_test(ped,conditions[i],false)) return false;
    begin_entity(IN_COMBAT,ped);
    nativePush64(0); nativePush64(0);
    return (uint32_t)nativeCall()[0]==0;
}
static uint32_t idle_for(Cue line, int who, unsigned toggle) {
    switch (line) {
    case B70: return (toggle & 1u) ? wait_idle2 : wait_idle1;
    case G70: return (toggle & 1u) ? stressed : wait_idle2;
    case B90: return stressed;
    case B100: return (who == JASON && (toggle & 1u)) ? tweak_male : stressed;
    case GOT_LEAK: case GOT_WET: case GOT_DRENCH: return stressed;
    case G90: case G100: case GOT_SOILED: case GOT_OVERLOAD: case GOT_BOTH: return ill;
    case RELIEF: case CLEANED: return spent;
    default: return 0;
    }
}
static void start_scenario(Ref ped, uint32_t scene, unsigned duration, uint32_t t) {
    if (!scene) return;
    if (duration < 1500) duration = 1500;
    if (duration > 4000) duration = 4000;
    r.own_idle=scene;
    r.duration=duration;
    r.confirmed=false;
    r.acted=true;
    r.anim_at=t;
    begin_entity(START,ped);
    nativePush64(scene);
    nativePush64(duration);
    nativePush64(1);
    nativePush64(0);
    nativePush64(0xBF800000u); /* -1.0f, default radius */
    nativePush64(0);
    nativeCall();
}
static void gesture(Ref ped, Cue line, uint32_t t) {
    uint32_t scene=idle_for(line, r.who, r.anim_toggle++);
    if (!scene) return;
    unsigned duration=1750;
    if (line==B70 || line==G70) duration=1650;
    else if (line==RELIEF || line==CLEANED) duration=1800;
    else if (line==B90 || line==G90 || line==B100 || line==G100) duration=2150;
    else if (line==GOT_LEAK) duration=2250;
    else if (line==GOT_WET) duration=2900;
    else if (line==GOT_DRENCH) duration=3500;
    else if (line==GOT_SOILED || line==GOT_OVERLOAD || line==GOT_BOTH) duration=4000;
    start_scenario(ped, scene, duration, t);
}
static void release_own_idle(Ref ped) {
    if (!r.own_idle) return;
    uint32_t scene = r.own_idle;
    r.own_idle = 0;
    begin_entity(USING_IDLE, ped);
    nativePush64(scene);
    if (!(uint32_t)nativeCall()[0]) return;
    if (ped_test(ped, EXITING, true) || interrupted(ped) || !available(ped, false)) return;
    begin_entity(LEAVE_IDLE, ped);
    nativePush64(1); nativePush64(0);
    nativeCall();
}
/* Only own an idle if it starts within 1 s and the same scenario hash
   stays active continuously. Give up on a different task or unsafe state. */
static void check_idle(Ref ped,uint32_t t,bool onfoot) {
    if (!r.own_idle) return;
    uint32_t elapsed=t-r.anim_at;
    if (!onfoot || elapsed>r.duration+1500 || (!r.confirmed && elapsed>1000)) {
        r.own_idle=0;
        return;
    }
    begin_entity(USING_IDLE,ped);
    nativePush64(r.own_idle);
    if (!(uint32_t)nativeCall()[0]) {
        if (r.confirmed || ped_test(ped,SCENARIO,true)) r.own_idle=0;
        return;
    }
    r.confirmed=true;
    if (elapsed<r.duration+350) return;
    r.own_idle=0;
    if (ped_test(ped,EXITING,true) || interrupted(ped) || !available(ped,false)) return;
    begin_entity(LEAVE_IDLE,ped);
    nativePush64(1); nativePush64(0);
    nativeCall();
}
static void clear_queued(void) {
    r.pending=r.gesture=r.stationary=r.preview=r.foley=r.staged=false;
}
static void enqueue(Cue line,bool preview,const Config *c,uint32_t t) {
    clear_queued();
    r.since=r.remind=t;
    r.line=line;
    r.preview=preview;
    r.staged=is_accident_cue(line);
    r.foley=r.staged && c->foley && r.speech_ok;
    r.pending=c->subtitles || (c->voices && r.speech_ok);
    r.gesture=c->gestures && r.motion_ok && idle_for(line, r.who, r.anim_toggle)!=0;
}
static void speak(const Config *c,uint32_t t) {
    int index=(int)(r.takes[r.who][r.line]++ % (unsigned)VOICE_TAKES);
    const char *name=clips[r.line];
    bool ok=false;
    if (c->voices && r.speech_ok) ok=voice_play(r.who,name,index+1);
    if (c->debug || (c->voices && r.speech_ok && !ok)) {
        char buf[144];
        snprintf(buf,sizeof buf,"Bathroom Needs | Voice %c/%s%d.wav %s",
                 r.who==JASON?'a':'b',name,index+1,ok ? "started" : "silent, busy or missing");
        logLine(buf);
    }
    r.caption=c->subtitles ? scripts[r.line][r.who*VOICE_TAKES+index] : NULL;
    r.subtitle_at=t;
    r.pending=false;
    r.playing=true;
    r.last=t;
}
static void try_idle(const Needs *s,Ref ped,uint32_t t,uint32_t wait) {
    const Sample *p=&s->prev;
    if (!r.gesture) return;
    if (!p->on_foot || (r.acted && t-r.anim_at<3200) || !available(ped,true)) {
        r.stationary=false; return;
    }
    if (!r.stationary) { r.stationary=true; r.stationary_at=t; }
    if (t-r.stationary_at<wait) return;
    gesture(ped,r.line,t);
    r.gesture=false;
    if (s->cfg.debug) logLine("Bathroom Needs | Timed standing reaction requested.");
}
static const char *foley_prefix_for(const Needs *s) {
    if (is_wet_cue(r.line)) {
        WetKind wk=s->scene.wet!=WET_NONE ? s->scene.wet : s->wet_kind[r.who];
        if (wk==WET_LEAK || r.line==GOT_LEAK) return "wet_leak";
        if (wk==WET_DRENCH || r.line==GOT_DRENCH) return "wet_drench";
        return "wet_full";
    }
    MessKind mk=s->scene.mess!=MESS_NONE ? s->scene.mess : s->mess_kind[r.who];
    if (mk==MESS_HEAVY) return "accident_heavy";
    if (mk==MESS_LOOSE) return "accident_loose";
    return "accident_bulky";
}
static void sequence(const Needs *s,Ref ped,uint32_t t,bool menu) {
    uint32_t age=t-s->scene.start;
    if (age>1700) r.gesture=false;
    if (age>1350) r.foley=false;
    if (age>5200) r.pending=false;
    if (!r.gesture && !r.foley && !r.pending) return;
    if (menu || interrupted(ped)) { r.stationary=false; return; }
    try_idle(s,ped,t,180);
    if (r.foley && age>=550) {
        r.foley=false;
        unsigned var=1u+(r.variations++%2u);
        const char *pfx=foley_prefix_for(s);
        bool played=play_foley_named(pfx,var);
        if (s->cfg.debug) logLine(played ? "Bathroom Needs | Accident sound started." :
                                         "Bathroom Needs | Accident sound unavailable or busy.");
    }
    if (r.pending && age>=2900 && (!r.playing || t-r.last>=3200)) speak(&s->cfg,t);
}
void react_sample(const Needs *s,Ref ped,bool hide,bool menu,bool preview) {
    const Sample *p=&s->prev;
    uint32_t t=p->ms;
    if (!p->active || hide || !(ped.a|ped.b)) {
        clear_queued();
        r.own_idle=0;
        r.visit_anim=false;
        r.active=false;
        r.caption=NULL;
        return;
    }
    if (!r.active || r.who!=p->who || r.ped.a!=ped.a || r.ped.b!=ped.b || t-r.last_sample>3000) {
        clear_queued();
        r.own_idle=0;
        r.visit_anim=false;
        r.active=true;
        r.caption=NULL;
        r.ped=ped;
        r.who=p->who;
        r.playing=r.acted=false;
        r.remind=r.stain_idle_at=t;
    }
    r.last_sample=t;
    check_idle(ped,t,p->on_foot);
    if (r.caption && t-r.subtitle_at>=3600) r.caption=NULL;

    /* Restroom & sink wash-up visit animations (verified 1.0.2.1 Stand scenarios) */
    if (s->visit.active) {
        clear_queued();
        r.caption=NULL;
        if (!r.visit_anim) {
            r.visit_anim = true;
            if (!s->visit.wash && !s->visit.both && s->cfg.foley && r.speech_ok && !menu && !interrupted(ped)) {
                play_foley_named("wet_full", 1);
            }
            if (s->cfg.gestures && r.motion_ok && p->on_foot && !menu &&
                !interrupted(ped) && available(ped,true)) {
                uint32_t vscene = 0;
                if (s->visit.wash) vscene = (r.who == LUCIA) ? wash_female : wash_tall;
                else if (!s->visit.both && r.who == JASON) vscene = pee_male;
                else vscene = wait_idle1;
                start_scenario(ped, vscene, s->visit.duration, t);
            }
        }
        return;
    } else if (r.visit_anim) {
        r.visit_anim = false;
        release_own_idle(ped);
    }

    const Profile *a=&s->save.player[p->who];
    unsigned worst=a->level[BOWELS]>=a->level[BLADDER] ? BOWELS : BLADDER;
    if (s->scene.queued) { clear_queued(); r.caption=NULL; return; }
    if (r.staged && !s->scene.running) clear_queued();
    if (s->scene.running) {
        if (s->cue==s->scene.kind) {
            r.caption=NULL;
            enqueue(s->scene.kind,preview,&s->cfg,t);
        }
        if (r.staged) {
            sequence(s,ped,t,menu);
            return;
        }
    }
    else if (s->cue!=QUIET) enqueue(s->cue,preview,&s->cfg,t);
    else if (a->level[worst]>=90) {
        if (!r.pending && !r.gesture && t-r.remind>=45000) {
            Cue reminder=(Cue)((a->level[worst]>=100 ? B100 : B90)+worst);
            enqueue(reminder,false,&s->cfg,t);
        }
    } else {
        r.remind=t;
        /* Subtle periodic embarrassed/uncomfortable idle while walking around stained */
        if (a->stains && s->cfg.gestures && r.motion_ok && !r.pending && !r.gesture &&
            !r.own_idle && p->on_foot && !menu && t - r.stain_idle_at >= 32000) {
            r.stain_idle_at = t;
            if (!interrupted(ped) && available(ped, true)) {
                uint32_t sscene = (a->stains & SOILED)
                    ? ((r.anim_toggle++ & 1u) ? ill : spent)
                    : stressed;
                start_scenario(ped, sscene, 2100, t);
            }
        }
    }
    if (!r.pending && !r.gesture) return;
    if (t-r.since>8500) { clear_queued(); return; }
    if (menu || interrupted(ped)) { r.stationary=false; return; }
    if (r.pending) {
        /* Rising urgency and accidents can supersede a low warning, but
           allow the last short line to finish. No queue of old complaints. */
        uint32_t gap=r.preview || r.line>=B100 ? 3200 : 6500;
        if (r.playing && t-r.last<gap) return;
        speak(&s->cfg,t);
    }
    uint32_t wait_ms = (r.line >= B90 && r.line <= G100) ? 280u : 420u;
    try_idle(s,ped,t,wait_ms);
}
void draw_subtitle(const Needs *s) {
    if (!r.caption || !s->cfg.subtitles || !s->prev.active || s->prev.who!=r.who) return;
    float w=.043f+.0054f*(float)strlen(r.caption);
    if (w > 0.86f) w = 0.86f;
    drawRect(.5f-w*.5f,.842f,w,.043f,0x0C1420D8u);
    drawText(r.caption,.5f,.851f,.0195f,0xFCFAF2FFu,1);
}
