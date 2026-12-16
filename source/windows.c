#include "tracking.h"
#include "garment_standalone.h"
#include <mmsystem.h>
#include <errno.h>
#include <wchar.h>

static wchar_t voice_dir[2048], ini[2048], legacy[2048], state_path[2048], temp_path[2048];
static uint64_t g_local_ped_a, g_local_ped_b;
static bool g_local_used;

static unsigned setting(const wchar_t *key,unsigned def,unsigned min,unsigned max) {
    unsigned v=GetPrivateProfileIntW(L"Needs",key,(int)def,ini);
    return (v>=min && v<=max) ? v : def;
}

static bool is_reserved_alt_key(unsigned k) {
    return k==48 || k==56 || k==57 || k==219 || k==221;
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
    s->cfg.minutes[BLADDER]=setting(L"BladderMinutes",120,1,1440);
    s->cfg.minutes[BOWELS]=setting(L"BowelMinutes",300,1,1440);
    unsigned grace=setting(L"GraceSeconds",90,0,1800);
    s->cfg.grace_sec=(grace && grace<10) ? 10 : grace;
    s->cfg.always_show=setting(L"AlwaysShow",1,0,1)!=0;
    s->cfg.public_areas=setting(L"PublicAreas",1,0,1)!=0;
    s->cfg.camera=setting(L"CheckGameplayCamera",1,0,1)!=0;
    s->cfg.mark_key=setting(L"MarkKey",33,8,254);
    s->cfg.use_key=setting(L"UseKey",34,8,254);
    if (s->cfg.mark_key==s->cfg.use_key || is_reserved_alt_key(s->cfg.mark_key) || is_reserved_alt_key(s->cfg.use_key)) {
        s->cfg.mark_key=33;
        s->cfg.use_key=34;
        logLine("Bathroom Needs | Duplicate or reserved Mark/Use hotkeys. Using Page Up and Page Down.");
    }
    s->cfg.accident_key=setting(L"AccidentKey",35,8,254);
    if (s->cfg.accident_key==s->cfg.mark_key || s->cfg.accident_key==s->cfg.use_key ||
        is_reserved_alt_key(s->cfg.accident_key)) {
        s->cfg.accident_key=35;
    }
    s->cfg.wet_accident_key=setting(L"WetAccidentKey",46,8,254);
    if (s->cfg.wet_accident_key==s->cfg.accident_key || s->cfg.wet_accident_key==s->cfg.use_key ||
        s->cfg.wet_accident_key==s->cfg.mark_key || is_reserved_alt_key(s->cfg.wet_accident_key)) {
        s->cfg.wet_accident_key=0;
        logLine("Bathroom Needs | Wet accident hotkey conflicts with another action and was disabled.");
    }
    s->cfg.hold_key=setting(L"HoldKey",72,8,254);
    if (s->cfg.hold_key==s->cfg.mark_key || s->cfg.hold_key==s->cfg.use_key ||
        s->cfg.hold_key==s->cfg.accident_key || s->cfg.hold_key==s->cfg.wet_accident_key) {
        s->cfg.hold_key=72;
        logLine("Bathroom Needs | Hold-it minigame hotkey conflicted; reset to H (VK 72).");
    }
    s->cfg.subtitles=setting(L"ReactionSubtitles",1,0,1)!=0;
    s->cfg.gestures=setting(L"ReactionAnimations",1,0,1)!=0;
    s->cfg.foley=setting(L"AccidentSounds",1,0,1)!=0;
    s->cfg.immersive=setting(L"HideDuringAccident",1,0,1)!=0;
    s->cfg.hide_meters=setting(L"RoleplayMode",0,0,1)!=0;
    s->cfg.minigame=setting(L"DesperationMinigame",1,0,1)!=0;
    /* Default PreviewKey changed from 36 (VK_HOME) to 54 (Alt+6) so normal stock Kerosene's
       Spooner Mode (VK_HOME) is never triggered accidentally. */
    s->cfg.preview_key=setting(L"PreviewKey",54,8,254);
    if (s->cfg.preview_key==s->cfg.accident_key || s->cfg.preview_key==s->cfg.wet_accident_key ||
        s->cfg.preview_key==s->cfg.use_key || s->cfg.preview_key==s->cfg.mark_key ||
        is_reserved_alt_key(s->cfg.preview_key)) {
        s->cfg.preview_key=0;
        logLine("Bathroom Needs | Preview hotkey conflicts with another action and was disabled.");
    }
    s->cfg.preview_toggle_key=setting(L"PreviewToggleKey",55,8,254);
    if (s->cfg.preview_toggle_key==s->cfg.accident_key || s->cfg.preview_toggle_key==s->cfg.wet_accident_key ||
        s->cfg.preview_toggle_key==s->cfg.use_key || s->cfg.preview_toggle_key==s->cfg.mark_key ||
        s->cfg.preview_toggle_key==s->cfg.preview_key || is_reserved_alt_key(s->cfg.preview_toggle_key)) {
        s->cfg.preview_toggle_key=0;
        logLine("Bathroom Needs | Preview toggle hotkey conflicts with another action and was disabled.");
    }
    s->cfg.clean_key=setting(L"CleanKey",8,8,254);
    if (s->cfg.clean_key==s->cfg.accident_key || s->cfg.clean_key==s->cfg.wet_accident_key ||
        s->cfg.clean_key==s->cfg.use_key || s->cfg.clean_key==s->cfg.mark_key ||
        s->cfg.clean_key==s->cfg.preview_key || s->cfg.clean_key==s->cfg.preview_toggle_key ||
        is_reserved_alt_key(s->cfg.clean_key)) {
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
    s->cfg.diaper_mode=setting(L"DiaperMode",0,0,1)!=0;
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

static bool play_foley_impl(const char *prefix, unsigned variant, bool force) {
    if (!voice_dir[0] || variant<1 || variant>2) return false;
    DWORD flags = SND_ASYNC | SND_FILENAME | SND_NODEFAULT | (force ? 0u : SND_NOSTOP);
    wchar_t path[2200];
    if (prefix && *prefix) {
        wchar_t tag[48];
        if (MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,prefix,-1,tag,48)) {
            int n=swprintf(path,2200,L"%ls\\%ls%u.wav",voice_dir,tag,variant);
            if (n>0 && n<2200 && GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES)
                return PlaySoundW(path,NULL,flags)!=0;
        }
    }
    int n=swprintf(path,2200,L"%ls\\accident%u.wav",voice_dir,variant);
    if (n<1 || n>=2200) return false;
    return PlaySoundW(path,NULL,flags)!=0;
}
bool play_foley(unsigned variant) {
    return play_foley_impl(NULL, variant, false);
}
bool play_foley_named(const char *prefix, unsigned variant) {
    return play_foley_impl(prefix, variant, false);
}
bool play_foley_force(const char *prefix, unsigned variant) {
    return play_foley_impl(prefix, variant, true);
}

void visual_set_ped(uint64_t a, uint64_t b) {
    g_local_ped_a=a;
    g_local_ped_b=b;
}

bool visual_busy(void) {
    return bn_local_garment_busy() != 0;
}

int visual_write(const BNFrame *frame, BNTelemetry *tel) {
    uint64_t now=GetTickCount64();
    int ipc_live=0;
    BNChannel *c=bn_lock();
    if (c) {
        c->stamp=now;
        c->frame=*frame;
        ipc_live=(c->kero && now-c->kero<1500) ? 1 : 0;
        if (ipc_live && tel) *tel=c->tel;
        bn_unlock();
    }
    if (ipc_live) {
        if (g_local_used) {
            bn_local_garment_clear(now);
            g_local_used=false;
        }
        return 1;
    }
    /* Stock Kerosene.asi (or standalone without Kerosene): run built-in 1.0.2.1 garment runtime! */
    int local_ok=bn_local_garment_step(g_local_ped_a,g_local_ped_b,frame,now,tel);
    if (local_ok>0) {
        g_local_used=true;
        return 2;
    }
    if (tel) memset(tel,0,sizeof *tel);
    return c ? 0 : -1;
}

void needs_script(void) {
    bool supported=plugin_start();
    for (;;) {
        if (supported) plugin_update(GetTickCount64());
        scriptWait(supported ? 0 : 1000);
    }
}

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved) {
    if (reason==DLL_PROCESS_ATTACH) {
        scriptRegister(module,needs_script);
        keyboardHandlerRegister(needs_keyboard);
    } else if (reason==DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(needs_keyboard);
        scriptUnregister(module);
        bn_local_garment_shutdown(reserved!=NULL ? 1 : 0);
        if (!reserved && bn_channel && bn_mutex) {
            DWORD rc=WaitForSingleObject(bn_mutex,0);
            if (rc==WAIT_OBJECT_0 || rc==WAIT_ABANDONED) {
                bn_channel->stamp=0;
                memset(&bn_channel->frame,0,sizeof bn_channel->frame);
                bn_channel->frame.who=-1;
                ReleaseMutex(bn_mutex);
            }
        }
        bn_close();
    }
    return TRUE;
}
