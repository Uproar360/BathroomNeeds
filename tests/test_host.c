/* Compile on Linux with source/{plugin,needs,state,hud,tracking,clothing,reactions}.c and -lm.
   Mock the public interfaces only. This never opens a game or another process. */
#include "../source/tracking.h"
#include "../source/vendor/kerosene_addon.h"
#include <assert.h>
#include <math.h>
#include <string.h>

int32_t kerosene_addon_info(KeroseneAddonInfoV1 *);
int32_t kerosene_addon_init(const KeroseneApiV1 *);
void kerosene_addon_shutdown(void);
static uint32_t version=1794606036, time_ms, who=0x072B3FF4;
static uint64_t native_id, missing, args[8];
static unsigned argcells, writes, commands, texts, boxes, images, notifications;
static int last_img_tex=-1;
static unsigned cam_shakes;
static bool alive=true, onfoot=true, present=true, camera=true, moving=false, fading=false, storage_ok=true;
static Vec player={30.25f,-50.125f,8.5f};
static Save disk;
static char last[256], hud[1024];
static uint64_t wall=1100;
static unsigned gestures;
static bool talking,conversation,still=true,busy,combat,muted,phone;
static uint32_t scenario,active_scene,clears;
static char last_foley[60];
static unsigned foley,variation,active_frames,resets;
static unsigned dirt_set_calls,dirt_reset_calls,move_rate_calls,stam_dep_calls;
static float last_dirt_level,last_move_rate=1.0f,last_stam_mult=1.0f;
static bool show_ui;
static int kero_live=2; /* 2 = standalone built-in garment engine (normal stock Kerosene!) */
static BNTelemetry mock_tel={.bone_status=1,.mesh_status=1,.tint_status=1,.bone_count=10,.mesh_lods=3,.mesh_verts_moved=512,.mesh_verts_clamped=0,.mesh_piece_id=0x123456789ABCDEF0ULL};
static BNFrame sent;
static uint64_t set_ped_a, set_ped_b;
static bool mock_busy;

void visual_set_ped(uint64_t a, uint64_t b) {
    set_ped_a = a;
    set_ped_b = b;
}

bool visual_busy(void) {
    return mock_busy;
}

int visual_write(const BNFrame *f, BNTelemetry *tel) {
    assert(f->who>=-1 && f->who<=1 && f->amount>=0.f && f->amount<=1.f &&
           f->wet_amount>=0.f && f->wet_amount<=1.f && f->intensity>=0.f && f->intensity<=2.0f);
    bool is_on=(f->amount>0.f || f->wet_amount>0.f) && f->intensity>0.f && (f->flags&(BN_FLAG_BONES|BN_FLAG_MESH|BN_FLAG_TINT));
    bool was_on=(sent.amount>0.f || sent.wet_amount>0.f) && sent.intensity>0.f && (sent.flags&(BN_FLAG_BONES|BN_FLAG_MESH|BN_FLAG_TINT));
    if (is_on) active_frames++;
    else if (was_on) resets++;
    sent=*f;
    if (tel) {
        if (kero_live>0) *tel=mock_tel;
        else memset(tel,0,sizeof *tel);
    }
    return kero_live;
}
bool play_foley(unsigned variant) {
    assert(variant==1 || variant==2);
    ++foley; variation=variant;
    snprintf(last_foley,sizeof last_foley,"accident%u",variant);
    return true;
}
bool play_foley_named(const char *prefix, unsigned variant) {
    assert(prefix && *prefix && (variant==1 || variant==2));
    ++foley; variation=variant;
    snprintf(last_foley,sizeof last_foley,"%s%u",prefix,variant);
    return true;
}
bool play_foley_force(const char *prefix, unsigned variant) {
    return play_foley_named(prefix, variant);
}
static bool record,have_counts;
static uint64_t item,fixture_id;
static int counts[2],product_count=-1;

