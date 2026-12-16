#include "tracking.h"
#include "vendor/kerosene_addon.h"
#include <string.h>

/* Selected GTA VI NativeDB identifiers, see CREDITS.txt. Timed reactions live in reactions.c. */
#define GAME_BUILD 1794606036u
#define GET_TIMER        UINT64_C(0x582C0998B0981713)
#define GET_PED          UINT64_C(0x6471F11FF69D8A77)
#define GET_LEAD         UINT64_C(0x6BB683FC651CCE47)
#define EXISTS           UINT64_C(0xD1F0E9882BD42914)
#define DEAD             UINT64_C(0x18AFB44582A4E077)
#define ON_FOOT          UINT64_C(0x4C80A64DFE011982)
#define POSITION         UINT64_C(0x6C660BB25792A0F9)
#define FADED_OUT        UINT64_C(0x20D007B80AB8D37F)
#define SWITCHING        UINT64_C(0xAD6886E212DF34E0)
#define GAMEPLAY_CAMERA  UINT64_C(0xB7CB1BED799F158E)
#define CHAR_JASON 0x072B3FF4u
#define CHAR_LUCIA 0xD058819Fu

static Needs sim;
static Action pending;
static uint64_t next_sample;
static bool ready, writable, hide_ui, welcomed, faded, menu_open;
static Ref live;

static uint32_t get_value(uint64_t id) {
    nativeInit(id);
    return (uint32_t)nativeCall()[0];
}
static bool test_entity(uint64_t id, Ref ped) {
    begin_entity(id,ped);
    return (uint32_t)nativeCall()[0]!=0;
}
static Sample sample(Action button) {
    live=(Ref){0};
    Sample s={.who=-1,.ms=get_value(GET_TIMER)};
    faded=false;
    if (get_value(SWITCHING)) return s;
    /* Keep count baselines over a short meal fade. observe() still rechecks
       the actor and the elapsed time before applying any changes. */
    faded=get_value(FADED_OUT)!=0;
    if (faded) return s;
    nativeInit(GET_PED);
    const uint64_t *cells=nativeCall();
    Ref ped={cells[0],cells[1]};
    if (!(ped.a|ped.b) || !test_entity(EXISTS,ped) || test_entity(DEAD,ped)) return s;
    nativeInit(GET_LEAD);
    nativePush64(0);
    uint32_t id=(uint32_t)nativeCall()[0];
    if (id!=CHAR_JASON && id!=CHAR_LUCIA) return s;
    s.who=(id==CHAR_JASON ? JASON : LUCIA);
    s.on_foot=test_entity(ON_FOOT,ped);
    begin_entity(POSITION,ped);
    nativePush64(0);
    memcpy(&s.pos,nativeCall(),sizeof(Vec));
    s.active=valid_pos(s.pos);
    if (s.active) {
        live=ped;
        bool gameplay=!sim.cfg.camera || get_value(GAMEPLAY_CAMERA);
        observe(&s,ped,&sim,button,gameplay);
        s.active=gameplay;
    }
    return s;
}

void needs_keyboard(DWORD key,WORD repeat,BYTE scan,BOOL ext,BOOL alt,BOOL was,BOOL up) {
    (void)repeat; (void)scan; (void)ext;
    if (!ready || was || up) return;
    if (alt && sim.cfg.clean_key && key==sim.cfg.clean_key) pending=INSTANT_CLEAN;
    if (alt && sim.cfg.preview_toggle_key && key==sim.cfg.preview_toggle_key) pending=TOGGLE_PREVIEW;
    if (alt && key==56) pending=PREVIEW_WET;
    if (alt && key==57) pending=VISUAL_STATUS;
    if (alt && key==219) pending=SHAPE_DOWN;
    if (alt && key==221) pending=SHAPE_UP;
    if (alt && key==48) pending=HIDE_METERS;
    if (key==sim.cfg.mark_key) pending=alt ? TOGGLE_HUD : MARK;
    if (key==sim.cfg.use_key) pending=alt ? USE_BLADDER : USE_BOTH;
    if (alt && key==sim.cfg.accident_key) pending=ACCIDENT;
    if (alt && sim.cfg.wet_accident_key && key==sim.cfg.wet_accident_key) pending=ACCIDENT_WET;
    if (alt && sim.cfg.preview_key && key==sim.cfg.preview_key) pending=PREVIEW;
}

