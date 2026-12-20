// Order pairs opposite directions. Store only confirmed observations.
enum { DR_UNKNOWN=1, DR_OPEN, DR_CLOSED, DR_LOCKED };
enum { NEED_OPEN=1, NEED_UNLOCK, WAIT_OPEN, WAIT_UNLOCK, PASS_DOOR };
static const char *door_dirs[]={"north","south","east","west","up","down"};
static const char *door_marks[]={"","?","◇","■","✕"};
static const char *door_colors[]={"","160;166;176","75;232;132","255;215;64","255;78;85"};
static int door_index(const char *name){
 for(int i=0;i<6;i++)if(!strcasecmp(name,door_dirs[i])||
    (*name&&!name[1]&&tolower((unsigned char)*name)==door_dirs[i][0]))return i;
 return -1;
}
static int door_dest(struct session *s,int id,int dir){
 if(!s->map||id<=0||id>=s->map->size||!s->map->room_list[id])return 0;
 int to=0;
 for(struct exit_data *e=s->map->room_list[id]->f_exit;e;e=e->next)
  if(door_index(e->name)==dir){
   if(to&&to!=e->vnum)return 0;
   to=e->vnum;
  }
 return to;
}
static void door_note(struct session *s,int id,int dir,int state){
 if(dir<0||dir>=6||!state)return;
 int to=door_dest(s,id,dir);
 door_save(s,id,dir,state,to&&door_dest(s,to,dir^1)==id?to:0);
}
static const char *door_detail(struct session *s,int dir,const char *field){
 char key[112];
 snprintf(key,sizeof key,"gmcp[room][info][exit_details][%s][%s]",door_dirs[dir],field);
 return sw_value(s,key);
}
static int door_true(const char *val){return !strcmp(val,"1")||!strcasecmp(val,"true");}
static void door_room(struct view *v,int id){
 struct session *s=v->owner;
 if(v->keywordRoom!=id){
  memset(v->keywords,0,sizeof v->keywords);v->keywordRoom=id;v->observedUntil=0;
 }
 for(int i=0;i<6;i++){
  char key[96];
  snprintf(key,sizeof key,"gmcp[room][info][exits][%s]",door_dirs[i]);
  const char *val=sw_value(s,key);
  const char *hint=door_detail(s,i,"keyword");
  if(*hint)door_word(s,id,i,hint);
  int old=door_get(s,id,i),state=0;
  if(!strcasecmp(val,"locked")||door_true(door_detail(s,i,"locked")))state=DR_LOCKED;
  else if(!strcasecmp(val,"closed")||door_true(door_detail(s,i,"closed")))
   state=old==DR_LOCKED&&!*door_detail(s,i,"locked")?DR_LOCKED:DR_CLOSED;
  else if(!strcasecmp(val,"open")||door_true(door_detail(s,i,"open")))state=DR_OPEN;
  else if(atoi(val)>0&&(old||door_true(door_detail(s,i,"door"))))state=DR_OPEN;
  else if(!old&&(*hint||door_true(door_detail(s,i,"door"))))state=DR_UNKNOWN;
  if(state)door_note(s,id,i,state);
  if(state==DR_OPEN&&v->walk.route&&v->walk.doorDir==i&&
     v->walk.route[v->walk.confirmed]==id&&v->walk.doorPhase==WAIT_OPEN){
   v->walk.doorPhase=PASS_DOOR;v->walk.ready=gtd->utime+75000;
  }
 }
}
static void door_keyword(struct view *v,int dir,const char *line,const char *end){
 if(dir<0||dir>=6||!end)return;
 const char *p=end;
 while(p>line&&isalpha((unsigned char)p[-1]))p--;
 if(p==end||end-p>=24||!strncasecmp(p,"direction ",10))return;
 snprintf(v->keywords[dir],24,"%.*s",(int)(end-p),p);
 door_word(v->owner,v->owner->map->in_room,dir,v->keywords[dir]);
}
void door_sent(struct session *s,const char *line,int size){
 struct view *v=view_of(s);
 if(!v||v->walk.burst||!s->map||size<1||size>96||!sw_on(s,"_sw_ready"))return;
 char buf[98],a[32],b[32],c[32],extra[2];
 memcpy(buf,line,size);buf[size]=0;
 int n=sscanf(buf,"%31s %31s %31s %1s",a,b,c,extra);
 int d=n==1?door_index(a):-1;
 if((n==2||n==3)&&(!strcasecmp(a,"open")||!strcasecmp(a,"close")||
   !strcasecmp(a,"lock")||!strcasecmp(a,"unlock")||!strcasecmp(a,"pick"))){
  d=door_index(n==3?c:b);
  if(d<0&&n==2){
   for(int i=0;i<6;i++)if(!strcasecmp(b,door_word(s,s->map->in_room,i,NULL))){
    if(d>=0){d=-1;break;}
    d=i;
   }
  }
  if(d<0&&n==2&&v->observedUntil>gtd->utime&&v->observedRoom==s->map->in_room&&
     !strcasecmp(b,v->keywords[v->observedDir]))d=v->observedDir;
 }
 if(d<0)return;
 v->observedRoom=s->map->in_room;v->observedDir=d;v->observedUntil=gtd->utime+5000000;
}
static void door_request(struct view *v,int d,int state){
 struct walk *w=&v->walk;
 w->doorDir=d;w->doorPhase=state==DR_LOCKED?NEED_UNLOCK:NEED_OPEN;
 w->ready=gtd->utime+75000;
}
static void door_line(struct view *v,const char *line){
 struct session *s=v->owner;
 if(!s->map||!sw_on(s,"_sw_ready"))return;
 int id=s->map->in_room;
 if(id<=0||sw_here(s)!=id)return;
 char dir[16];int pos=0;
 if(sscanf(line,"%15[a-zA-Z] - %n",dir,&pos)==1&&pos){
  int d=door_index(dir);
  if(d>=0){
   const char *end=strstr(line+pos," is closed.");
   int state=end?DR_CLOSED:0;
   if(!end&&(end=strstr(line+pos," is locked.")))state=DR_LOCKED;
   if(!end&&(end=strstr(line+pos," is open.")))state=DR_OPEN;
   if(end){
    door_keyword(v,d,line+pos,end);
    if(state!=DR_CLOSED||door_get(s,id,d)!=DR_LOCKED)door_note(s,id,d,state);
   }
   return;
  }
 }
 struct walk *w=&v->walk;
 if(w->burst)return;
 int waiting=w->route&&(w->doorPhase==WAIT_OPEN||w->doorPhase==WAIT_UNLOCK);
 int moving=w->route&&w->sent>w->confirmed;
 if(!moving&&!waiting&&(gtd->utime>=v->observedUntil||v->observedRoom!=id))return;
 const char *closed=strstr(line," seems to be closed.");
 if(!closed)closed=strstr(line," seem to be closed.");
 if(closed&&closed[strlen(closed)-1]!='.')return;
 if(strstr(line,", '"))return;
 if(waiting && (!strncmp(line,"You open the ",13)||!strncmp(line,"You unlock the ",15))){
  const char *word=door_word(s,id,w->doorDir,NULL);
  if(*word&&!strcasestr(line,word))return;
 }
 int state=0;
 if(!strncmp(line,"It seems to be locked.",22)||!strncmp(line,"It is locked",12)||
    (!strncmp(line,"The ",4)&&strstr(line," is locked.")))state=DR_LOCKED;
 else if(closed||!strcmp(line,"It is closed.")||(!strncmp(line,"The ",4)&&strstr(line," is closed.")))state=DR_CLOSED;
 else if(!strncmp(line,"You unlock ",11)||!strncmp(line,"You deftly pick the ",20)||
         !strcmp(line,"Oh.. it wasn't locked, after all..")||!strcmp(line,"It is already unlocked."))state=DR_CLOSED;
 else if(!strncmp(line,"You open the ",13)||!strncmp(line,"You skillfully open ",20)||
         !strncmp(line,"You slowly open ",16)||!strcmp(line,"The door flies open!")||
         !strcmp(line,"It is already open.")||!strcmp(line,"But it's currently open!"))state=DR_OPEN;
 else if(!strncmp(line,"You close the ",14))state=DR_CLOSED;
 else if(!strncmp(line,"You lock the ",13))state=DR_LOCKED;
 if(!state)return;
 if(waiting&&(!strncmp(line,"You close ",10)||!strncmp(line,"You lock ",9)))return;
 int d=waiting?w->doorDir:v->observedDir;
 if(moving){
  if(state<DR_CLOSED||(!closed&&strncmp(line,"It ",3)&&strncmp(line,"The ",4)))return;
  if(w->sent-w->confirmed!=1){sw_finish(v,"door in unconfirmed batch");return;}
  const char *step=w->commands?w->commands[w->confirmed]:sw_direction(s,id,w->route[w->confirmed+1]);
  if(!step||(d=door_index(step))<0){sw_finish(v,"unknown door direction");return;}
 }
 if(closed)door_keyword(v,d,line,closed);
 door_note(s,id,d,state);
 if(waiting){
  if(state==DR_OPEN){w->doorPhase=PASS_DOOR;w->ready=gtd->utime+75000;}
  else if(state==DR_CLOSED&&w->doorPhase==WAIT_UNLOCK&&!closed&&
          (!strncmp(line,"You unlock ",11)||strstr(line,"already unlocked")||strstr(line,"wasn't locked")))
   door_request(v,d,DR_CLOSED);
  else if(state==DR_LOCKED&&w->doorPhase==WAIT_OPEN)door_request(v,d,state);
  else sw_finish(v,"door remains blocked");
 }else if(moving){
  w->sent=w->confirmed;
  door_request(v,d,state);
 }
}
static const char *door_safe_word(struct session *s,int id,int d){
 const char *word=door_word(s,id,d,NULL);
 if(!*word||strlen(word)>23||strspn(word,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")!=strlen(word))
  return "door";
 return word;
}
static void door_send(struct view *v){
 struct walk *w=&v->walk;struct session *s=v->owner;
 int d=w->doorDir,unlock=w->doorPhase==NEED_UNLOCK;
 int bit=unlock?2:(w->doorAttempts&2)?4:1;
 if(w->doorAttempts&bit){sw_finish(v,"door retry limit");return;}
 w->doorAttempts|=bit;
 const char *word=door_safe_word(s,s->map->in_room,d);
 char cmd[96],out[BUFFER_SIZE];
 snprintf(cmd,sizeof cmd,"%s %s %s",unlock?"unlock":"open",word,door_dirs[d]);
 w->doorPhase=unlock?WAIT_UNLOCK:WAIT_OPEN;
 w->deadline=gtd->utime+4000000;
 int len=substitute(s,cmd,out,SUB_EOL);
 write_line_mud(s,out,len);
}
