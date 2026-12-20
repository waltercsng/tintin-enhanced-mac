// GPL-3.0-or-later. Included only by trigger.c.
// The owner dispatches one bounded, read-only batch and waits before
// touching the interpreter. No worker calls a TinTin function.
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#define TT_BATCH 512
#define TT_THRESHOLD 64
struct tt_probe {
    const pcre *re;
    const char *text;
    int length;
};
static struct tt_probe probes[TT_BATCH];
static pthread_t helper;
static pid_t owner_pid;
static int mode = -1, limit, result;
static unsigned long batches, helper_checks, serial_batches, main_checks;
static unsigned long scan_lines, active_scans, barriers;
static int reporting;
static unsigned long long wait_ns, worker_ns;
extern unsigned long long tt_counter(void), tt_cpu_ns(void);
void tt_publish(int);
int tt_wait(int);
void tt_note_worker(void);
unsigned long tt_worker_id(void);
unsigned long tt_pid(void);

// Alternating indices keep similar patterns from clustering on one thread.
// PCRE failures and the earliest possible match go to the interpreter.
static int first_possible(int start,int end,int step,unsigned long *checks)
{
    int offsets[303];
    for(int i=start;i<end;i+=step){
        const struct tt_probe *p=&probes[i];
        if (!p->re) continue;
        ++*checks;
        if(pcre_exec(p->re,NULL,p->text,p->length,0,0,offsets,303)!=PCRE_ERROR_NOMATCH)
            return i;
    }
    return end;
}

static void *probe_worker(void *unused)
{
    (void)unused;
    tt_note_worker();
    while(tt_wait(0)==1){
        unsigned long long start=tt_cpu_ns();
        result=first_possible(1,limit,2,&helper_checks);
        worker_ns+=tt_cpu_ns()-start;
        tt_publish(0);
    }
    return NULL;
}

// Called on the interpreter thread only, outside dispatch. No line contents.
void tt_report(void)
{
    static unsigned long last;
    static time_t next;
    if(!reporting || mode<1 || getpid()!=owner_pid || active_scans || last==scan_lines) return;
    time_t now=time(NULL);
    if(now<next)return;
    next=now+5;
    char path[128];
    snprintf(path,sizeof path,"tt64-%lu.stats",tt_pid());
    FILE *out=fopen(path,"w");
    if(!out)return;
    fprintf(out,"timestamp=%ld mode=%d worker_tid=%lu lines=%lu batches=%lu worker_checks=%lu main_checks=%lu serial_batches=%lu barriers=%lu wait_ns=%llu worker_probe_cpu_ns=%llu\n",
        (long)now,mode,tt_worker_id(),scan_lines,batches,helper_checks,main_checks,serial_batches,barriers,wait_ns,worker_ns);
    fclose(out);
    last=scan_lines;
}
static void stop_probes(void)
{
    if(getpid()!=owner_pid)return;
    tt_report();
    if(mode==2){
        tt_publish(2);
        pthread_join(helper,NULL);
    }
    if(getenv("TT_MATCH_STATS") && strcmp(getenv("TT_MATCH_STATS"),"0")){
        fprintf(stderr,"TT64 wait_ns=%llu worker_probe_cpu_ns=%llu main_cpu_ns=%llu\n",wait_ns,worker_ns,tt_cpu_ns());
        fprintf(stderr,"TT64 mode=%d batches=%lu checks=%lu serial=%lu\n",mode,batches,helper_checks,serial_batches);
        fprintf(stderr,"TT64 tid=%lu main=%lu lines=%lu barriers=%lu\n",tt_worker_id(),main_checks,scan_lines,barriers);
    }
    mode=0;
}
static void start_probes(void)
{
    const char *setting = getenv("TT_MATCH_THREADS");
    mode = 0;
    if (!setting || (strcmp(setting,"2") && strcmp(setting,"1"))) return;
    owner_pid = getpid(); reporting = getenv("TT_REPORT") && strcmp(getenv("TT_REPORT"),"0");
    if (atexit(stop_probes) != 0) return;
    mode = 1;
    if (!strcmp(setting,"2")) {
        sigset_t all, previous;
        sigfillset(&all);
        if (pthread_sigmask(SIG_BLOCK, &all, &previous) != 0) return;
        int err = pthread_create(&helper, NULL, probe_worker, NULL);
        pthread_sigmask(SIG_SETMASK, &previous, NULL);
        if (!err) mode = 2;
    }
}

// Return only the number of guaranteed misses. The caller rechecks the
// candidate with check_one_regexp, including its original capture mapping.
static int skip_misses(struct listroot *root, char *line, char *original)
{
    int base = root->update, count = 0;
    if (mode < 0) start_probes();
    if (!mode || root->used - base < 8 || getpid() != owner_pid) return 0;
    int plain_len = strlen(line), raw_len = strlen(original);
    while (count < TT_BATCH && base + count < root->used) {
        struct listnode *n = root->list[base + count];
        if (HAS_BIT(n->flags, NODE_FLAG_MULTI)) {
            probes[count++]=(struct tt_probe){NULL,NULL,0};
            continue;
        }
        if (!n->regex) break;
        int raw = n->arg1[0] == '~';
        probes[count++] = (struct tt_probe){ n->regex,
            raw ? original : line, raw ? raw_len : plain_len };
    }
    if (!count) { ++barriers; return 0; }
    if (mode != 2 || count < TT_THRESHOLD) {
        ++serial_batches;
        return first_possible(0,count,1,&main_checks);
    }
    ++batches;
    ++active_scans;
    limit=count;
    tt_publish(1);
    int left=first_possible(0,count,2,&main_checks);
    unsigned long long start=tt_counter();
    tt_wait(1);
    wait_ns+=tt_counter()-start;
    --active_scans;
    return left < result ? left : result;
}

