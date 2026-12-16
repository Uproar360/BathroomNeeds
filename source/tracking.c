#include "tracking.h"
#include "ids.h"
#include <limits.h>

/* The statistic queries use the composite ID described in CREDITS.txt.
   A supported native alone doesn't mean a particular statistic exists. */
#define COUNT_OK  UINT64_C(0xE368BC003B701E68)
#define COUNT_INT UINT64_C(0x37FD10C1898043D5)
#define ITEM      UINT64_C(0x442FF77C7FBBDA3B)
#define OBJECT_AT UINT64_C(0x0BE8DEC0405B71D0)
#define LENGTH(a) (sizeof(a)/sizeof((a)[0]))

static Serving classify(uint64_t hash) {
    if ((hash>>32)==UINT32_MAX) hash=(uint32_t)hash;
    size_t lo=0,hi=LENGTH(products);
    while (lo<hi) {
        size_t mid=lo+(hi-lo)/2;
        if (products[mid].id==hash) return products[mid].kind;
        if (hash<products[mid].id) hi=mid;
        else lo=mid+1;
    }
    return NO_ITEM;
}

typedef struct {
    bool baseline;
    int last, balance;  /* + for already counted stats, - for inferred interactions */
    uint32_t paired_at;
} Channel;
typedef struct {
    bool valid;
    int who;
    Ref actor;
    uint32_t time, stat_time, start, last_item_end;
    uint64_t previous_id, last_item_id;
    Channel channels[2];
    unsigned held[SHAKE+1];
    bool stats_started, saw_object;
    unsigned cursor, last_object, per_cursor;
    uint32_t per_count[ITEM_COUNTERS]; /* saved as value+1, zero is unknown */
} Tracker;
static Tracker t;
void tracking_reset(void) { t=(Tracker){0}; }
void tracking_init(Config *c) {
    tracking_reset();
    if (!nativeExists(COUNT_OK) || !nativeExists(COUNT_INT)) c->watch_stats=false;
    if (!nativeExists(ITEM)) c->watch_items=false;
    if (!nativeExists(OBJECT_AT)) c->watch_fixtures=false;
    char line[140];
    snprintf(line,sizeof line,"Bathroom Needs | Checks enabled: stats=%d items=%d fixtures=%d",
             (int)c->watch_stats,(int)c->watch_items,(int)c->watch_fixtures);
    logLine(line);
}

/* The first two qualifiers are Food and Drink. Data can be absent depending
   on the build or story script. In that case the item reader still runs. */
static bool total(int who,uint32_t qualifier,int *out) {
    _Alignas(16) uint32_t key[4]={0x358351B9u,qualifier,
                                   who==JASON ? 0x25350E5Cu : 0xB3634B85u,UINT32_MAX};
    _Alignas(16) int64_t value[2]={-1,0};
    nativeInit(COUNT_OK);
    nativePush64((uintptr_t)key);
    if (!(uint32_t)nativeCall()[0]) return false;
    nativeInit(COUNT_INT);
    nativePush64((uintptr_t)key);
    nativePush64((uintptr_t)value);
    if (!(uint32_t)nativeCall()[0]) return false;
    int32_t result=(int32_t)value[0];
    if (result<0 || result>1000000) return false;
    *out=result;
    return true;
}
static int group_of(Serving k) { return k==MEAL || k==SNACK ? 0 : 1; }

static void credit(Serving kind,bool from_stat,const Config *c) {
    if (kind==NO_ITEM) return;
    int idx=group_of(kind);
    Channel *ch=&t.channels[idx];
    if (t.time-ch->paired_at>8000) ch->balance=0;
    /* Match each item and each counter increment at most once, in either order. */
    bool duplicate=from_stat ? ch->balance<0 : ch->balance>0;
    ch->balance+=from_stat ? 1 : -1;
    ch->paired_at=t.time;
    if (duplicate) return;
    if (t.held[kind]<4) t.held[kind]++;
    if (c->debug) {
        char line[128];
        snprintf(line,sizeof line,"Bathroom Needs | %s via %s at %u ms",idx?"drink":"food",
                 from_stat?"counter":"completed item",t.time);
        logLine(line);
    }
}
/* Some game scripts may have an individual product counter but no category
   total. Limit this to twelve probes per sample. The first reading establishes
   a baseline. All item qualifiers are the 32-bit keys at the front of products. */
