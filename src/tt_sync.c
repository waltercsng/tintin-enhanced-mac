#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <unistd.h>
#include <time.h>
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed=PTHREAD_COND_INITIALIZER;
static int phase;
static _Atomic unsigned long worker_id;
unsigned long tt_pid(void){return getpid();}
void tt_note_worker(void){uint64_t id=0; pthread_threadid_np(NULL,&id); worker_id=id;}
unsigned long tt_worker_id(void){return worker_id;}
void tt_publish(int next){
 pthread_mutex_lock(&lock);
 phase=next;
 pthread_cond_signal(&changed);
 pthread_mutex_unlock(&lock);
}
int tt_wait(int previous){
 pthread_mutex_lock(&lock);
 while(phase==previous)pthread_cond_wait(&changed,&lock);
 int value=phase;
 pthread_mutex_unlock(&lock);
 return value;
}
unsigned long long tt_cpu_ns(void){return clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);}
unsigned long long tt_counter(void){return clock_gettime_nsec_np(CLOCK_MONOTONIC);}
unsigned long long tt_frequency(void){return 1000000000;}
unsigned long long tt_cpu100ns(void){return tt_cpu_ns()/100;}
