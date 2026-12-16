#include "needs.h"
#include "visual_link.h"
#include <math.h>
#include <string.h>

/* Selected and rounded community map points from GTA VI Landmarks Data,
   gtadb.org and contributors via Kerosene, CC BY 4.0. See CREDITS.txt. */
static const struct { Vec pos; const char *name; } areas[PUBLIC_COUNT] = {
    {{ 629.6f, -2078.8f, 0}, "Gloriana Key"},     /* L1874 */
    {{2033.9f,  1436.2f, 0}, "Washington Beach"}, /* L1862 */
    {{-2800.1f, 6233.1f, 0}, "Lummox County"}     /* L3907 */
};
static const float spot_radius = 1.75f;

static float squared(Vec a, Vec b, bool flat) {
    float x=a.x-b.x, y=a.y-b.y, z=flat ? 0 : a.z-b.z;
    return x*x+y*y+z*z;
}
bool valid_pos(Vec p) {
    return isfinite(p.x) && isfinite(p.y) && isfinite(p.z)
        && fabsf(p.x)<50000 && fabsf(p.y)<50000 && fabsf(p.z)<10000
        && (p.x!=0 || p.y!=0 || p.z!=0);
}
int percent(double value) {
    if (value>=100) return 100;
    return (int)value;
}
const char *player_name(int who) { return who==JASON ? "Jason" : "Lucia"; }
const char *mess_type_name(MessKind k) {
    switch (k) {
    case MESS_HEAVY: return "Heavy load";
    case MESS_BULKY: return "Full blowout";
    case MESS_LOOSE: return "Loose mess";
    default: return "Clean";
    }
}
const char *wet_type_name(WetKind k) {
    switch (k) {
    case WET_LEAK:   return "Damp leak";
    case WET_FULL:   return "Full soak";
    case WET_DRENCH: return "Total drench";
    default: return "Dry";
    }
}

static void message(Needs *s, const char *text) {
    snprintf(s->notice, sizeof s->notice, "%s", text);
    s->reveal_ms=6000;
}
static void save_soon(Needs *s) { s->dirty=true; s->flush=true; }

static void clear_preview_state(Needs *s) {
    s->preview_mode=0;
    s->preview_hold=0;
    s->preview_mess=MESS_NONE;
    s->preview_wet=WET_NONE;
    s->preview_stage=1;
}

static MessKind choose_mess_kind(const Needs *s, int who) {
    if (s->cfg.mess_pref>=MESS_HEAVY && s->cfg.mess_pref<=MESS_LOOSE)
        return (MessKind)s->cfg.mess_pref;
    unsigned liq=s->intake_liquid[who], sol=s->intake_solid[who];
    if (liq>=2 && liq>sol) return MESS_LOOSE;
    if (sol>=2) return MESS_BULKY;
    return MESS_HEAVY;
}
static WetKind choose_wet_kind(const Needs *s, int who) {
    if (s->cfg.wet_pref>=WET_LEAK && s->cfg.wet_pref<=WET_DRENCH)
        return (WetKind)s->cfg.wet_pref;
    if ((s->save.player[who].stains&WET) || s->intake_liquid[who]>=3) return WET_DRENCH;
    if (s->intake_liquid[who]==0 && s->save.player[who].level[BLADDER]<95) return WET_LEAK;
    return WET_FULL;
}

void needs_init(Needs *s) {
    *s=(Needs){.cfg={.minutes={30,75},.grace_sec=120,.always_show=true,.public_areas=true,
        .camera=true,.mark_key=33,.use_key=34,.accident_key=35,.wet_accident_key=46,.watch_items=true,
        .watch_stats=true,.watch_fixtures=true,.deform_strength=115,
        .mess_pref=0,.wet_pref=0,
        .garment_mesh=true,.garment_bones=true,.garment_spring=true,
        .mesh_widen_box=true,.pants_tint=true,.lower_dirt_zone=false,
        .hud_pos=0,.screen_splat=true,.accident_debuff=true,
        .foley=true,.immersive=true,.voices=true,.subtitles=true,.gestures=true,
        .preview_key=36,.preview_toggle_key=55,.clean_key=8},
        .preview_stage=1,.cue=QUIET,.confirm=-1,.nearest.id=-1};
    for (int i=0;i<PLAYERS;i++) {
        s->save.player[i].level[BLADDER]=25;
        s->save.player[i].level[BOWELS]=10;
        s->mess_stage[i]=1;
    }
}

