// GPL-3.0-or-later. The interpreter thread owns all profiler data.
// No command arguments, incoming text, or callback bodies are recorded.
#include "tintin.h"
#include "profiler.h"
#include <inttypes.h>
#include <strings.h>
extern unsigned long long tt_counter(void), tt_frequency(void), tt_cpu_ns(void), tt_cpu100ns(void);
extern unsigned long tt_pid(void);

enum { CAP=8192, SLOTS=16384, DEPTH=512, MAX_SESSIONS=128 };
typedef struct {
    char session[64],kind[16],label[TT_LABEL];
    uint64_t calls,self_ticks,total_ticks,peak,cpu_ns,slow;
} metric;
typedef struct { metric *row; uint64_t start,cpu_ns,child_ticks,child_cpu_ns; } frame;
typedef struct { const char *name; uint64_t cpu_ns,ticks; } aggregate;
static metric data[CAP], *ranked[CAP];
static unsigned int buckets[SLOTS], used, level, generation;
static frame stack_frames[DEPTH];
static uint64_t lost, frequency, start_time,start_cpu_ns,start_cpu, elapsed,cpu_ns,cpu;
static int initialized;
int tt_recording;

static uint64_t difference(uint64_t a,uint64_t b) { return (a>b)?a-b:0; }
static double ms(uint64_t ticks) { return (double)ticks*1000.0/frequency; }
static double percent(uint64_t n,uint64_t d) { return d ? 100.0*n/d : 0; }
static double estimate(uint64_t c) { return c/1e6; }

// Printable bounded labels only. Avoid spreadsheet formulas and terminal control.
static unsigned int clean(char *out,size_t size,const char *p,unsigned int h)
{
    size_t n=0;
    if(!p) p="";
    while(*p && n+1<size){
        unsigned char ch=(unsigned char)*p++;
        if(ch<32 || ch>=127 || (n==0 && strchr("=+-@",ch))) ch='_';
        out[n++]=ch;
        h=(h^ch)*16777619u;
    }
    out[n]=0;
    return (h^255)*16777619u;
}
static metric *find_metric(const char *session,const char *kind,const char *name)
{
    char sn[64],kn[16],nm[TT_LABEL];
    unsigned int h=clean(sn,sizeof sn,session,2166136261u);
    h=clean(kn,sizeof kn,kind,h);
    h=clean(nm,sizeof nm,name,h);
    for(unsigned i=h&(SLOTS-1);;i=(i+1)&(SLOTS-1)){
        if(!buckets[i]){
            if(used==CAP)return NULL;
            metric *m=&data[used];
            memset(m,0,sizeof *m);
            strcpy(m->session,sn); strcpy(m->kind,kn); strcpy(m->label,nm);
            buckets[i]=++used;
            return m;
        }
        metric *m=&data[buckets[i]-1];
        if(!strcmp(m->label,nm)&&!strcmp(m->session,sn)&&!strcmp(m->kind,kn))return m;
    }
}

uint64_t tt_begin(struct session *ses,const char *kind,const char *name)
{
    if(level==DEPTH){lost++;return 0;}
    /* Only expose known script identifiers. Patterns and session names stay private. */
    char sid[32], opaque[32];
    static const char *safe[]={"display_progress","display_left_info","generate_group_info","generate_exp_info","group_member_devotion","queueRunner","event_raise","autoheal","autohealcy_check","is_alias","pct","getPctColorValue",NULL};
    static const void *ids[128];
    unsigned i=0;
    while(i<128 && ids[i] && ids[i]!=ses)i++;
    if(i<128)ids[i]=ses;
    snprintf(sid,sizeof sid,"session-%u",i+1);
    if(strcmp(kind,"scan") && strcmp(kind,"script")){
        unsigned j=0;
        while(safe[j] && strcmp(name,safe[j]))j++;
        if(!safe[j]){
            static unsigned seed;
            if(!seed)seed=arc4random()|1;
            unsigned hash=seed;
            for(const unsigned char *p=(const unsigned char *)name;*p;p++)hash=(hash^*p)*16777619u;
            snprintf(opaque,sizeof opaque,"id-%08x",hash);
            name=opaque;
        }
    }
    metric *m=find_metric(sid,kind,name);
    if(!m){lost++;return 0;}
    frame *f=&stack_frames[level++];
    f->row=m;
    f->child_cpu_ns=f->child_ticks=0;
    f->start=tt_counter();
    f->cpu_ns=tt_cpu_ns();
    return ((uint64_t)generation<<32)|level;
}
void tt_end(uint64_t token)
{
    if(!tt_recording || (token>>32)!=generation)return;
    if(!level || (unsigned int)token!=level){lost++;return;}
    frame *f=&stack_frames[--level];
    uint64_t c=difference(tt_cpu_ns(),f->cpu_ns),w=difference(tt_counter(),f->start);
    metric *m=f->row;
    ++m->calls;
    m->total_ticks+=w;
    m->self_ticks+=difference(w,f->child_ticks);
    m->cpu_ns+=difference(c,f->child_cpu_ns);
    if(w>m->peak)m->peak=w;
    if(w>=frequency/20)++m->slow;
    if(level){
        stack_frames[level-1].child_ticks+=w;
        stack_frames[level-1].child_cpu_ns+=c;
    }
}