uint32_t getGameVersion(void) { return version; }
BOOL nativeExists(uint64_t id) { return id!=missing; }
void nativeInit(uint64_t id) { native_id=id; argcells=0; }
void nativePush64(uint64_t v) { assert(argcells<8); args[argcells++]=v; }
static void check_entity(unsigned n) {
    assert(argcells==n && args[0]==11 && args[1]==0xFEEDBEEF00112233ULL);
}
static float as_f32(uint64_t cell) {
    uint32_t bits=(uint32_t)cell;
    float v=0; memcpy(&v,&bits,sizeof v); return v;
}
uint64_t *nativeCall(void) {
    static uint64_t ret[16];
    ++commands;
    memset(ret,0,sizeof ret);
    switch (native_id) {
    case 0x582C0998B0981713ULL: assert(!argcells); ret[0]=time_ms; break;
    case 0x6471F11FF69D8A77ULL:
        assert(!argcells);
        if (present) { ret[0]=11; ret[1]=0xFEEDBEEF00112233ULL; }
        break;
    case 0x6BB683FC651CCE47ULL: assert(argcells==1 && !args[0]); ret[0]=who; break;
    case 0xD1F0E9882BD42914ULL: check_entity(2); ret[0]=present; break;
    case 0x18AFB44582A4E077ULL: check_entity(2); ret[0]=!alive; break;
    case 0x4C80A64DFE011982ULL: check_entity(2); ret[0]=onfoot; break;
    case 0x6C660BB25792A0F9ULL:
        check_entity(3); assert(!args[2]); memcpy(ret,&player,sizeof player); break;
    case 0x20D007B80AB8D37FULL: assert(!argcells); ret[0]=fading; break;
    case 0xAD6886E212DF34E0ULL: assert(!argcells); ret[0]=moving; break;
    case 0xB7CB1BED799F158EULL: assert(!argcells); ret[0]=camera; break;
    case 0xE368BC003B701E68ULL:
    case 0x37FD10C1898043D5ULL: {
        bool query=native_id==0x37FD10C1898043D5ULL;
        assert(argcells==(query?2u:1u) && (args[0]&15)==0);
        const uint32_t *key=(const uint32_t*)(uintptr_t)args[0];
        assert(key[0]==0x358351B9u);
        bool category=key[1]==0xA34B1939u || key[1]==0x543652CEu;
        bool valid=category ? have_counts : key[1]==0xD3983B19u && product_count>=0;
        assert(key[2]==(who==0x072B3FF4u ? 0x25350E5Cu : 0xB3634B85u) && key[3]==UINT32_MAX);
        if (query) {
            assert(valid && (args[1]&15)==0);
            *(int64_t *)(uintptr_t)args[1]=category ? counts[key[1]==0x543652CEu] : product_count;
        }
        ret[0]=valid; break;
    }
    case 0x442FF77C7FBBDA3BULL: check_entity(3); assert(!args[2]); ret[0]=item; break;
    case 0x0BE8DEC0405B71D0ULL: {
        assert(argcells==5 && !memcmp(args,&player,sizeof player) && !args[4] && args[3]>UINT32_MAX);
        float radius; memcpy(&radius,&args[2],sizeof radius);
        assert(radius>=1.3f && radius<=2.1f);
        ret[0]=fixture_id==args[3]; break;
    }
    /* NOTE: All PED::*WETNESS* natives are intentionally NOT mocked here.
       Any call to a global/ranged PED wetness native will immediately trip
       the default assert below so the whole-model wetness glitch can never return! */
    case 0x5599F0AA2537F0C7ULL: { /* _SET_PERSCHAR_DIRT_ZONE_LEVEL */
        assert(argcells==3 && (args[0]==0x072B3FF4u || args[0]==0xD058819Fu) && args[1]==0x186C51D3u);
        last_dirt_level=as_f32(args[2]);
        assert(last_dirt_level>=0.f && last_dirt_level<=1.f);
        dirt_set_calls++; break;
    }
    case 0x1BEBB141206D576BULL: /* _RESET_SPECIFIC_PERSCHAR_DIRT_ZONE_BY_HASH */
        assert(argcells==2 && (args[0]==0x072B3FF4u || args[0]==0xD058819Fu) && args[1]==0x186C51D3u);
        dirt_reset_calls++; last_dirt_level=0.f; break;
    case 0x5AF5C62EF7A407F0ULL: { /* PED::SET_PED_MOVE_RATE_OVERRIDE */
        check_entity(3);
        last_move_rate=as_f32(args[2]);
        assert(last_move_rate>=0.20f && last_move_rate<=1.05f);
        move_rate_calls++; break;
    }
    case 0x7A276DB410A5C2DDULL: { /* PED::_SET_STAMINA_DEPLETION_MULTIPLIER */
        check_entity(3);
        last_stam_mult=as_f32(args[2]);
        assert(last_stam_mult>=1.0f && last_stam_mult<=2.0f);
        stam_dep_calls++; break;
    }
    case 0xAFADFAD6264CE4B9ULL: { /* CAM::SHAKE_GAMEPLAY_CAM (JOLT_SHAKE) */
        assert(argcells==2 && args[0]==0x08C64645u);
        float amp=as_f32(args[1]);
        assert(amp>0.f && amp<=1.0f);
        cam_shakes++; break;
    }
    case 0xCE552407408387F8ULL: assert(!argcells); break;
    case 0x0FE6A1905D353621ULL: assert(argcells==1 && !args[0]); ret[0]=conversation; break;
    case 0xA05C61368D6F8DCAULL: check_entity(2); ret[0]=talking; break;
    case 0x7D0DA88AD501AD08ULL: check_entity(3); ret[0]=phone; break;
    case 0x0742F4121381B7F0ULL: check_entity(3); assert(!args[2]); break;
    case 0x1070FE7F53D6DAC1ULL: check_entity(2); ret[0]=still; break;
    case 0x7F07AEBCA854B5CFULL: check_entity(3); ret[0]=busy; break;
    case 0x9959D871B7A60E03ULL: check_entity(4); assert(!args[2] && !args[3]); ret[0]=combat; break;
    case 0xF6740262543ACD06ULL: case 0xB68DFF497791C813ULL: case 0xB74019DCAC1734B0ULL:
    case 0x0E3B205C046D5EFDULL: case 0xA7E3A4AAB81B1688ULL: case 0xED6A4B3D621CD89CULL:
    case 0xA8DDB87144F9D4D4ULL: case 0x0D0FF113D58B1E2AULL: case 0x2F7A08BAFF18CB97ULL:
    case 0xE152AEA6B1DF64D3ULL: case 0xD91829BF21492ADEULL: check_entity(2); break;
    case 0xA837DD93CB2953EEULL: check_entity(3); ret[0]=active_scene==args[2]; break;
    case 0xFF376882F3C34D19ULL: check_entity(3); break;
    case 0xE9500D321E10C3EDULL:
        check_entity(4); assert(args[2]==1 && !args[3] && active_scene==scenario);
        active_scene=0; clears++; break;
    case 0xEDD6EAB0ADB4ABC9ULL:
        check_entity(8);
        assert(args[3]>=1500 && args[3]<=4000 && args[4]==1 && !args[5] && args[6]==0xBF800000u && !args[7]);
        gestures++; scenario=(uint32_t)args[2]; break;
    default: assert(!"unexpected native");
    }
    return ret;
}
void drawRect(float x,float y,float w,float h,uint32_t rgba) {
    assert(x>=0 && y>=0 && w>=0 && h>=0 && x+w<=1.0001f && y+h<=1.0001f && rgba);
    if (record) printf("RECT %f %f %f %f %08x\n",x,y,w,h,rgba);
    ++boxes;
}
void drawText(const char *s,float x,float y,float size,uint32_t rgba,int align) {
    assert(x>=0 && y>=0 && x<=1 && y<=1 && size>0 && rgba && align>=0 && align<=2);
    assert(strlen(hud)+strlen(s)+2<sizeof hud);
    strcat(hud,s); strcat(hud,"|"); ++texts;
    if (record) printf("TEXT %f %f %f %08x %d %s\n",x,y,size,rgba,align,s);
}
int createTexture(const char *path) {
    assert(path && *path);
    if (strstr(path,"splat_yellow.png")) return 101;
    if (strstr(path,"splat_brown.png")) return 102;
    return -1;
}
void drawImage(int texture,float x,float y,float w,float h,float opacity) {
    assert((texture==101 || texture==102) && w>0.f && h>0.f && opacity>0.f && opacity<=1.0f);
    assert(isfinite(x+y+w+h+opacity));
    last_img_tex=texture;
    ++images;
}
void logLine(const char *s) { assert(s && *s); }
void showNotification(const char *s) { ++notifications; snprintf(last,sizeof last,"%s",s); }
bool load_files(Needs *s) {
    if (muted) s->cfg.gestures=s->cfg.subtitles=s->cfg.foley=false;
    if (show_ui) s->cfg.immersive=false;
    if (writes) s->save=disk;
    return storage_ok;
}
bool save_files(const Needs *s) { if (!storage_ok) return false; disk=s->save; ++writes; return true; }
static void frame(unsigned delta) {
    hud[0]=0; boxes=texts=images=0; last_img_tex=-1; wall+=delta; time_ms+=delta;
    plugin_update(wall);
}
static void steps(unsigned n) { while (n--) frame(100); }
static void key(unsigned k,bool alt) {
    needs_keyboard(k,1,0,0,alt,0,0);
    needs_keyboard(k,1,0,0,alt,1,1);
    frame(1);
}
static KeroActionFn actions[40];
static void *users[40];
static const char *labels[40];
static KeroTextFn status;
static KeroTickFn menu_tick;
static unsigned rows, flags;
static KeroMenu menu(void *ctx,const char *title) { (void)ctx; assert(!strcmp(title,"Bathroom Needs")); return 9; }
static KeroItem add(void *ctx,KeroMenu m,const char *label,const char *description,KeroActionFn fn,void *user) {
    (void)ctx; assert(m==9 && *label && *description && fn && rows<40);
    labels[rows]=label; actions[rows]=fn; users[rows]=user; return ++rows;
}
static KeroItem info(void *ctx,KeroMenu m,const char *label,const char *desc,KeroTextFn fn,void *user) {
    (void)ctx; (void)user; assert(m==9 && *label && *desc); status=fn; return 8;
}
static int32_t bind_tick(void *ctx,KeroTickFn fn,void *user) { (void)ctx; (void)user; menu_tick=fn; return 0; }
static uint32_t current_state(void *ctx) { (void)ctx; return flags; }
static unsigned find_menu(const char *needle) {
    for (unsigned i=0;i<rows;i++) if (strstr(labels[i],needle)) return i;
    assert(!"menu item not found"); return 0;
}

