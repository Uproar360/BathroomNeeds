#ifndef BN_TRACK_H
#define BN_TRACK_H
#include "host.h"
#include "visual_link.h"
#include <string.h>
typedef struct { uint64_t a,b; } Ref;
static inline void begin_entity(uint64_t id,Ref ped) {
    nativeInit(id);
    nativePush64(ped.a);
    nativePush64(ped.b);
}
static inline void push_vec(Vec v) {
    uint64_t cells[2]={0};
    memcpy(cells,&v,sizeof v);
    nativePush64(cells[0]);
    nativePush64(cells[1]);
}
void tracking_init(Config *cfg);
void tracking_reset(void);
void observe(Sample *p,Ref ped,const Needs *s,Action action,bool gameplay);
void visual_set_ped(uint64_t a, uint64_t b);
int visual_write(const BNFrame *frame, BNTelemetry *tel);
bool visual_busy(void);
void clothes_clear(uint64_t now);
void clothes_clear_debuff(void);
void clothes_init(const Config *cfg);
void clothes_sample(Needs *s, Ref ped,bool menu,Action button);
bool clothes_wanted(const Needs *s);
void clothes_frame(const Needs *s,Ref ped,uint32_t game_ms,uint64_t wall_ms);
const char *clothes_status(void);
void react_init(void);
void react_sample(const Needs *s,Ref ped,bool hide,bool menu,bool preview);
void draw_subtitle(const Needs *s);
bool play_foley(unsigned variant);
bool play_foley_named(const char *prefix, unsigned variant);
bool play_foley_force(const char *prefix, unsigned variant);
#endif