static bool refined(const Save *data, Vec point) {
    for (unsigned i=0;i<data->count;i++)
        if (squared(point,data->spots[i],true)<=35*35) return true;
    return false;
}
static void locate(Needs *s, Vec p) {
    static const char *const dirs[]={"E","NE","N","NW","W","SW","S","SE"};
    Nearby best={.id=-1};
    Vec target={0};
    for (int i=0;i<PUBLIC_COUNT+(int)s->save.count;i++) {
        bool area=i<PUBLIC_COUNT;
        if (area && (!s->cfg.public_areas || refined(&s->save, areas[i].pos))) continue;
        Vec point=area ? areas[i].pos : s->save.spots[i-PUBLIC_COUNT];
        float d2=squared(p,point,area);
        bool usable=!area && d2<=spot_radius*spot_radius;
        if (best.id>=0 && (best.inside!=usable ? best.inside : d2>=best.meters*best.meters)) continue;
        best.id=i;
        best.meters=sqrtf(d2);
        best.inside=usable;
        target=point;
    }
    if (best.id>=0) {
        if (best.id<PUBLIC_COUNT) snprintf(best.place,sizeof best.place,"%s",areas[best.id].name);
        else snprintf(best.place,sizeof best.place,"Saved spot #%d",best.id-PUBLIC_COUNT+1);
        float angle=atan2f(target.y-p.y,target.x-p.x);
        unsigned index=(unsigned)floorf(8.5f+angle*1.273239545f)%8;
        snprintf(best.direction,sizeof best.direction,"%s",dirs[index]);
    }
    Fixture kind=s->prev.fixture;
    if (s->prev.on_foot && kind>NONE && kind<=WASH) {
        static const char *const labels[]={"", "Toilet", "Porta-potty", "Urinal", "Restroom stall", "Sink / shower"};
        best=(Nearby){.id=-1-(int)kind,.inside=true};
        snprintf(best.place,sizeof best.place,"%s",labels[kind]);
    }
    s->nearest=best;
}

static void mark(Needs *s, Sample p) {
    if (p.fixture!=NONE) {
        message(s,"This bathroom's already spotted automatically — no need to mark it.");
        return;
    }
    int index=s->nearest.id-PUBLIC_COUNT;
    if (s->nearest.inside && index>=0) {
        if (s->confirm!=index || !s->confirm_ms) {
            s->confirm=index;
            s->confirm_ms=3000;
            message(s,"You've already got a spot here. Tap Mark again in 3s to clear it.");
            return;
        }
        unsigned n=--s->save.count;
        memmove(s->save.spots+index, s->save.spots+index+1, (n-(unsigned)index)*sizeof(Vec));
        message(s,"Cleared that saved bathroom spot.");
    } else {
        if (s->save.count==MAX_SPOTS) { message(s,"All 128 bathroom spots are full — clear an old one first."); return; }
        s->save.spots[s->save.count++]=p.pos;
        message(s,"Saved this bathroom spot — you can come back here anytime.");
    }
    s->confirm=-1;
    locate(s,p.pos);
    save_soon(s);
}

static uint32_t remaining(uint32_t t, uint32_t dt) { return dt>=t ? 0 : t-dt; }

