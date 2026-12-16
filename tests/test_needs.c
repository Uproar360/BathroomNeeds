/* Run with assertions enabled, as described in BUILD.txt. */
#include "../source/needs.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static Needs s;
static Sample p;
static void tick(unsigned elapsed,Action a) {
    p.ms+=elapsed;
    needs_step(&s,p,a);
}
static void seconds(int n) { while (n-->0) tick(1000,NO_ACTION); }
static void reset(void) {
    needs_init(&s);
    p=(Sample){.active=true,.on_foot=true,.who=JASON,.pos={51,80,5},.ms=1200};
    tick(0,NO_ACTION);
}
static void profiles(void) {
    reset();
    /* Verify slower default pacing (120m bladder, 300m bowels, starting at 15% / 5%) */
    assert(s.cfg.minutes[BLADDER]==120 && s.cfg.minutes[BOWELS]==300);
    assert(percent(s.save.player[JASON].level[0])==15 && percent(s.save.player[JASON].level[1])==5);
    s.cfg.minutes[0]=1;
    s.cfg.minutes[1]=2;
    seconds(12);
    assert(percent(s.save.player[JASON].level[0])==35);
    assert(percent(s.save.player[JASON].level[1])==15);
    p.who=LUCIA;
    tick(100,NO_ACTION);
    seconds(6);
    assert(percent(s.save.player[LUCIA].level[0])==25);
    assert(percent(s.save.player[JASON].level[0])==35);
    double f=s.save.player[LUCIA].level[0];
    tick(0,NO_ACTION);
    tick(240000,NO_ACTION);
    assert(s.save.player[LUCIA].level[0]==f);
    p.active=false;
    seconds(60);
    p.active=true;
    tick(100,NO_ACTION);
    assert(s.save.player[LUCIA].level[0]==f);
    tick(20,PAUSE_SIM);
    seconds(60);
    tick(20,PAUSE_SIM);
    tick(100,NO_ACTION);
    assert(s.save.player[LUCIA].level[0]==f);
    p.ms=UINT32_MAX-200;
    tick(0,NO_ACTION);
    tick(1000,NO_ACTION);
    assert(fabs(s.save.player[LUCIA].level[0]-f-100.0/60)<0.00001);
    puts("PASS  slower default pacing, per-player timing, pause, large gaps, timer wrap");
}
static void visits(void) {
    reset();
    p.on_foot=false;
    tick(0,MARK);
    assert(s.save.count==0);
    p.on_foot=true;
    tick(50,USE_BOTH);
    assert(!s.visit.active);
    tick(20,MARK);
    assert(s.nearest.inside && s.save.count==1 && s.flush);
    p.pos.z+=3;
    tick(50,USE_BOTH);
    assert(!s.nearest.inside && !s.visit.active);
    p.pos.z-=3;
    tick(50,USE_BOTH);
    assert(s.visit.active);
    seconds(3);
    p.pos.x+=1;
    tick(1000,NO_ACTION);
    assert(!s.visit.active && s.save.player[0].level[0]>=15);
    p.pos.x-=1;
    tick(0,USE_BOTH);
    seconds(1);
    tick(0,USE_BOTH);
    assert(!s.visit.active);
    tick(0,USE_BOTH);
    seconds(3);
    p.who=LUCIA;
    tick(1000,NO_ACTION);
    assert(!s.visit.active && s.save.player[1].level[0]==15);
    tick(0,USE_BOTH);
    p.on_foot=false;
    seconds(1);
    assert(!s.visit.active && s.save.player[1].level[0]>0);
    p.on_foot=true;
    tick(0,USE_BLADDER);
    seconds(2);
    assert(s.save.player[1].level[0]==0 && s.save.player[1].level[1]==5);
    assert(s.save.player[0].level[0]>0);
    tick(0,USE_BOTH);
    seconds(3);
    assert(s.visit.active && s.save.player[1].level[1]>0);
    seconds(1);
    assert(!s.visit.active && s.save.player[1].level[1]==0);
    tick(0,USE_BOTH);
    assert(!s.visit.active);
    puts("PASS  use, quick stop, floor height, movement, vehicles, cancellation, character switch");
}
static void geography(void) {
    reset();
    Vec centers[3]={{629.6f,-2078.8f,1},{2033.9f,1436.2f,3},{-2800.1f,6233.1f,10}};
    for (int i=0;i<3;i++) {
        p.pos=centers[i];
        tick(50,NO_ACTION);
        assert(!s.nearest.inside && s.nearest.id==i);
        tick(0,USE_BOTH); assert(!s.visit.active);
        p.pos.x+=15.1f;
        tick(0,NO_ACTION);
        assert(!s.nearest.inside && !strcmp(s.nearest.direction,"W"));
    }
    p.pos=centers[0];
    tick(0,MARK);
    p.pos.x+=3;
    tick(0,NO_ACTION);
    assert(s.nearest.id==PUBLIC_COUNT && !s.nearest.inside);
    p.pos=centers[0];
    tick(0,MARK);
    seconds(4);
    tick(0,MARK);
    assert(s.save.count==1 && s.confirm_ms>0);
    tick(200,MARK);
    assert(s.save.count==0 && !s.nearest.inside);
    s.cfg.public_areas=false;
    tick(0,USE_BOTH);
    assert(s.nearest.id==-1 && !s.visit.active);
    for (int i=0;i<MAX_SPOTS+1;i++) { p.pos.x+=4; tick(50,MARK); }
    assert(s.save.count==MAX_SPOTS);
    p.pos=s.save.spots[3];
    Vec after=s.save.spots[4];
    tick(0,MARK); tick(100,MARK);
    assert(s.save.count==MAX_SPOTS-1 && s.save.spots[3].x==after.x);
    p.pos=(Vec){NAN,23,45};
    tick(0,MARK);
    assert(!s.prev.active);
    puts("PASS  three public areas, exact overrides, removal, limits, invalid positions");
}
static void warnings_and_minigame(void) {
    /* 1. Test 50 / 80 / 100 warnings + passive grace countdown when minigame is OFF */
    reset();
    s.cfg.minutes[0]=1; s.cfg.grace_sec=10; s.cfg.minigame=false;
    seconds(21); /* 15% + 35% = 50% */
    assert(strstr(s.notice,"50%") && s.cue==B50);
    seconds(18); /* 50% + 30% = 80% */
    assert(strstr(s.notice,"80%") && s.cue==B80 && s.jolt_amp>0.15f);
    seconds(12); /* 80% + 20% = 100% */
    assert(strstr(s.notice,"full") && s.cue==B100);
    seconds(9);
    assert(s.save.player[0].level[0]==100);
    seconds(1);
    assert(s.save.player[0].level[0]==0 && s.save.player[0].stains==WET);
    tick(0,MARK); tick(0,USE_BOTH); seconds(4);
    assert(!s.save.player[0].stains);

    /* 2. Test active 100% Hold-It timing minigame (hit restores control, miss drops control, 0 -> accident) */
    reset();
    s.cfg.minutes[0]=1; s.cfg.grace_sec=20; s.cfg.minigame=true;
    s.save.player[0].level[0]=99.5;
    seconds(1);
    assert(s.save.player[0].level[0]==100 && s.hold.active && s.hold.need_mask==WET);
    float c_start=s.hold.control;
    seconds(2);
    assert(s.hold.active && s.hold.control < c_start);
    /* Force cursor into green zone and press HOLD_TAP -> hit! */
    s.hold.cursor = s.hold.zone_pos;
    float before_hit = s.hold.control;
    float old_w = s.hold.zone_width;
    tick(50, HOLD_TAP);
    assert(s.hold.hits==1 && s.hold.last_result==1 && s.hold.control > before_hit && s.hold.zone_width < old_w);
    /* Force cursor outside green zone and press HOLD_TAP -> miss + jolt! */
    s.hold.cursor = s.hold.zone_pos > 0.5f ? 0.02f : 0.98f;
    float before_miss = s.hold.control;
    tick(50, HOLD_TAP);
    assert(s.hold.misses==1 && s.hold.last_result==-1 && s.hold.control < before_miss - 15.0f && s.jolt_amp > 0.30f);
    /* Ignoring the minigame drains control to 0 and triggers accident */
    for (int i=0; i<30 && s.hold.active; ++i) seconds(1);
    assert(!s.hold.active && s.save.player[0].stains==WET && s.save.player[0].level[0]==0);

    /* 3. Accidents disabled (grace_sec == 0) never starts minigame or triggers accident */
    s.cfg.grace_sec=0;
    s.cfg.minutes[1]=1;
    seconds(600);
    assert(s.save.player[0].level[0]==100 && s.save.player[0].level[1]==100);
    assert(!s.hold.active && s.save.player[0].stains==WET);
    puts("PASS  50 / 80 / 100 tiers, Hold-It minigame (hit/miss/fail), passive grace, accidents disabled");
}
static void storage(void) {
    reset();
    p.pos=(Vec){-3456.123f,555.89f,17.23f};
    tick(50,MARK);
    seconds(3);
    s.save.player[1].level[1]=100;
    s.save.player[1].full_ms[1]=375;
    s.save.player[1].stains=SOILED|WET;
    FILE *f=tmpfile();
    assert(f && write_state(f,&s.save));
    rewind(f);
    Save copy={0};
    assert(read_state(f,&copy));
    fclose(f);
    assert(copy.count==1 && fabsf(copy.spots[0].x-p.pos.x)<0.002f);
    assert(copy.player[1].stains==(SOILED|WET) && copy.player[1].full_ms[1]==375);
    assert(fabs(copy.player[0].level[0]-s.save.player[0].level[0])<0.000001);
    const char *bad[]={"","Other\n","Bath1\n0 0 0 0 0\n","Bath1\n0 0 0 0 0\n0 0 0 0 0\n129\n",
        "Bath1\n-1 0 0 0 0\n0 0 0 0 0\n0\n","Bath1\n0 0 0 0 0\n0 0 0 0 0\n1\n0 0 0\n",
        "Bath1\n0 0 0 0 0\n0 0 0 0 0\n0\nextra\n"};
    for (unsigned i=0;i<sizeof bad/sizeof bad[0];i++) {
        f=tmpfile(); assert(f); fputs(bad[i],f); rewind(f);
        assert(!read_state(f,&copy) && copy.count==1);
        fclose(f);
    }
    f=tmpfile(); assert(f);
    fputs("Bath1\n25000000 10000000 0 0 1\n0 0 0 0 0\n1\n1234 2000 3000\n",f);
    rewind(f); assert(read_state(f,&copy)); fclose(f);
    assert(copy.player[0].stains==SOILED && !copy.player[1].stains);
    assert(copy.count==1 && copy.player[0].level[1]==10 && fabsf(copy.spots[0].z-3)<.001f);
    f=tmpfile(); assert(f);
    fputs("Bath2\n0 0 0 0 4\n0 0 0 0 0\n0\n",f);
    rewind(f); assert(!read_state(f,&copy)); fclose(f);
    puts("PASS  v1 migration, v2 two-stain save and reload, invalid data rejection");
}
static void food_and_clothes(void) {
    reset();
    Profile *a=&s.save.player[0];
    s.cfg.grace_sec=10; s.cfg.minigame=false;
    p.portions[MEAL]=1; tick(0,NO_ACTION);
    assert(a->level[0]==18 && a->level[1]==21 && strstr(s.notice,"Meal"));
    p.portions[MEAL]=0; p.portions[SNACK]=1;
    tick(0,NO_ACTION);
    assert(a->level[0]==19 && a->level[1]==28 && strstr(s.notice,"Snack"));
    p.portions[SNACK]=0; p.portions[COFFEE]=1;
    tick(0,NO_ACTION); p.portions[COFFEE]=0;
    assert(a->level[0]==37 && a->level[1]==33 && strstr(s.notice,"Coffee"));
    p.portions[SHAKE]=1; tick(0,NO_ACTION); p.portions[SHAKE]=0;
    assert(a->level[0]==48 && a->level[1]==40);
    for (int i=0;i<4;i++) tick(0,LOG_MEAL);
    assert(a->level[1]==100);
    seconds(9); assert(a->stains==0 && a->level[1]==100);
    seconds(1); assert(a->stains==SOILED && a->level[1]==0 && a->level[0]>60);
    for (int i=0;i<3;i++) tick(0,LOG_DRINK);
    assert(a->level[0]==100);
    seconds(10); assert(a->stains==(WET|SOILED));
    assert(a->level[0]==0 && a->level[1]>0);
    p.fixture=WASH; double old=a->level[1];
    tick(0,USE_BOTH); assert(s.visit.wash && s.visit.active);
    seconds(3); assert(!a->stains && a->level[1]==old);
    tick(0,LOG_DRINK); tick(0,ACCIDENT);
    assert(a->stains==SOILED && !a->level[1] && a->level[0]==14);
    p.fixture=URINAL; tick(0,USE_BOTH); assert(!s.visit.both);
    seconds(2); assert(!a->level[0] && a->stains==SOILED);
    p.fixture=TOILET; tick(0,MARK); assert(!s.save.count);
    tick(0,USE_BOTH); assert(s.visit.active); seconds(1);
    p.fixture=NONE; seconds(1); assert(!s.visit.active && a->stains==SOILED);
    p.fixture=PORTABLE; tick(0,USE_BOTH); seconds(4); assert(!a->stains && !s.save.count);
    tick(0,LOG_MEAL);
    p.fixture=STALL; tick(0,USE_BOTH); seconds(4); assert(!a->level[1] && !a->level[0]);

    /* Audit regression: INSTANT_CLEAN while paused as Lucia cleans Lucia, NOT Jason! */
    reset();
    s.save.player[JASON].stains = WET;
    p.who = LUCIA; tick(100, NO_ACTION);
    s.save.player[LUCIA].stains = SOILED;
    tick(100, PAUSE_SIM);
    Sample paused_s = {.who = -1};
    needs_step(&s, paused_s, INSTANT_CLEAN);
    assert(s.save.player[LUCIA].stains == 0 && s.save.player[JASON].stains == WET);
    puts("PASS  five serving types, natural/manual accidents, fixtures & paused Lucia INSTANT_CLEAN");
}
int main(void) {
    profiles(); visits(); geography(); warnings_and_minigame(); storage(); food_and_clothes();
    return 0;
}