static void individual(int who,const Config *c) {
    if (t.channels[0].baseline && t.channels[1].baseline) return;
    unsigned queries=0;
    for (unsigned step=0;step<ITEM_COUNTERS && queries<12;step++) {
        unsigned i=t.per_cursor;
        t.per_cursor=(i+1)%ITEM_COUNTERS;
        Serving k=products[i].kind;
        int group=group_of(k);
        if (t.channels[group].baseline) continue;
        int value;
        queries++;
        if (!total(who,(uint32_t)products[i].id,&value)) continue;
        uint32_t current=(uint32_t)value+1, old=t.per_count[i];
        t.per_count[i]=current;
        if (old && current>old && current-old<=4) {
            if (c->debug) {
                char msg[128];
                snprintf(msg,sizeof msg,"Bathroom Needs | Product counter %08X +%u",
                         (unsigned)products[i].id,(unsigned)(current-old));
                logLine(msg);
            }
            for (unsigned j=old;j<current;j++) credit(k,true,c);
        }
    }
}
static void read_food(Sample *p,Ref ped,const Config *c,bool gameplay) {
    uint64_t id=0;
    if (c->watch_items) {
        begin_entity(ITEM,ped);
        nativePush64(0);
        id=nativeCall()[0];
        if (id && id!=t.previous_id && c->debug) {
            char msg[96];
            snprintf(msg,sizeof msg,"Bathroom Needs | Item %016llX class %d",(unsigned long long)id,(int)classify(id));
            logLine(msg);
        }
    }
    Serving active=classify(id),previous=classify(t.previous_id);
    if (c->watch_stats && (!t.stats_started || t.time-t.stat_time>=350 || t.previous_id!=id)) {
        for (int group=0;group<2;group++) {
            Channel *ch=&t.channels[group];
            int count=0;
            bool valid=total(p->who,group ? 0x543652CEu : 0xA34B1939u,&count);
            if (c->debug && (!t.stats_started || (valid && !ch->baseline))) {
                char line[120];
                snprintf(line,sizeof line,"Bathroom Needs | %s %s counter %d (-1 missing)",
                         player_name(p->who),group?"drink":"food",valid?count:-1);
                logLine(line);
            }
            if (!valid) continue;
            int delta=count-ch->last;
            if (ch->baseline && delta>0 && delta<=4) {
                Serving k=group ? DRINK : MEAL;
                if (previous && group_of(previous)==group) k=previous;
                if (active && group_of(active)==group) k=active;
                for (int i=0;i<delta;i++) credit(k,true,c);
            } else if (delta<0 || delta>4) ch->balance=0;
            ch->last=count;
            ch->baseline=true;
        }
        t.stats_started=true;
        t.stat_time=t.time;
    }
    if (c->watch_stats) individual(p->who,c);
    if (id!=t.previous_id) {
        uint32_t duration=t.time-t.start;
        if (previous && duration>=150 && duration<60000 &&
            (t.previous_id!=t.last_item_id || t.time-t.last_item_end>1200)) {
            credit(previous,false,c);
            t.last_item_id=t.previous_id;
            t.last_item_end=t.time;
        }
        t.previous_id=id;
        t.start=t.time;
    }
    if (gameplay) {
        memcpy(p->portions,t.held,sizeof p->portions);
        memset(t.held,0,sizeof t.held);
    }
}

static bool nearby(Vec pos,unsigned i) {
    /* The API expects a packed vector, float radius, complete 64-bit model
       key, and a false flag. Do not truncate a key to the GTA V hash size. */
    float radius=fixtures[i].kind==PORTABLE ? 2.1f : fixtures[i].kind==URINAL ? 1.35f :
                 fixtures[i].kind==WASH ? 1.45f : 1.7f;
    uint32_t bits;
    memcpy(&bits,&radius,sizeof bits);
    nativeInit(OBJECT_AT);
    push_vec(pos);
    nativePush64(bits);
    nativePush64(fixtures[i].key);
    nativePush64(0);
    return (uint32_t)nativeCall()[0]!=0;
}
static Fixture detect(Vec pos,bool dirty,bool immediate,bool debug) {
    unsigned n=(unsigned)LENGTH(fixtures);
    if (t.saw_object && (dirty || fixtures[t.last_object].kind!=WASH) && nearby(pos,t.last_object))
        return fixtures[t.last_object].kind;
    t.saw_object=false;
    /* Rotate through eight possible models per update. A button press checks
       the entire list immediately. A hit is rechecked for every visit step. */
    unsigned checked=0;
    for (unsigned step=0;step<n;step++) {
        unsigned i=(immediate ? step : t.cursor);
        if (!immediate) t.cursor=(i+1)%n;
        if (!dirty && fixtures[i].kind==WASH) continue;
        if (nearby(pos,i)) {
            t.saw_object=true;
            t.last_object=i;
            if (debug) {
                char line[108];
                snprintf(line,sizeof line,"Bathroom Needs | Fixture %016llX type %d",
                         (unsigned long long)fixtures[i].key,(int)fixtures[i].kind);
                logLine(line);
            }
            return fixtures[i].kind;
        }
        if (++checked==8 && !immediate) break;
    }
    return NONE;
}
void observe(Sample *p,Ref ped,const Needs *s,Action action,bool gameplay) {
    if (!t.valid || p->who!=t.who || t.actor.a!=ped.a || t.actor.b!=ped.b || p->ms-t.time>3000) {
        tracking_reset();
        t.valid=true;
        t.who=p->who;
        t.actor=ped;
    }
    t.time=p->ms;
    read_food(p,ped,&s->cfg,gameplay);
    if (gameplay && p->on_foot && s->cfg.watch_fixtures)
        p->fixture=detect(p->pos,s->save.player[p->who].stains!=0 || s->preview_hold!=0,
                          action==USE_BOTH || action==USE_BLADDER || action==MARK,s->cfg.debug);
    else t.saw_object=false;
}
