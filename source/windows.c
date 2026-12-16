#include "tracking.h"
#include <mmsystem.h>
#include <errno.h>
#include <wchar.h>

static wchar_t voice_dir[2048], ini[2048], legacy[2048], state_path[2048], temp_path[2048];

static unsigned setting(const wchar_t *key,unsigned def,unsigned min,unsigned max) {
    unsigned v=GetPrivateProfileIntW(L"Needs",key,(int)def,ini);
    return (v>=min && v<=max) ? v : def;
}

bool load_files(Needs *s) {
    /* .asi may run out of ViceHook's temporary directory. The host DLL stays
       in the real mods directory. Never use the game working directory. */
    wchar_t path[2000];
    HMODULE vh=GetModuleHandleW(L"ViceHook.dll");
    if (!vh) return false;
    DWORD n=GetModuleFileNameW(vh,path,2000);
    if (!n || n>=2000) return false;
    wchar_t *file=wcsrchr(path,L'\\');
    if (!file) return false;
    file[1]=0;
    swprintf(voice_dir,2048,L"%lsBathroomNeeds\\voices",path);
    swprintf(ini,2048,L"%lsBathroomNeeds.ini",path);
    swprintf(legacy,2048,L"%lsBathroomNeeds.state",path);
    swprintf(state_path,2048,L"%lsBathroomNeeds.v2.state",path);
    swprintf(temp_path,2048,L"%lsBathroomNeeds.v2.state.tmp",path);
    s->cfg.minutes[BLADDER]=setting(L"BladderMinutes",30,1,480);
    s->cfg.minutes[BOWELS]=setting(L"BowelMinutes",75,1,480);
    unsigned grace=setting(L"GraceSeconds",120,0,1800);
    s->cfg.grace_sec=(grace && grace<10) ? 10 : grace;
    s->cfg.always_show=setting(L"AlwaysShow",1,0,1)!=0;
    s->cfg.public_areas=setting(L"PublicAreas",1,0,1)!=0;
    s->cfg.camera=setting(L"CheckGameplayCamera",1,0,1)!=0;
    s->cfg.mark_key=setting(L"MarkKey",33,8,254);
    s->cfg.use_key=setting(L"UseKey",34,8,254);
    if (s->cfg.mark_key==s->cfg.use_key) {
        s->cfg.mark_key=33;
        s->cfg.use_key=34;
        logLine("Bathroom Needs | Duplicate hotkeys. Using Page Up and Page Down.");
    }
    s->cfg.accident_key=setting(L"AccidentKey",35,8,254);
    if (s->cfg.accident_key==s->cfg.mark_key || s->cfg.accident_key==s->cfg.use_key) {
        s->cfg.accident_key=35;
        s->cfg.mark_key=33;
        s->cfg.use_key=34;
    }
    s->cfg.wet_accident_key=setting(L"WetAccidentKey",46,8,254);
    if (s->cfg.wet_accident_key==s->cfg.accident_key || s->cfg.wet_accident_key==s->cfg.use_key ||
        s->cfg.wet_accident_key==s->cfg.mark_key) {
        s->cfg.wet_accident_key=0;
        logLine("Bathroom Needs | Wet accident hotkey conflicts with another action and was disabled.");
    }
    s->cfg.voices=setting(L"VoiceLines",1,0,1)!=0;
    s->cfg.subtitles=setting(L"ReactionSubtitles",1,0,1)!=0;
    s->cfg.gestures=setting(L"ReactionAnimations",1,0,1)!=0;
    s->cfg.foley=setting(L"AccidentSounds",1,0,1)!=0;
    s->cfg.immersive=setting(L"HideDuringAccident",1,0,1)!=0;
    s->cfg.hide_meters=setting(L"RoleplayMode",0,0,1)!=0;
    s->cfg.preview_key=setting(L"PreviewKey",36,8,254);
    if (s->cfg.preview_key==s->cfg.accident_key || s->cfg.preview_key==s->cfg.wet_accident_key ||
        s->cfg.preview_key==s->cfg.use_key || s->cfg.preview_key==s->cfg.mark_key) {
        s->cfg.preview_key=0;
        logLine("Bathroom Needs | Preview hotkey conflicts with another action and was disabled.");
    }
    s->cfg.preview_toggle_key=setting(L"PreviewToggleKey",55,8,254);
    if (s->cfg.preview_toggle_key==s->cfg.accident_key || s->cfg.preview_toggle_key==s->cfg.wet_accident_key ||
        s->cfg.preview_toggle_key==s->cfg.use_key || s->cfg.preview_toggle_key==s->cfg.mark_key ||
        s->cfg.preview_toggle_key==s->cfg.preview_key) {
        s->cfg.preview_toggle_key=0;
        logLine("Bathroom Needs | Preview toggle hotkey conflicts with another action and was disabled.");
    }
    s->cfg.clean_key=setting(L"CleanKey",8,8,254);
    if (s->cfg.clean_key==s->cfg.accident_key || s->cfg.clean_key==s->cfg.wet_accident_key ||
        s->cfg.clean_key==s->cfg.use_key || s->cfg.clean_key==s->cfg.mark_key ||
        s->cfg.clean_key==s->cfg.preview_key || s->cfg.clean_key==s->cfg.preview_toggle_key) {
        s->cfg.clean_key=0;
        logLine("Bathroom Needs | Instant clean hotkey conflicts with another action and was disabled.");
    }
    s->cfg.watch_stats=setting(L"ConsumptionStats",1,0,1)!=0;
    s->cfg.watch_items=setting(L"ItemInteractions",1,0,1)!=0;
    s->cfg.watch_fixtures=setting(L"DetectFixtures",1,0,1)!=0;
    s->cfg.deform_strength=(int)setting(L"DeformStrength",115,0,200);
    s->cfg.mess_pref=setting(L"MessType",0,0,3);
    s->cfg.wet_pref=setting(L"WetType",0,0,3);
    s->cfg.garment_mesh=setting(L"GarmentMesh",1,0,1)!=0;
    s->cfg.garment_bones=setting(L"GarmentBones",1,0,1)!=0;
    s->cfg.garment_spring=setting(L"GarmentSpring",1,0,1)!=0;
    s->cfg.mesh_widen_box=setting(L"MeshWidenBox",1,0,1)!=0;
    s->cfg.pants_tint=setting(L"PantsTint",1,0,1)!=0;
    s->cfg.lower_dirt_zone=setting(L"LowerDirtZone",0,0,1)!=0;
    s->cfg.hud_pos=setting(L"HudPos",0,0,2);
    s->cfg.screen_splat=setting(L"ScreenSplat",1,0,1)!=0;
    s->cfg.accident_debuff=setting(L"AccidentDebuff",1,0,1)!=0;
    s->cfg.debug=setting(L"Diagnostics",0,0,1)!=0;
    FILE *f=_wfopen(state_path,L"rb");
    if (!f && errno==ENOENT) f=_wfopen(legacy,L"rb");
    if (!f) return errno==ENOENT;
    bool ok=read_state(f,&s->save);
    fclose(f);
    return ok;
}
bool save_files(const Needs *s) {
    FILE *f=_wfopen(temp_path,L"wb");
    if (!f) return false;
    bool ok=write_state(f,&s->save);
    if (fclose(f)) ok=false;
    if (ok && MoveFileExW(temp_path,state_path,MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(temp_path);
    return false;
}

bool voice_play(int who,const char *file,int variant) {
    if (!voice_dir[0] || who<0 || who>=PLAYERS || variant<1 || variant>3) return false;
    wchar_t clip[32], path[2200];
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,file,-1,clip,32)) return false;
    int length=swprintf(path,2200,L"%ls\\%lc\\%ls%d.wav",voice_dir,who==JASON?L'a':L'b',clip,variant);
    if (length<1 || length>=2200) return false;
    /* Never interrupt audio belonging to another PlaySound client. */
    return PlaySoundW(path,NULL,SND_ASYNC|SND_FILENAME|SND_NODEFAULT|SND_NOSTOP)!=0;
}
bool play_foley(unsigned variant) {
    if (!voice_dir[0] || variant<1 || variant>2) return false;
    wchar_t path[2200];
    int n=swprintf(path,2200,L"%ls\\accident%u.wav",voice_dir,variant);
    if (n<1 || n>=2200) return false;
    return PlaySoundW(path,NULL,SND_ASYNC|SND_FILENAME|SND_NODEFAULT|SND_NOSTOP)!=0;
}
bool play_foley_named(const char *prefix, unsigned variant) {
    if (!voice_dir[0] || !prefix || !*prefix || variant<1 || variant>2) return false;
    wchar_t tag[48], path[2200];
    if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,prefix,-1,tag,48)) return play_foley(variant);
    int n=swprintf(path,2200,L"%ls\\%ls%u.wav",voice_dir,tag,variant);
    if (n<1 || n>=2200) return play_foley(variant);
    if (GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES) return play_foley(variant);
    return PlaySoundW(path,NULL,SND_ASYNC|SND_FILENAME|SND_NODEFAULT|SND_NOSTOP)!=0;
}
int visual_write(const BNFrame *frame, BNTelemetry *tel) {
    BNChannel *c=bn_lock();
    if (!c) return -1;
    uint64_t now=GetTickCount64();
    c->stamp=now;
    c->frame=*frame;
    int live=(c->kero && now-c->kero<1500) ? 1 : 0;
    if (tel) {
        if (live) *tel=c->tel;
        else memset(tel,0,sizeof *tel);
    }
    bn_unlock();
    return live;
}
void needs_script(void) {
    bool supported=plugin_start();
    for (;;) {
        if (supported) plugin_update(GetTickCount64());
        scriptWait(supported ? 0 : 1000);
    }
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved) {
    (void)reserved;
    if (reason==DLL_PROCESS_ATTACH) {
        scriptRegister(module,needs_script);
        keyboardHandlerRegister(needs_keyboard);
    } else if (reason==DLL_PROCESS_DETACH) {
        bn_close();
        keyboardHandlerUnregister(needs_keyboard);
        scriptUnregister(module);
    }
    return TRUE;
}