static void report(const char *text) {
    logLine(text);
    if (!hide_ui) showNotification(text);
}
bool plugin_start(void) {
    ready=false;
    next_sample=0;
    welcomed=false;
    pending=NO_ACTION;
    needs_init(&sim);
    if (getGameVersion()!=GAME_BUILD) {
        report("Bathroom Needs paused. Requires Xbox Series build 1.0.2.1.");
        return false;
    }
    const uint64_t required[]={GET_TIMER,GET_PED,GET_LEAD,EXISTS,DEAD,ON_FOOT,POSITION,FADED_OUT,SWITCHING};
    for (unsigned i=0;i<sizeof required/sizeof required[0];i++) {
        if (!nativeExists(required[i])) {
            char why[112];
            snprintf(why,sizeof why,"Bathroom Needs paused. Missing native 0x%016llX.",
                     (unsigned long long)required[i]);
            report(why);
            return false;
        }
    }
    writable=load_files(&sim);
    if (!writable) report("Bathroom Needs | Cannot read local state. Progress is temporary.");
    if (sim.cfg.camera && !nativeExists(GAMEPLAY_CAMERA)) {
        logLine("Bathroom Needs | Camera check unavailable.");
        sim.cfg.camera=false;
    }
    tracking_init(&sim.cfg);
    clothes_init(&sim.cfg);
    react_init();
    ready=true;
    logLine("Bathroom Needs 0.6.0 | Waiting for story mode.");
    return true;
}

static bool scene_hidden(void) {
    return sim.cfg.immersive && (sim.scene.running || sim.scene.queued);
}
static bool still_playing(void) {
    if (get_value(SWITCHING) || get_value(FADED_OUT) ||
        (sim.cfg.camera && !get_value(GAMEPLAY_CAMERA))) return false;
    nativeInit(GET_PED);
    const uint64_t *cells=nativeCall();
    if (cells[0]!=live.a || cells[1]!=live.b) return false;
    nativeInit(GET_LEAD);
    nativePush64(0);
    uint32_t id=(uint32_t)nativeCall()[0];
    return id==(sim.prev.who==JASON ? CHAR_JASON : CHAR_LUCIA)
        && test_entity(EXISTS,live) && !test_entity(DEAD,live) && test_entity(ON_FOOT,live);
}

void plugin_update(uint64_t wall_ms) {
    if (!ready) return;
    /* Read the game at 10 Hz and immediately on input. Simulate only elapsed
       game time. Send visual state at the render rate. */
    if (wall_ms>=next_sample || pending!=NO_ACTION) {
        next_sample=wall_ms+100;
        Action button=pending;
        pending=NO_ACTION;
        Sample current={0};
        if (sim.paused || button==PAUSE_SIM) {
            live=(Ref){0};
            tracking_reset();
        } else {
            current=sample(button);
            if (!(live.a|live.b) && !faded) tracking_reset();
        }
        needs_step(&sim,current,button);
        clothes_sample(&sim,live,menu_open,button);
        react_sample(&sim,live,false,menu_open,sim.scene.preview);
        if (sim.prev.active && !welcomed) {
            welcomed=true;
            if (sim.cfg.hide_meters || scene_hidden()) logLine("Bathroom Needs | Ready in free roam.");
            else if (sim.cfg.preview_key==36 && sim.cfg.use_key==34)
                report("Bathroom Needs 0.6.0 ready! Alt+7 previews, Alt+Del wets, Alt+Bksp cleans.");
            else report("Bathroom Needs 0.6.0 ready with your custom keys!");
        }
        bool tuning=button==VISUAL_STATUS || button==SHAPE_UP || button==SHAPE_DOWN ||
                    button==HIDE_METERS || button==TOGGLE_HUD || button==TOGGLE_PREVIEW ||
                    button==CLEAR_PREVIEW || button==INSTANT_CLEAN ||
                    button==CYCLE_MESS_TYPE || button==CYCLE_WET_TYPE ||
                    button==EQUIP_HERO_PANTS || button==EXPORT_PANTS_OBJ || button==RELOAD_MORPH ||
                    button==CYCLE_HUD_POS || button==TOGGLE_SCREEN_SPLAT || button==TOGGLE_DEBUFF ||
                    button==TOGGLE_MESH || button==TOGGLE_BONES || button==TOGGLE_SPRING ||
                    button==TOGGLE_WIDEN_BOX || button==TOGGLE_PANTS_TINT ||
                    button==TOGGLE_LOWER_DIRT || button==DIAG_DUMP;
        bool feedback=(button==PREVIEW || button==PREVIEW_WET) && sim.notice[0] && !sim.cfg.hide_meters;
        if (sim.notice[0] && !hide_ui && (tuning || feedback || (!sim.cfg.hide_meters && !scene_hidden())))
            showNotification(sim.notice);
        if (sim.flush) {
            if (writable && !save_files(&sim)) {
                writable=false;
                report("Bathroom Needs | Couldn't write save file — progress is temporary this session.");
            }
            sim.flush=sim.dirty=false;
            sim.dirty_ms=0;
        }
    }
    if (clothes_wanted(&sim) && still_playing()) clothes_frame(&sim,live,get_value(GET_TIMER));
    else clothes_clear(wall_ms);
    if (!hide_ui && sim.prev.active && !sim.cfg.hide_meters && !scene_hidden()) {
        render(&sim, wall_ms, menu_open);
        if (!menu_open) draw_subtitle(&sim);
    }
}

