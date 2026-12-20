#ifndef TT_PROFILE_H
#define TT_PROFILE_H
#include <stdint.h>
#define TT_LABEL 128
extern int tt_recording;
uint64_t tt_begin(struct session *,const char *,const char *);
void tt_end(uint64_t);
#define TT_BEGIN(s,k,n) (tt_recording ? tt_begin((s),(k),(n)) : 0)
#define TT_END(t) do { if ((t)!=0) tt_end(t); } while (0)
int tt_alias_match(struct session *,char *,char *);
#endif