static void reset_profile(void)
{
    ++generation;
    used=level=0;
    lost=0;
    memset(buckets,0,sizeof buckets);
    frequency=tt_frequency();
    start_time=tt_counter();start_cpu_ns=tt_cpu_ns();start_cpu=tt_cpu100ns();
    initialized=tt_recording=1;
}
static int by_cpu_ns(const void *a,const void *b)
{
    const metric *x=*(metric *const *)a,*y=*(metric *const *)b;
    if(x->cpu_ns!=y->cpu_ns)return x->cpu_ns<y->cpu_ns?1:-1;
    return strcmp(x->label,y->label);
}
static void report_profile(struct session *ses,int rows,int save,int stop)
{
    aggregate sums[MAX_SESSIONS]={0};
    unsigned int sessions=0,n=0;
    uint64_t measured=0,slow=0;
    int resume=tt_recording && !stop;
    if(!initialized){tintin_printf2(ses,"PROFILE: use #profile start first.");return;}
    if(tt_recording){
        elapsed=difference(tt_counter(),start_time);
        cpu_ns=difference(tt_cpu_ns(),start_cpu_ns);
        cpu=difference(tt_cpu100ns(),start_cpu);
    }
    tt_recording=0;
    if(stop){++generation;level=0;}
    for(unsigned i=0;i<used;i++){
        metric *m=&data[i];
        if(!m->calls)continue;
        ranked[n++]=m;
        measured+=m->cpu_ns;
        slow+=m->slow;
        unsigned j=0;
        while(j<sessions && strcmp(sums[j].name,m->session))j++;
        if(j<MAX_SESSIONS){
            if(j==sessions)sums[sessions++].name=m->session;
            sums[j].cpu_ns+=m->cpu_ns;
            sums[j].ticks+=m->self_ticks;
        }
    }
    qsort(ranked,n,sizeof *ranked,by_cpu_ns);
    tintin_printf2(ses,"PROFILE %s | %.2fs | main CPU %.1f ms | %u rows | skipped %" PRIu64,
        resume?"running":"stopped",ms(elapsed)/1000.0,cpu/10000.0,n,lost);
    tintin_printf2(ses,"Covered %.1f%% of main CPU | calls >=50ms: %" PRIu64,percent(measured,cpu_ns),slow);
    for(unsigned j=0;j<sessions && j<12;j++)
        tintin_printf2(ses,"  %s   %.1f%% main CPU / %.1f ms self elapsed",
            sums[j].name,percent(sums[j].cpu_ns,cpu_ns),ms(sums[j].ticks));
    tintin_printf2(ses," Main%%    Calls    /sec  Self ms   Avg ms   Max ms  Session / type / name");
    for(unsigned i=0;i<n && i<(unsigned)rows;i++){
        metric *m=ranked[i];
        tintin_printf2(ses,"%6.2f %8" PRIu64 " %7.1f %8.2f %8.3f %8.2f  %s / %s / %.70s",
            percent(m->cpu_ns,cpu_ns),m->calls,m->calls*1000.0/(ms(elapsed)+1e-9),
            ms(m->self_ticks),ms(m->total_ticks)/m->calls,ms(m->peak),m->session,m->kind,m->label);
    }
    if(save){
        const char *dir=getenv("TT_PROFILE_DIR");
        char path[1024];
        int len=snprintf(path,sizeof path,"%s/profile-%lu-%llu.tsv",dir&&*dir?dir:".",tt_pid(),tt_counter());
        FILE *out=len>0 && len<(int)sizeof(path)?fopen(path,"wx"):NULL;
        if(out){
            fprintf(out,"session\ttype\tname\tcalls\tcalls_per_s\tself_cpu_ns\tmain_cpu_pct\tself_cpu_ms\tself_elapsed_ms\tinclusive_ms\tavg_ms\tmax_ms\tge_50ms\trun_seconds\tmain_cpu_ms\tmain_cpu_ns\tskipped\n");
            for(unsigned i=0;i<n;i++){
                metric *m=ranked[i];
                fprintf(out,"%s\t%s\t%s\t%" PRIu64 "\t%.4f\t%" PRIu64 "\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\t%" PRIu64 "\t%.6f\t%.4f\t%" PRIu64 "\t%" PRIu64 "\n",
                   m->session,m->kind,m->label,m->calls,m->calls*1000.0/(ms(elapsed)+1e-9),m->cpu_ns,
                   percent(m->cpu_ns,cpu_ns),estimate(m->cpu_ns),ms(m->self_ticks),ms(m->total_ticks),
                   ms(m->total_ticks)/m->calls,ms(m->peak),m->slow,ms(elapsed)/1000.0,cpu/10000.0,cpu_ns,lost);
            }
            int failed=ferror(out);
            if(fclose(out)||failed)tintin_printf2(ses,"PROFILE: write failed for %s",path);
            else tintin_printf2(ses,"PROFILE saved %s",path);
        } else tintin_printf2(ses,"PROFILE: cannot create report. Check profile directory.");
    }
    tt_recording=resume;
}

DO_COMMAND(do_profile)
{
    arg=get_arg_in_braces(ses,arg,arg1,GET_ONE);
    get_arg_in_braces(ses,arg,arg2,GET_ONE);
    int rows=atoi(arg2);
    if(rows<1 || rows>100)rows=12;
    if(!strcasecmp(arg1,"start")){
        if(tt_recording)tintin_printf2(ses,"PROFILE already running. Use #profile reset for a new sample.");
        else {tintin_printf2(ses,"PROFILE started for all sessions.");reset_profile();}
    }else if(!strcasecmp(arg1,"reset")){
        reset_profile();
        tintin_printf2(ses,"PROFILE reset and running.");
    }else if(!strcasecmp(arg1,"report"))report_profile(ses,rows,0,0);
    else if(!strcasecmp(arg1,"save"))report_profile(ses,rows,1,0);
    else if(!strcasecmp(arg1,"stop")){
        if(tt_recording)report_profile(ses,rows,1,1);
        else tintin_printf2(ses,"PROFILE is off.");
    }else tintin_printf2(ses,"#profile start | report [rows] | save | stop | reset");
    return ses;
}