static void accident(Needs *s, int idx, Profile *who, unsigned mask) {
    bool was_soiled=(who->stains&SOILED)!=0;
    who->stains|=mask;
    clear_preview_state(s);
    if (mask&SOILED) {
        s->mess_kind[idx]=choose_mess_kind(s,idx);
        if (was_soiled) s->mess_stage[idx]=s->mess_stage[idx]>=2u ? 3u : 2u;
        else s->mess_stage[idx]=1u;
    }
    if (mask&WET) {
        s->wet_kind[idx]=choose_wet_kind(s,idx);
    }
    if (mask==(WET|SOILED)) s->cue=GOT_BOTH;
    else if (mask&SOILED) s->cue=(was_soiled || s->mess_stage[idx]>=2u) ? GOT_OVERLOAD : GOT_SOILED;
    else s->cue=s->wet_kind[idx]==WET_LEAK ? GOT_LEAK : s->wet_kind[idx]==WET_DRENCH ? GOT_DRENCH : GOT_WET;
    s->splat_seq++;
    s->splat_mask=mask;
    for (int i=0;i<NEED_COUNT;i++) if (mask&(1u<<i)) {
        who->level[i]=0;
        who->full_ms[i]=0;
    }
    s->visit.active=false;
    if (mask==(WET|SOILED)) {
        message(s,"Total disaster — soaked and messed your pants. Go find a shower or bathroom.");
    } else if (mask&SOILED) {
        if (s->mess_stage[idx]>=3u)
            message(s,"Completely overloaded your pants... seriously time for a shower!");
        else if (was_soiled)
            message(s,"Made an already bad mess even worse... seriously need a shower now.");
        else if (s->mess_kind[idx]==MESS_HEAVY)
            message(s,"Ugh... a heavy load just dropped into your pants. Find a shower or bathroom.");
        else if (s->mess_kind[idx]==MESS_LOOSE)
            message(s,"Aw hell... a soft, loose blowout sank right into your pants. Need a shower fast.");
        else
            message(s,"Oh man... a full blowout packed out the back of your pants. Go wash up.");
    } else {
        if (s->wet_kind[idx]==WET_LEAK)
            message(s,"Oh no... a warm leak soaked right into your pants. Better find a washroom.");
        else if (s->wet_kind[idx]==WET_DRENCH)
            message(s,"Floodgates gave out — drenched straight down your legs! Need a shower bad.");
        else
            message(s,"Too late — completely soaked your pants! Time to find a shower or bathroom.");
    }
    save_soon(s);
}

static void fill(Needs *s, int idx, Profile *who, const Sample *p, uint32_t dt) {
    static const unsigned add[][2]={
        [MEAL]={4,28}, [SNACK]={2,12}, [DRINK]={24,1}, [COFFEE]={30,8}, [SHAKE]={18,12}
    };
    static const char *const kinds[]={"","Meal","Snack","Drink","Coffee","Shake"};
    unsigned extra[2]={0},portions=0,last=0;
    for (int j=MEAL;j<=SHAKE;j++) if (p->portions[j]) {
        unsigned count=p->portions[j]>4 ? 4 : p->portions[j];
        for (int i=0;i<2;i++) extra[i]+=count*add[j][i];
        if (j==MEAL || j==SNACK) s->intake_solid[idx]+=count;
        if (j==DRINK || j==COFFEE || j==SHAKE) s->intake_liquid[idx]+=count;
        portions+=count;
        last=(unsigned)j;
    }
    int severity=0;
    unsigned accidents=0;
    char text[145]={0};
    if (portions) {
        snprintf(text,sizeof text,"%s  |  Bladder +%u   Bowels +%u",
                 portions==1 ? kinds[last] : "Grabbed a bite & drink",extra[0],extra[1]);
        save_soon(s);
    }
    for (int i=0;i<NEED_COUNT;i++) {
        double old=who->level[i];
        double value=old+dt/(600.0*s->cfg.minutes[i])+extra[i];
        double boundary=round(value);
        if (fabs(value-boundary)<1e-8) value=boundary;
        if (value>100) value=100;
        who->level[i]=value;
        if (old!=value) s->dirty=true;
        int warn=0;
        if (old<70 && value>=70) warn=70;
        if (old<90 && value>=90) warn=90;
        if (old<100 && value>=100) warn=100;
        if (warn>severity) {
            severity=warn;
            s->cue=(Cue)((warn==70 ? B70 : warn==90 ? B90 : B100)+i);
            if (warn==70) {
                snprintf(text,sizeof text,i==BLADDER
                    ? "Bladder's getting full (%d%%) — keep an eye out for a restroom."
                    : "Stomach's starting to grumble (%d%%) — better plan a pit stop.", percent(value));
            } else if (warn==90) {
                snprintf(text,sizeof text,i==BLADDER
                    ? "Bladder at %d%%! Really need to find a toilet soon."
                    : "Bowels at %d%%! Stomach's churning — find a restroom fast.", percent(value));
            } else if (s->cfg.grace_sec) {
                snprintf(text,sizeof text,i==BLADDER
                    ? "Bladder's completely full! About %us before your luck runs out."
                    : "Bowels are completely full! About %us left to make it.", s->cfg.grace_sec);
            } else {
                snprintf(text,sizeof text,i==BLADDER
                    ? "Bladder's completely full (%d%%) — go find a restroom."
                    : "Bowels are completely full (%d%%) — go find a restroom.", percent(value));
            }
        }
        if (value<100 || !s->cfg.grace_sec) { who->full_ms[i]=0; continue; }
        if (old>=100) who->full_ms[i]+=dt;
        s->dirty=true;
        if (who->full_ms[i]>=s->cfg.grace_sec*1000u) accidents|=1u<<i;
    }
    if (accidents) accident(s,idx,who,accidents);
    else if (*text) message(s,text);
}