/* Optional menu shortcuts. ViceHook owns the single simulation loop in both
   setups. No Kerosene pointer is called outside its own callback. */
static const KeroseneApiV1 *menu_api;
static void KEROSENE_CALL menu_tick(void *user,double dt) {
    (void)user; (void)dt;
    const KeroseneApiV1 *api=menu_api;
    if (api && KEROSENE_API_HAS(api,get_state) && api->get_state) {
        unsigned flags=api->get_state(api->context);
        hide_ui=(flags&KEROSENE_STATE_CLEAN_MODE)!=0;
        menu_open=(flags&KEROSENE_STATE_MENU_OPEN)!=0;
    }

}
static void KEROSENE_CALL menu_action(void *user) {
    if (ready) pending=(Action)(uintptr_t)user;
    else showNotification("Bathroom Needs is still waking up — check ViceHook.log.");
}
static void KEROSENE_CALL status(void *user,char *out,uint32_t cap) {
    (void)user;
    if (!out || !cap) return;
    if (!ready || !sim.prev.active || sim.prev.who < 0 || sim.prev.who >= PLAYERS) {
        snprintf(out,cap,"%s",sim.paused ? "Paused" : "Waiting");
        return;
    }
    const Profile *p=&sim.save.player[sim.prev.who];
    snprintf(out,cap,"%s   %d%% / %d%%   %s",player_name(sim.prev.who),
             percent(p->level[0]),percent(p->level[1]),clothes_status());
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1 *out) {
    if (!out) return KEROSENE_BAD_ARG;
    out->size=sizeof *out;
    out->abi_major=1;
    out->abi_minor=0;
    out->flags=0;
    snprintf(out->id,sizeof out->id,"local.bathroomneeds");
    snprintf(out->name,sizeof out->name,"Bathroom Needs");
    snprintf(out->version,sizeof out->version,"0.6.0");
    return KEROSENE_OK;
}
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1 *api) {
    if (!api || api->abi_major!=1 || !KEROSENE_API_HAS(api,add_info) ||
        !api->menu_create || !api->add_action || !api->add_info) return KEROSENE_UNSUPPORTED_ABI;
    void *ctx=api->context;
    KeroMenu page=api->menu_create(ctx,"Bathroom Needs");
    if (!page) return KEROSENE_ERROR;
    api->add_info(ctx,page,"Status","Live meters and garment status for whoever you're playing.",status,NULL);
    static const struct { Action id; const char *label, *description; } items[]={
        {INSTANT_CLEAN,"Instant clean & reset (Alt+Backspace)","Debug lifesaver: wipes all stains, screen splats, debuffs, previews, and deformation right away."},
        {USE_BOTH,"Use restroom / wash up","Use a nearby toilet, urinal, or wash up at a sink or shower. Pick again to step away."},
        {USE_BLADDER,"Quick leak (bladder only)","A quick 2-second stop that empties your bladder and leaves bowels as-is."},
        {MARK,"Save or forget bathroom spot","Mark a restroom the mod missed. Pick twice in 3s right there to forget it."},
        {TOGGLE_HUD,"Always-on or auto HUD","Keep the yellow/brown bars on screen, or let them tuck away until you need them."},
        {CYCLE_HUD_POS,"Move bars (Below/Beside Health / Above Map)","Snap the yellow & brown bars flush under Health & Stamina, beside them, or above the minimap."},
        {TOGGLE_SCREEN_SPLAT,"Toggle bar overflow & big screen splat","Overflowing yellow/brown globs launch out of the bar into one big drunk-style swaying screen splat."},
        {TOGGLE_DEBUFF,"Toggle movement & stamina debuff","Gentle, reversible slowed gait & faster stamina drain while soaked or messy (clears on wash-up)."},
        {PAUSE_SIM,"Pause or resume simulation","Take a breather — freezes both meters until you turn it back on."},
        {ACCIDENT,"Have a bowel accident (Alt+End)","Triggers a real messing accident right away (uses your messing style; stacks up to Overloaded!)."},
        {ACCIDENT_WET,"Have a bladder accident (Alt+Delete)","Triggers a real wetting accident right away (uses your wetting style, pants darkening, cling & yellow splat)."},
        {LOG_MEAL,"Log a missed meal","Handy if a restaurant or cutscene meal didn't register (Bladder +4, Bowels +28)."},
        {LOG_DRINK,"Log a missed drink","Handy if a drink didn't register (Bladder +24, Bowels +1)."},
        {EQUIP_HERO_PANTS,"Equip Showcase Sweatpants","Puts on Light Gray Heather sweatpants (Jason Classic Joggers / Lucia Terry Sweatpants) tuned for clear sag & tint."},
        {TOGGLE_PREVIEW,"Cycle live preview (Alt+7)","Cycles all 8 live looks (Heavy, Bulky, Loose, Overloaded, Leak, Full Soak, Drench, Both, Off). Won't save stains!"},
        {CLEAR_PREVIEW,"Clear live preview","Instantly puts your pants & screen back to normal without cycling through every look."},
        {CYCLE_MESS_TYPE,"Messing style (Auto/Heavy/Bulky/Loose)","Pick whether messing adapts to what you eat/drink, or lock in Heavy Load, Full Blowout, or Loose Mess."},
        {CYCLE_WET_TYPE,"Wetting style (Auto/Leak/Full/Drench)","Pick whether wetting adapts to your drinks, or lock in Damp Leak, Full Soak, or Total Drench."},
        {PREVIEW,"Timed bowel preview (7s)","Close the menu and stand still for a 7-second staged bowel preview (sound, ramp, reaction)."},
        {PREVIEW_WET,"Timed bladder preview (7s)","Close the menu and stand still for a 7-second staged wetting preview (sound, cling, pants tint)."},
        {SHAPE_DOWN,"Tone down garment deform (Alt+[)","Dial pouch sag and volume down by 10% (0% turns garment sculpting off)."},
        {SHAPE_UP,"Boost garment deform (Alt+])","Crank pouch sag and volume up by 10% (all the way up to 200%)."},
        {TOGGLE_MESH,"Toggle 3D pants mesh sculpting","Switch direct 0x4042 pants vertex sculpting (or custom Blender .obj morph) on or off."},
        {TOGGLE_BONES,"Toggle garment bones","Switch localized rear/crotch gm_l01_* garment bone droop on or off."},
        {TOGGLE_SPRING,"Toggle weighted walking sway","Switch the heavy damped-spring sway during walking and jogging on or off."},
        {TOGGLE_WIDEN_BOX,"Toggle deep rear volume (box widen)","Lets pants push past their tight default bounding box for bolder low-slung pouch fullness."},
        {TOGGLE_PANTS_TINT,"Toggle pants-only wet/mess tint","Per-garment 0x4D36F0 material darkening on pants ONLY (zero global wetness; shirt & face stay 100% dry)."},
        {TOGGLE_LOWER_DIRT,"[Exp] Toggle lower-zone darkening","Optional native lower-body darkening (OFF by default; leaves shirt and face clean)."},
        {EXPORT_PANTS_OBJ,"Export worn pants mesh (.obj)","Saves your current pants' exact LOD0 vertices to mods\\BathroomNeeds\\pants_export_<id>.obj for Blender sculpting."},
        {RELOAD_MORPH,"Reload custom Blender morph (.obj)","Reloads any sculpted mods\\BathroomNeeds\\pants_morph_<id>.obj right into your live pants without restarting!"},
        {HIDE_METERS,"Toggle roleplay mode (Alt+0)","Hide meters, notices, and captions for clean immersion."},
        {VISUAL_STATUS,"Check garment status (Alt+9)","Shows live bone/mesh/tint telemetry, strength, and active preview."},
        {DIAG_DUMP,"Dump diagnostics to ViceHook.log","Writes every gm_l01_* bone slot, pants piece ID, and AABB headroom to ViceHook.log."}
    };
    for (unsigned i=0;i<sizeof items/sizeof items[0];i++)
        if (!api->add_action(ctx,page,items[i].label,items[i].description,menu_action,
                             (void *)(uintptr_t)items[i].id)) return KEROSENE_ERROR;
    menu_api=api;
    if (api->register_tick) api->register_tick(ctx,menu_tick,NULL);
    return KEROSENE_OK;
}
KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    menu_api=NULL;
    hide_ui=menu_open=false;
    pending=NO_ACTION;
}