int main(int argc,char **argv) {
    (void)argv;
    version=123; assert(!plugin_start() && !commands && strstr(last,"1.0.2.1"));
    version=1794606036;
    missing=0x6471F11FF69D8A77ULL; assert(!plugin_start() && !commands && strstr(last,"Missing native"));
    missing=0; assert(plugin_start());
    record=argc==2; frame(100); record=false;
    assert(texts && boxes && !images && strstr(hud,"Jason|") && strstr(hud,"15%|") && strstr(hud,"5%|") && strstr(hud,"All good|"));
    unsigned clean_boxes=boxes;
    unsigned total=commands; frame(16); assert(commands==total && texts && boxes);
    puts("PASS  build/native guards, slower starting meters (15%/5%), sample throttling");

    /* Character switching, marking, visits, verified restroom animations + toilet_pee & flush foley */
    who=0x072B3FF4; key(33,false); /* mark spot for Jason */
    gestures=0; scenario=0; foley=0; last_foley[0]=0;
    key(34,true); /* quick leak for Jason -> triggers Pee (Male) 0xA1FE7ED0 + toilet_pee foley! */
    assert(strstr(hud,"Quick leak") && scenario==0xA1FE7ED0u && foley==1 && strstr(last_foley,"toilet_pee"));
    frame(1000); frame(1000); assert(disk.player[0].level[0]==0 && strstr(last_foley,"flush"));
    who=0xD058819F; frame(100); assert(strstr(hud,"Lucia|"));
    onfoot=false; key(33,false); assert(strstr(last,"foot"));
    onfoot=true;
    key(34,false); assert(strstr(hud,"Using restroom") && scenario==0xCF24DD08u);
    for (int i=0;i<4;i++) frame(1000);
    assert(disk.player[1].level[1]==0 && strstr(last_foley,"flush"));
    puts("PASS  character switches, saved spots, Pee/ChairIll + toilet_pee & flush foley");

    /* Stock Kerosene 36-row menu (ABI v1) */
    KeroseneAddonInfoV1 about={0};
    assert(!kerosene_addon_info(&about) && about.abi_major==1 && !strcmp(about.version,"0.8.0"));
    KeroseneApiV1 api={.size=sizeof api,.abi_major=1,.register_tick=bind_tick,.menu_create=menu,
                        .add_action=add,.add_info=info,.get_state=current_state};
    assert(!kerosene_addon_init(&api) && rows==36 && status && menu_tick);
    unsigned idx_clean=find_menu("Instant clean"), idx_pause=find_menu("Pause"),
             idx_hud_pos=find_menu("Move bars"), idx_splat=find_menu("screen splat"),
             idx_debuff=find_menu("desperation & accident debuff"),
             idx_mini=find_menu("Hold-It minigame"),
             idx_acc=find_menu("bowel accident"), idx_acc_wet=find_menu("bladder accident"),
             idx_meal=find_menu("missed meal"), idx_drink=find_menu("missed drink"),
             idx_hero=find_menu("Showcase Sweatpants"),
             idx_diaper_base=find_menu("White Diaper Base"),
             idx_diaper_mode=find_menu("Diaper Shell"),
             idx_export=find_menu("Export worn pants"),
             idx_reload=find_menu("Reload custom .OBJ"), idx_mess_style=find_menu("Messing style"),
             idx_wet_style=find_menu("Wetting style"), idx_clear_prev=find_menu("Clear live preview"),
             idx_mesh=find_menu("3D pants mesh"), idx_bones=find_menu("garment bones"),
             idx_widen=find_menu("box widen"), idx_tint=find_menu("pants-only wet/mess tint"),
             idx_dirt=find_menu("lower-zone darkening"), idx_diag=find_menu("diagnostics"),
             idx_timed_wet=find_menu("Timed bladder");
    (void)idx_clean; (void)idx_acc_wet; (void)idx_timed_wet;
    actions[idx_pause](users[idx_pause]); frame(1);
    char out[160]; status(NULL,out,sizeof out); assert(!strcmp(out,"Paused"));
    actions[idx_pause](users[idx_pause]); frame(1); frame(100); assert(texts>0);
    /* Cycle all 3 HUD dock positions */
    actions[idx_hud_pos](users[idx_hud_pos]); frame(100); assert(strstr(last,"Beside"));
    actions[idx_hud_pos](users[idx_hud_pos]); frame(100); assert(strstr(last,"Above"));
    actions[idx_hud_pos](users[idx_hud_pos]); frame(100); assert(strstr(last,"Below"));
    puts("PASS  Stock Kerosene 0.8.0 36-row menu, 3 HUD dock positions, status telemetry & pause");

    /* 50% / 80% / 100% desperation strain + grumble audio + Hold-It Minigame HUD + procedural BN_ACT_HOLD */
    who=0x072B3FF4; writes=0;
    assert(plugin_start()); frame(100);
    cam_shakes=0; foley=0; last_foley[0]=0; last_move_rate=1.0f; last_stam_mult=1.0f;
    for (int i=0;i<3;i++) { actions[idx_drink](users[idx_drink]); frame(100); }
    assert(strstr(hud,"Getting full|") && last_stam_mult>1.05f && fabsf(last_move_rate-1.0f)<0.001f);
    for (int i=0;i<2;i++) { actions[idx_drink](users[idx_drink]); frame(100); }
    assert(strstr(hud,"Desperate!|") && strstr(hud,"DEBUFF:") && last_move_rate<0.95f && cam_shakes>=1);
    assert(foley>=1 && strstr(last_foley,"grumble"));
    for (int i=0;i<2;i++) { actions[idx_drink](users[idx_drink]); frame(100); }
    frame(100);
    assert(strstr(hud,"HOLD IT!  [H]|") && last_move_rate<0.88f && sent.action_kind==BN_ACT_HOLD && sent.action_pose>0.2f);
    flags=KEROSENE_STATE_MENU_OPEN; menu_tick(NULL,0.016); frame(16);
    assert(!strstr(hud,"HOLD IT!  [H]|"));
    flags=0; menu_tick(NULL,0.016); frame(16);
    assert(strstr(hud,"HOLD IT!  [H]|"));
    actions[idx_mini](users[idx_mini]); frame(100);
    assert(!strstr(hud,"HOLD IT!  [H]|"));
    actions[idx_mini](users[idx_mini]); frame(100);
    puts("PASS  50%/80%/100% desperation, grumble foley, Hold-It [H] HUD & BN_ACT_HOLD posture");

    /* 3-stage stacking + Squat scenario + procedural BN_ACT_MESS + peak halt + big splat + Instant Clean */
    who=0x072B3FF4; writes=0;
    assert(plugin_start()); frame(100);
    gestures=foley=active_frames=resets=dirt_set_calls=dirt_reset_calls=cam_shakes=0; scenario=0;
    actions[idx_meal](users[idx_meal]); frame(100);
    actions[idx_meal](users[idx_meal]); frame(100);
    key(35,true); /* bowel accident -> JOLT_SHAKE + Squat scenario + BN_ACT_MESS strain pose + foley! */
    assert(disk.player[0].stains==SOILED && cam_shakes==1);
    steps(4);
    assert(foley>=1 && strstr(last_foley,"accident_bulky"));
    assert((scenario==0x14EF9BBAu || scenario==0x42ABB12Bu) && sent.action_kind==BN_ACT_MESS && sent.action_pose>0.3f);
    assert(last_move_rate<0.55f); /* Peak involuntary halt/stumble during active release */
    steps(26); assert(fabsf(sent.amount-1.0f)<0.001f && sent.mess_type==BN_MESS_BULKY && sent.mess_stage==1);
    assert(set_ped_a==11 && set_ped_b==0xFEEDBEEF00112233ULL);
    steps(45); assert(strstr(hud,"Full blowout|") && strstr(hud,"DEBUFF:") && last_move_rate>=0.74f && last_move_rate<0.92f);
    steps(6); assert(images==1 && last_img_tex==102);
    flags=KEROSENE_STATE_MENU_OPEN; menu_tick(NULL,0.016); frame(16);
    assert(images==0);
    flags=0; menu_tick(NULL,0.016); frame(16);
    assert(images==1 && last_img_tex==102);
    actions[idx_acc](users[idx_acc]); frame(100);
    assert(sent.mess_stage==2);
    steps(75); assert(strstr(hud,"Double mess|"));
    actions[idx_acc](users[idx_acc]); frame(100);
    assert(sent.mess_stage==3);
    steps(75); assert(strstr(hud,"Overloaded|") && last_move_rate<0.82f);
    unsigned w_before=writes;
    key(8,true); frame(100);
    assert(!disk.player[0].stains && sent.amount==0.f && sent.wet_amount==0.f && writes==w_before+1);
    assert(fabsf(last_move_rate-1.0f)<0.001f && fabsf(last_stam_mult-1.0f)<0.001f);
    assert(strstr(hud,"All good|") && images==0 && boxes<=clean_boxes+6);
    puts("PASS  Squat scenario, BN_ACT_MESS strain pose, peak halt, big splat & Alt+Bksp reset");

    /* All 8 persistent Alt+7 preview modes + Clear Preview */
    fixture_id=0; who=0xD058819F; writes=0;
    dirt_set_calls=dirt_reset_calls=0;
    assert(plugin_start()); frame(100);
    key(55,true); frame(100); assert(sent.mess_type==BN_MESS_HEAVY && sent.mess_stage==1 && !writes);
    key(55,true); frame(100); assert(sent.mess_type==BN_MESS_BULKY && sent.mess_stage==1);
    key(55,true); frame(100); assert(sent.mess_type==BN_MESS_LOOSE && sent.mess_stage==1);
    key(55,true); frame(100); assert(sent.mess_type==BN_MESS_BULKY && sent.mess_stage==3 && strstr(hud,"Prev: Overloaded|"));
    key(55,true); frame(100); assert(sent.wet_type==BN_WET_LEAK && fabsf(sent.wet_amount-1.f)<0.001f && (sent.flags&BN_FLAG_TINT));
    key(55,true); frame(100); assert(sent.wet_type==BN_WET_FULL && (sent.flags&BN_FLAG_TINT));
    key(55,true); frame(100); assert(sent.wet_type==BN_WET_DRENCH && (sent.flags&BN_FLAG_TINT));
    key(55,true); frame(100); assert(sent.mess_type==BN_MESS_BULKY && sent.wet_type==BN_WET_FULL);
    steps(6); assert(images==2);
    actions[idx_dirt](users[idx_dirt]); frame(100); assert(dirt_set_calls==1);
    actions[idx_clear_prev](users[idx_clear_prev]); frame(100);
    assert(sent.amount==0.f && sent.wet_amount==0.f && dirt_reset_calls==1 && !writes && images==0);
    puts("PASS  8-mode Alt+7 live preview + dual big drawImage splats + zero PED wetness calls");

    /* Alt + Delete (VK 46) Total Drench pee accident -> Lucia Squat + wet_drench foley + Mirror Oversink + wash foley */
    assert(plugin_start()); frame(100);
    foley=0; cam_shakes=0; scenario=0;
    actions[idx_wet_style](users[idx_wet_style]); frame(1);
    actions[idx_wet_style](users[idx_wet_style]); frame(1);
    actions[idx_wet_style](users[idx_wet_style]); frame(1);
    assert(strstr(last,"Total drench"));
    key(46,true);
    assert(disk.player[1].stains==WET && cam_shakes==1);
    steps(4); assert(foley>=1 && strstr(last_foley,"wet_drench") && scenario==0x14EF9BBAu && sent.action_kind==BN_ACT_PEE);
    steps(70); assert(strstr(hud,"Total drench|") && last_move_rate<0.92f);
    steps(6); assert(images==1 && last_img_tex==101);
    fixture_id=0x82006a5f7b617900ULL; scenario=0; last_foley[0]=0;
    key(34,false); frame(100); assert(scenario==0x1F808E07u && strstr(last_foley,"wash"));
    frame(1500); frame(1500);
    assert(!disk.player[1].stains && sent.wet_amount==0.f && fabsf(last_move_rate-1.0f)<0.001f && images==0);
    puts("PASS  Alt+Delete pee hotkey, Lucia Squat, wet_drench foley, yellow splat & wash foley");

    /* Showcase Sweatpants + White Diaper Base + visual_busy equip persistence + Diaper Shell mode + OBJ commands */
    mock_busy=true;
    actions[idx_hero](users[idx_hero]); frame(100); assert(sent.cmd_seq==1 && sent.cmd_code==BN_CMD_EQUIP_HERO && sent.who==1);
    /* Next frame while streaming (mock_busy=true) must keep sending live actor (who==1, NOT who==-1!) */
    frame(100); assert(sent.who==1);
    mock_busy=false;
    actions[idx_diaper_base](users[idx_diaper_base]); frame(100); assert(sent.cmd_seq==2 && sent.cmd_code==BN_CMD_EQUIP_DIAPER_BASE);
    actions[idx_diaper_mode](users[idx_diaper_mode]); frame(100); assert((sent.flags&BN_FLAG_DIAPER_SHELL) && sent.who==1);
    actions[idx_diaper_mode](users[idx_diaper_mode]); frame(100); assert(!(sent.flags&BN_FLAG_DIAPER_SHELL));
    actions[idx_export](users[idx_export]); frame(100); assert(sent.cmd_seq==3 && sent.cmd_code==BN_CMD_EXPORT_OBJ);
    actions[idx_reload](users[idx_reload]); frame(100); assert(sent.cmd_seq==4 && sent.cmd_code==BN_CMD_RELOAD_MORPH);
    actions[idx_splat](users[idx_splat]); frame(1);
    actions[idx_debuff](users[idx_debuff]); frame(1);
    actions[idx_mess_style](users[idx_mess_style]); frame(1); assert(strstr(last,"Heavy load"));
    actions[idx_mesh](users[idx_mesh]); frame(1);
    actions[idx_bones](users[idx_bones]); frame(1);
    actions[idx_widen](users[idx_widen]); frame(1);
    actions[idx_tint](users[idx_tint]); frame(1);
    actions[idx_diag](users[idx_diag]); frame(100);
    assert(sent.diag_seq==1);
    key(57,true); assert(strstr(last,"Bones(10)") && strstr(last,"Tint on") && strstr(last,"(Standalone)"));
    kerosene_addon_shutdown();
    puts("PASS  Showcase Sweatpants, White Diaper Base, visual_busy persistence, Diaper Shell & OBJ commands");
    return 0;
}