static void start_visit(Needs *s, Sample p, Profile *who, bool both) {
    if (!s->nearest.inside) { message(s,"Step a bit closer to the toilet (or tap PgUp to save a spot here)."); return; }
    bool wash=p.fixture==WASH;
    if (p.fixture==URINAL) both=false;
    if (wash && !who->stains && !s->preview_hold) { message(s,"You're already clean — no need to wash up."); return; }
    if (!wash && !(both && (who->stains || s->preview_hold)) && who->level[0]<1 && (!both || who->level[1]<1)) {
        message(s,both ? "You're good for now — no need to go yet." : "Bladder's already empty.");
        return;
    }
    s->visit=(Visit){.active=true,.both=both,.wash=wash,.spot=s->nearest.id,
                     .start=p.pos,.duration=wash ? 3000u : both ? 4000u : 2000u};
    s->confirm=-1;
    s->notice[0]=0;
}
static void step_visit(Needs *s, Sample p, int idx, Profile *who, uint32_t dt, Action action) {
    Visit *v=&s->visit;
    if (action==USE_BOTH || action==USE_BLADDER || !p.on_foot ||
        s->nearest.id!=v->spot || !s->nearest.inside || squared(p.pos,v->start,false)>0.9f*0.9f) {
        v->active=false;
        message(s,"Stepped away — bathroom stop cut short.");
        return;
    }
    v->ms+=dt;
    if (v->ms<v->duration) return;
    v->active=false;
    bool high=who->level[0]>=70 || (v->both && who->level[1]>=70);
    if (v->wash || (v->both && who->stains)) s->cue=CLEANED;
    else if (high) s->cue=RELIEF;
    if (v->wash) {
        who->stains=0;
        s->mess_kind[idx]=MESS_NONE;
        s->wet_kind[idx]=WET_NONE;
        s->mess_stage[idx]=1;
        clear_preview_state(s);
        message(s,"All washed up — fresh and clean again.");
    } else {
        who->level[BLADDER]=0;
        who->full_ms[BLADDER]=0;
        s->intake_liquid[idx]=0;
        if (v->both) {
            who->level[BOWELS]=0;
            who->full_ms[BOWELS]=0;
            who->stains=0;
            s->mess_kind[idx]=MESS_NONE;
            s->wet_kind[idx]=WET_NONE;
            s->mess_stage[idx]=1;
            s->intake_solid[idx]=0;
            clear_preview_state(s);
        }
        message(s,v->both ? "Ahhh... all taken care of and cleaned up." : "Phew, much better.");
    }
    save_soon(s);
}

static bool is_session_action(Action a) {
    return a==TOGGLE_HUD || a==PAUSE_SIM || a==HIDE_METERS || a==SHAPE_DOWN || a==SHAPE_UP ||
           a==VISUAL_STATUS || a==TOGGLE_MESH || a==TOGGLE_BONES || a==TOGGLE_SPRING ||
           a==TOGGLE_WIDEN_BOX || a==TOGGLE_PANTS_TINT || a==TOGGLE_LOWER_DIRT ||
           a==DIAG_DUMP || a==CYCLE_MESS_TYPE || a==CYCLE_WET_TYPE || a==CLEAR_PREVIEW ||
           a==INSTANT_CLEAN || a==EQUIP_HERO_PANTS || a==EXPORT_PANTS_OBJ || a==RELOAD_MORPH ||
           a==CYCLE_HUD_POS || a==TOGGLE_SCREEN_SPLAT || a==TOGGLE_DEBUFF;
}

