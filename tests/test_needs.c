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
    s.cfg.minutes[0]=1;
    s.cfg.minutes[1]=2;
    seconds(12);
    assert(percent(s.save.player[JASON].level[0])==45);
    assert(percent(s.save.player[JASON].level[1])==20);
    p.who=LUCIA;
    tick(100,NO_ACTION);
    seconds(6);
    assert(percent(s.save.player[LUCIA].level[0])==35);
    assert(percent(s.save.player[JASON].level[0])==45);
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
    puts("PASS  per-player timing, pause, large gaps, timer wrap");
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
    assert(!s.visit.active && s.save.player[0].level[0]>=25);
    p.pos.x-=1;
    tick(0,USE_BOTH);
    seconds(1);
    tick(0,USE_BOTH);
    assert(!s.visit.active);
    tick(0,USE_BOTH);
    seconds(3);
    p.who=LUCIA;
    tick(1000,NO_ACTION);
    assert(!s.visit.active && s.save.player[1].level[0]==25);
    tick(0,USE_BOTH);
    p.on_foot=false;
    seconds(1);
    assert(!s.visit.active && s.save.player[1].level[0]>0);
    p.on_foot=true;
    tick(0,USE_BLADDER);
    seconds(2);
    assert(s.save.player[1].level[0]==0 && s.save.player[1].level[1]==10);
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
static void warnings(void) {
    reset();
    s.cfg.minutes[0]=1; s.cfg.grace_sec=10;
    seconds(27);
    assert(strstr(s.notice,"70%"));
    seconds(12);
    assert(strstr(s.notice,"90%"));
    seconds(6);
    assert(strstr(s.notice,"full"));
    seconds(9);
    assert(s.save.player[0].level[0]==100);
    seconds(1);
    assert(s.save.player[0].level[0]==0 && s.save.player[0].stains==WET);
    assert(s.save.player[0].level[1]>10);
    tick(0,MARK); tick(0,USE_BOTH); seconds(4);
    assert(!s.save.player[0].stains);
    s.cfg.grace_sec=0;
    s.cfg.minutes[1]=1;
    seconds(600);
    assert(s.save.player[0].level[0]==100 && s.save.player[0].level[1]==100);
    assert(!s.save.player[0].stains);
    puts("PASS  70 / 90 / 100, grace period, cleanup, accidents disabled");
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
    s.cfg.grace_sec=10;
    p.portions[MEAL]=1; tick(0,NO_ACTION);
    assert(a->level[0]==29 && a->level[1]==38 && strstr(s.notice,"Meal"));
    p.portions[MEAL]=0; p.portions[SNACK]=1;
    tick(0,NO_ACTION);
    assert(a->level[0]==31 && a->level[1]==50 && strstr(s.notice,"Snack"));
    p.portions[SNACK]=0; p.portions[COFFEE]=1;
    tick(0,NO_ACTION); p.portions[COFFEE]=0;
    assert(a->level[0]==61 && a->level[1]==58 && strstr(s.notice,"Coffee"));
    p.portions[SHAKE]=1; tick(0,NO_ACTION); p.portions[SHAKE]=0;
    assert(a->level[0]==79 && a->level[1]==70);
    tick(0,LOG_MEAL); tick(0,LOG_MEAL); assert(a->level[1]==100);
    seconds(9); assert(a->stains==0 && a->level[1]==100);
    seconds(1); assert(a->stains==SOILED && a->level[1]==0 && a->level[0]>87);
    tick(0,LOG_DRINK); seconds(10); assert(a->stains==(WET|SOILED));
    assert(a->level[0]==0 && a->level[1]>1);
    p.fixture=WASH; double old=a->level[1];
    tick(0,USE_BOTH); assert(s.visit.wash && s.visit.active);
    seconds(3); assert(!a->stains && a->level[1]==old);
    tick(0,LOG_DRINK); tick(0,ACCIDENT);
    assert(a->stains==SOILED && !a->level[1] && a->level[0]==24);
    p.fixture=URINAL; tick(0,USE_BOTH); assert(!s.visit.both);
    seconds(2); assert(!a->level[0] && a->stains==SOILED);
    p.fixture=TOILET; tick(0,MARK); assert(!s.save.count);
    tick(0,USE_BOTH); assert(s.visit.active); seconds(1);
    p.fixture=NONE; seconds(1); assert(!s.visit.active && a->stains==SOILED);
    p.fixture=PORTABLE; tick(0,USE_BOTH); seconds(4); assert(!a->stains && !s.save.count);
    tick(0,LOG_MEAL);
    p.fixture=STALL; tick(0,USE_BOTH); seconds(4); assert(!a->level[1] && !a->level[0]);
    puts("PASS  five serving types, natural and manual accidents, urinal, sink, toilet, stall");
}
int main(void) {
    profiles(); visits(); geography(); warnings(); storage(); food_and_clothes();
    return 0;
}
