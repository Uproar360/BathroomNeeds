#include "needs.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* All fields are decimal integers, so Windows regional settings don't matter.
   Levels are millionths of a percentage point, positions are millimetres. */
static bool row(FILE *f, long *out, int n) {
    char line[192];
    if (!fgets(line,sizeof line,f) || !strchr(line,'\n')) return false;
    char *cursor=line;
    for (int i=0;i<n;i++) {
        char *end;
        errno=0;
        long v=strtol(cursor,&end,10);
        if (errno || end==cursor || !isspace((unsigned char)*end)) return false;
        out[i]=v;
        cursor=end;
    }
    while (*cursor && isspace((unsigned char)*cursor)) ++cursor;
    return !*cursor;
}

bool read_state(FILE *f, Save *out) {
    Save tmp={0};
    long v[5];
    char header[32];
    if (!fgets(header,sizeof header,f)) return false;
    bool legacy=!strcmp(header,"Bath1\n");
    if (!legacy && strcmp(header,"Bath2\n")) return false;
    for (int i=0;i<PLAYERS;i++) {
        if (!row(f,v,5) || v[4]<0 || v[4]>(legacy ? 1 : 3)) return false;
        Profile *who=&tmp.player[i];
        for (int j=0;j<NEED_COUNT;j++) {
            if (v[j]<0 || v[j]>100000000 || v[j+2]<0 || v[j+2]>1800000) return false;
            who->level[j]=v[j]/1000000.0;
            who->full_ms[j]=v[j]<100000000 ? 0u : (uint32_t)v[j+2];
        }
        who->stains=legacy && v[4] ? SOILED : (unsigned)v[4];
    }
    if (!row(f,v,1) || v[0]<0 || v[0]>MAX_SPOTS) return false;
    tmp.count=(unsigned)v[0];
    for (unsigned i=0;i<tmp.count;i++) {
        if (!row(f,v,3)) return false;
        Vec p={(float)v[0]*0.001f,(float)v[1]*0.001f,(float)v[2]*0.001f};
        if (!valid_pos(p)) return false;
        tmp.spots[i]=p;
    }
    if (fgetc(f)!=EOF || ferror(f)) return false;
    *out=tmp;
    return true;
}
bool write_state(FILE *f, const Save *data) {
    if (data->count>MAX_SPOTS || fputs("Bath2\n",f)<0) return false;
    for (int i=0;i<PLAYERS;i++) {
        const Profile *p=&data->player[i];
        if (fprintf(f,"%ld %ld %u %u %d\n",lround(p->level[0]*1e6),lround(p->level[1]*1e6),
                    (unsigned)p->full_ms[0],(unsigned)p->full_ms[1],(int)p->stains)<0) return false;
    }
    if (fprintf(f,"%u\n",data->count)<0) return false;
    for (unsigned i=0;i<data->count;i++) {
        Vec p=data->spots[i];
        if (!valid_pos(p) || fprintf(f,"%ld %ld %ld\n",lround(p.x*1000.0),lround(p.y*1000.0),
                                    lround(p.z*1000.0))<0) return false;
    }
    return !ferror(f);
}