static void apply_preview_mode(Needs *s, unsigned mode) {
    s->preview_mode=mode%9u;
    s->preview_stage=1;
    switch (s->preview_mode) {
    case 1:
        s->preview_hold=SOILED; s->preview_mess=MESS_HEAVY; s->preview_wet=WET_NONE;
        message(s,"Preview [1/8]: Heavy Load — low-slung seat sag & brown splat (Alt+7 next).");
        break;
    case 2:
        s->preview_hold=SOILED; s->preview_mess=MESS_BULKY; s->preview_wet=WET_NONE;
        message(s,"Preview [2/8]: Full Blowout — wide rear volume & splatter (Alt+7 next).");
        break;
    case 3:
        s->preview_hold=SOILED; s->preview_mess=MESS_LOOSE; s->preview_wet=WET_NONE;
        message(s,"Preview [3/8]: Loose Mess — pooling droop & runny drips (Alt+7 next).");
        break;
    case 4:
        s->preview_hold=SOILED; s->preview_mess=MESS_BULKY; s->preview_wet=WET_NONE; s->preview_stage=3;
        message(s,"Preview [4/8]: Overloaded Blowout (Stage 3) — max sag & splat (Alt+7 next).");
        break;
    case 5:
        s->preview_hold=WET; s->preview_mess=MESS_NONE; s->preview_wet=WET_LEAK;
        message(s,"Preview [5/8]: Damp Leak — pants darken & light yellow drops (Alt+7 next).");
        break;
    case 6:
        s->preview_hold=WET; s->preview_mess=MESS_NONE; s->preview_wet=WET_FULL;
        message(s,"Preview [6/8]: Full Soak — wet pants darken & yellow splats (Alt+7 next).");
        break;
    case 7:
        s->preview_hold=WET; s->preview_mess=MESS_NONE; s->preview_wet=WET_DRENCH;
        message(s,"Preview [7/8]: Total Drench — heavy soak & streaming yellow splats (Alt+7 next).");
        break;
    case 8:
        s->preview_hold=WET|SOILED; s->preview_mess=MESS_BULKY; s->preview_wet=WET_FULL; s->preview_stage=2;
        message(s,"Preview [8/8]: Soaked + Full Blowout — yellow & brown splats (Alt+7 clears).");
        break;
    default:
        clear_preview_state(s);
        message(s,"Preview off — pants & screen back to normal.");
        break;
    }
    if (s->preview_hold) {
        s->splat_seq++;
        s->splat_mask=s->preview_hold;
    }
}

void needs_step(Needs *s, Sample p, Action button) {
    s->notice[0]=0;
    s->cue=QUIET;
    s->preview_requested=false;
    Sample old=s->prev;
    if (!valid_pos(p.pos) || p.who<0 || p.who>=PLAYERS) p.active=false;

    for (int i=0;i<PLAYERS;i++) {
        if ((s->save.player[i].stains&SOILED) && s->mess_kind[i]==MESS_NONE) s->mess_kind[i]=MESS_BULKY;
        if ((s->save.player[i].stains&WET) && s->wet_kind[i]==WET_NONE) s->wet_kind[i]=WET_FULL;
        if (!s->mess_stage[i]) s->mess_stage[i]=1;
    }

    if (button==INSTANT_CLEAN) {
        int idx=(p.who>=0 && p.who<PLAYERS) ? p.who : (old.who>=0 && old.who<PLAYERS ? old.who : JASON);
        s->save.player[idx].stains=0;
        s->mess_kind[idx]=MESS_NONE;
        s->wet_kind[idx]=WET_NONE;
        s->mess_stage[idx]=1;
        s->intake_solid[idx]=0;
        s->intake_liquid[idx]=0;
        s->visit.active=false;
        clear_preview_state(s);
        s->cue=CLEANED;
        save_soon(s);
        message(s,"Squeaky clean — clothes, screen splats, and debuffs instantly cleared!");
    }
    if (button==EQUIP_HERO_PANTS) {
        clear_preview_state(s);
        s->cmd_code=BN_CMD_EQUIP_HERO;
        s->cmd_seq++;
        message(s,"Putting on Showcase Sweatpants (Light Gray Heather)...");
    }
    if (button==EXPORT_PANTS_OBJ) {
        s->cmd_code=BN_CMD_EXPORT_OBJ;
        s->cmd_seq++;
        message(s,"Exporting worn pants mesh to BathroomNeeds\\pants_export_*.obj...");
    }
    if (button==RELOAD_MORPH) {
        s->cmd_code=BN_CMD_RELOAD_MORPH;
        s->cmd_seq++;
        message(s,"Reloading custom Blender pants_morph_*.obj (if present)...");
    }
    if (button==CYCLE_HUD_POS) {
        static const char *const places[]={"Below Health & Stamina","Beside Health & Stamina","Above Minimap"};
        s->cfg.hud_pos=(s->cfg.hud_pos+1u)%3u;
        snprintf(s->notice,sizeof s->notice,"Needs bars docked: %s",places[s->cfg.hud_pos]);
    }
    if (button==TOGGLE_SCREEN_SPLAT) {
        s->cfg.screen_splat=!s->cfg.screen_splat;
        message(s,s->cfg.screen_splat ? "Bar overflow & screen splat debuff: ON" : "Bar overflow & screen splat debuff: OFF");
    }
    if (button==TOGGLE_DEBUFF) {
        s->cfg.accident_debuff=!s->cfg.accident_debuff;
        message(s,s->cfg.accident_debuff ? "Movement & stamina accident debuff: ON" : "Movement & stamina accident debuff: OFF");
    }
    if (button==SHAPE_DOWN || button==SHAPE_UP) {
        int pct=s->cfg.deform_strength+(button==SHAPE_UP ? 10 : -10);
        s->cfg.deform_strength=pct<0 ? 0 : pct>200 ? 200 : pct;
        snprintf(s->notice,sizeof s->notice,"Garment strength: %d%% (this session)",s->cfg.deform_strength);
    }
    if (button==CYCLE_MESS_TYPE) {
        static const char *const names[]={"Auto (follows diet)","Heavy load","Full blowout","Loose mess"};
        s->cfg.mess_pref=(s->cfg.mess_pref+1u)%4u;
        snprintf(s->notice,sizeof s->notice,"Messing style: %s",names[s->cfg.mess_pref]);
    }
    if (button==CYCLE_WET_TYPE) {
        static const char *const names[]={"Auto (follows drinks)","Damp leak","Full soak","Total drench"};
        s->cfg.wet_pref=(s->cfg.wet_pref+1u)%4u;
        snprintf(s->notice,sizeof s->notice,"Wetting style: %s",names[s->cfg.wet_pref]);
    }
    if (button==CLEAR_PREVIEW) {
        clear_preview_state(s);
        message(s,"Preview cleared — pants & screen back to normal.");
    }
    if (button==TOGGLE_MESH) {
        s->cfg.garment_mesh=!s->cfg.garment_mesh;
        message(s,s->cfg.garment_mesh ? "3D pants mesh sculpting: ON" : "3D pants mesh sculpting: OFF");
    }
    if (button==TOGGLE_BONES) {
        s->cfg.garment_bones=!s->cfg.garment_bones;
        message(s,s->cfg.garment_bones ? "Garment bone droop & sway: ON" : "Garment bone droop & sway: OFF");
    }
    if (button==TOGGLE_SPRING) {
        s->cfg.garment_spring=!s->cfg.garment_spring;
        message(s,s->cfg.garment_spring ? "Weighted walking sway: ON" : "Weighted walking sway: OFF");
    }
    if (button==TOGGLE_WIDEN_BOX) {
        s->cfg.mesh_widen_box=!s->cfg.mesh_widen_box;
        message(s,s->cfg.mesh_widen_box ? "Deep rear volume (box widen): ON" : "Deep rear volume (box widen): OFF");
    }
    if (button==TOGGLE_PANTS_TINT) {
        s->cfg.pants_tint=!s->cfg.pants_tint;
        message(s,s->cfg.pants_tint ? "Pants-only wet/mess darkening: ON" : "Pants-only wet/mess darkening: OFF");
    }
    if (button==TOGGLE_LOWER_DIRT) {
        s->cfg.lower_dirt_zone=!s->cfg.lower_dirt_zone;
        message(s,s->cfg.lower_dirt_zone ? "[Exp] Lower-zone darkening: ON" : "[Exp] Lower-zone darkening: OFF");
    }
    if (button==DIAG_DUMP) {
        s->diag_seq++;
        message(s,"Wrote garment bone, mesh & tint diagnostics to ViceHook.log.");
    }
    if (button==HIDE_METERS) {
        s->cfg.hide_meters=!s->cfg.hide_meters;
        message(s,s->cfg.hide_meters ? "Roleplay mode on — tap Alt+0 anytime to bring the HUD back." : "Needs HUD is back.");
    }
    if (button==TOGGLE_HUD) {
        s->cfg.hide_meters=false;
        s->cfg.always_show=!s->cfg.always_show;
        message(s,s->cfg.always_show ? "Meters staying on screen." : "Meters tucked away until you need them.");
    }
    if (button==PAUSE_SIM) {
        s->paused=!s->paused;
        message(s,s->paused ? "Bathroom Needs paused — take your time." : "Bathroom Needs back on.");
        if (s->dirty) s->flush=true;
    }
    if (s->paused || button==PAUSE_SIM) p.active=false;
    s->prev=p;
    uint32_t dt=p.ms-old.ms;
    if (!p.active || !old.active || p.who!=old.who || dt>2000) {
        if (old.active && s->dirty) s->flush=true;
        s->visit.active=false;
        s->confirm=-1;
        s->nearest=(Nearby){.id=-1};
        dt=0;
        s->reveal_ms=6000;
    }
    if (!p.active) {
        if (button!=NO_ACTION && !is_session_action(button))
            message(s,s->paused ? "Unpause Bathroom Needs first." : "Hang tight until you're back in free roam.");
        return;
    }
    s->reveal_ms=remaining(s->reveal_ms,dt);
    s->confirm_ms=remaining(s->confirm_ms,dt);
    s->dirty_ms+=dt;
    locate(s,p.pos);
    Profile *who=&s->save.player[p.who];
    if (!s->nearest.inside || s->nearest.id!=s->confirm+PUBLIC_COUNT || !p.on_foot) s->confirm=-1;
    if (button==LOG_MEAL) p.portions[MEAL]++;
    if (button==LOG_DRINK) p.portions[DRINK]++;
    bool intake=false;
    for (int j=MEAL;j<=SHAKE;j++) if (p.portions[j]) intake=true;
    if (button==ACCIDENT) {
        if (intake) fill(s,p.who,who,&p,0);
        accident(s,p.who,who,SOILED);
        return;
    }
    if (button==ACCIDENT_WET) {
        if (intake) fill(s,p.who,who,&p,0);
        accident(s,p.who,who,WET);
        return;
    }
    if (button==TOGGLE_PREVIEW) {
        if (s->preview_mode==0 && !p.on_foot) {
            message(s,"Hop out on foot to preview your clothes.");
        } else {
            apply_preview_mode(s,s->preview_mode+1u);
        }
    }
    if (s->visit.active && intake) s->visit.active=false;
    if (s->visit.active) step_visit(s,p,p.who,who,dt,button);
    else {
        if (dt || intake) fill(s,p.who,who,&p,dt);
        if ((button==PREVIEW || button==PREVIEW_WET) && !is_accident_cue(s->cue)) {
            if (!p.on_foot) message(s,"Hop out on foot to preview your clothes.");
            else {
                s->preview_requested=true;
                if (button==PREVIEW) {
                    s->scene.mess=choose_mess_kind(s,p.who);
                    s->scene.wet=WET_NONE;
                    s->cue=GOT_SOILED;
                    s->splat_seq++;
                    s->splat_mask=SOILED;
                } else {
                    s->scene.wet=choose_wet_kind(s,p.who);
                    s->scene.mess=MESS_NONE;
                    s->cue=s->scene.wet==WET_LEAK ? GOT_LEAK : s->scene.wet==WET_DRENCH ? GOT_DRENCH : GOT_WET;
                    s->splat_seq++;
                    s->splat_mask=WET;
                }
            }
        }
        if (button==USE_BOTH || button==USE_BLADDER || button==MARK) {
            if (!p.on_foot) message(s,"Hop out on foot first.");
            else if (button==MARK) mark(s,p);
            else start_visit(s,p,who,button==USE_BOTH);
        }
    }
    if (s->dirty && s->dirty_ms>=30000) s->flush=true;
}
