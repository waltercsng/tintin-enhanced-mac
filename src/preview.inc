// Preview state belongs to the session and only references VNUMs.
struct walk {
 int mapRun,burst,actual,diverged;
 char **commands;
 int doorPhase, doorAttempts, doorDir;
 int *route, total, sent, confirmed, completed, paused, retried, failed, bothunt;
 unsigned long long deadline, ready, escape;
};
static void walk_clear(struct walk *w){
 if(w->commands)for(int i=0;i<w->total;i++)free(w->commands[i]);
 free(w->commands);free(w->route);memset(w,0,sizeof *w);
}
struct view {
 struct walk walk;
 // One already-sent step may arrive after cancellation. Never send another.
 int lateFrom,lateTo,lateIndex,lateCount,lateDir;
 unsigned long long lateUntil;
 int suppressPick,keywordRoom; char keywords[6][24];
 int observedRoom,observedDir;
 unsigned long long observedUntil;
 int trail[500],count,limit,hideTrail,hideDanger;
 int zoom,toolbar,bar,cw,ch,panX,panY,floor,anchor,hold,pin,pending;
 int dragging,originX,originY,button;
 unsigned long long until;
 int pressed, candidate, pressX, pressY;
 unsigned long long clickTime;
 struct session *owner;
 int x,y,w,h,cols,rows,here,hover,goal,steps,size;
 int *cells;
 unsigned char *path;
 struct view *next;
};
static struct view *views;
static struct view *view_of(struct session *s){
 for(struct view *v=views;v;v=v->next)if(v->owner==s)return v;
 return NULL;
}
void ui_free(struct session *s){
 for(struct view **p=&views;*p;p=&(*p)->next)if((*p)->owner==s){
  struct view *v=*p;*p=v->next;walk_clear(&v->walk);free(v->path);free(v->cells);free(v);return;
 }
}
void ui_invalidate(struct session*s){
 struct view *v=view_of(s);
 if(v){v->dragging=v->button=v->pressed=v->candidate=0;v->goal=v->hover=0;v->here=0;}
}
int ui_hover_enabled(struct session*s){
 return s&&s->panels&&s->map&&!panels_hide_map(s)&&HAS_BIT(s->map->flags,MAP_FLAG_BLOCKGRAPHICS)&&HAS_BIT(s->map->flags,MAP_FLAG_VTMAP);
}
static void camera_timer(void);
void ui_tracking(void){
 camera_timer();
 static int active;
 int need=!!(ui_hover_enabled(gtd->ses)&&HAS_BIT(gtd->flags,TINTIN_FLAG_MOUSETRACKING));
 if(active!=need){
  print_stdout(0,0,need?"\033[?1003h":"\033[?1003l");
  if(!need&&HAS_BIT(gtd->flags,TINTIN_FLAG_MOUSETRACKING))print_stdout(0,0,"\033[?1002h");
  active=need;
 }
}
void *route_edge(struct session*s,int id,void *last,int *next,double *weight){
 struct room_data *r=s->map->room_list[id];
 struct exit_data *e=last?((struct exit_data*)last)->next:r->f_exit;
 for(;e;e=e->next){
  if(e->vnum<=0||e->vnum>=s->map->size||HAS_BIT(e->flags,EXIT_FLAG_AVOID|EXIT_FLAG_BLOCK))continue;
  // NukeFire often stores both "east" and "e" to the same room.
  // A blocked alias must not leave a second route through that door.
  int blocked=0;
  for(struct exit_data *a=r->f_exit;a;a=a->next)
   if(a->vnum==e->vnum&&HAS_BIT(a->flags,EXIT_FLAG_BLOCK|EXIT_FLAG_AVOID)){blocked=1;break;}
  if(blocked||(db_marker(s,e->vnum)&2)||db_disputed(s,id,e->vnum))continue;
  struct room_data *t=s->map->room_list[e->vnum];
  if(!t||HAS_BIT(t->flags,ROOM_FLAG_AVOID|ROOM_FLAG_BLOCK))continue;
  *next=e->vnum;*weight=UMAX(0.000001,e->weight+t->weight);return e;
 }
 return NULL;
}
extern int preview_path(struct session*,int,int,unsigned char*,int**,int,int);
static struct view *camera(struct session *);
static const char *place_color(struct view *,int,int);
#include "walk.inc"
#include "viewport.inc"
#include "tools.inc"
static void begin_view(struct session*s,int x,int y,int w,int h){
 struct view *v=view_of(s);
 if(!v){v=calloc(1,sizeof *v);v->owner=s;v->next=views;views=v;}
 if(v->here!=s->map->in_room||v->size!=s->map->size||v->x!=x||v->w!=w||v->h!=h)ui_invalidate(s);
 v->here=s->map->in_room;v->size=s->map->size;
 v->pending=0;v->bar=toolbar_height(v,h);
 v->cw=widths[v->zoom];v->ch=tile_height(v,h-2-v->bar);
 v->x=x;v->y=y;v->w=w;v->h=h;v->cols=map_grid_x-2;v->rows=map_grid_y-2;
 v->cells=realloc(v->cells,sizeof(int)*v->cols*v->rows);
 for(int j=0;j<v->rows;j++)for(int i=0;i<v->cols;i++){
  struct room_data *r=s->map->grid_rooms[i+1+(v->rows-j)*map_grid_x];
  v->cells[j*v->cols+i]=r&&r->vnum>0&&r->vnum<v->size?r->vnum:0;
 }
}
int ui_mouse(struct session*s,int flags,int y,int x){
 struct view *v=view_of(s);
 if(!v||!ui_hover_enabled(s)||v->here!=s->map->in_room||!v->here||v->size!=s->map->size)return 0;
 int dx=x-v->x,dy=y-v->y;
 int inside=dx>=0&&dy>=0&&dx<v->w&&dy<v->h;
 int body=inside&&dy<v->h-2-v->bar;
 int col=body?dx/v->cw:0,row=body?dy/v->ch:0,part=body?dx%v->cw:0;
 int hit=v->cw==1||(v->cw==3&&part==1)||(v->cw==5&&part>=2)||(v->cw>5&&part>0&&part<v->cw-1);
 int id=body&&hit&&col<v->cols&&row<v->rows?v->cells[row*v->cols+col]:0;
 int tool=inside&&v->bar&&dy==v->h-3?dx/(v->w>=35?3:1):-1;
 if(inside&&v->anchor)v->until=gtd->utime+10000000;
 if(flags&(MOUSE_FLAG_SHIFT|MOUSE_FLAG_ALT|MOUSE_FLAG_CTRL)){
    v->dragging=v->button=v->candidate=v->pressed=0;return 0;
 }
 if(flags&MOUSE_FLAG_WHEEL){
    if(!inside)return 0;
    zoom_view(v,v->zoom+((flags&1)?-1:1));return 1;
 }
 if(v->dragging&&(flags&MOUSE_FLAG_MOTION)&&!(flags&3)){
    int ax=x-v->pressX,ay=y-v->pressY;
    if(ax||ay){
        v->dragging=2;
        int px=URANGE(-45,v->originX+ax/v->cw,45);
        int py=URANGE(-45,v->originY+ay/v->ch,45);
        v->pressed=v->candidate=0;
        if(v->panX!=px||v->panY!=py){
            v->panX=px;v->panY=py;explore_view(v);
        }
    }
    return 1;
 }
 if(flags&MOUSE_FLAG_RELEASE){
    int dragged=v->dragging==2;
    int tap=v->dragging==1&&x==v->pressX&&y==v->pressY;
    v->dragging=0;
    if(dragged){v->button=0;return 1;}
    if(tap&&body&&!v->walk.route&&!v->pending&&!(flags&3)&&v->pressed==id){
        v->hover=0;v->goal=id;
        if(id){
            free(v->path);v->path=calloc(v->size,1);
            v->steps=preview_path(s,v->here,id,v->path,NULL,0,0);
        }
        SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
    }
    if(v->button){
        int b=v->button-1;v->button=0;
        if(tool==b&&!(flags&3))toolbar_action(v,b);
        return 1;
    }
 }
 if(!(flags&MOUSE_FLAG_MOTION)&&tool>=0){
    v->candidate=v->pressed=v->dragging=0;
    if(!(flags&(MOUSE_FLAG_RELEASE|3))&&tool<7)v->button=tool+1;
    return 1;
 }
 if(v->pending)return inside;
 if((flags&MOUSE_FLAG_MOTION)&&(flags&3)==3)v->dragging=v->button=0;
 if(flags&(MOUSE_FLAG_SHIFT|MOUSE_FLAG_ALT|MOUSE_FLAG_CTRL|MOUSE_FLAG_WHEEL))v->candidate=v->pressed=0;
 if(flags&(MOUSE_FLAG_SHIFT|MOUSE_FLAG_ALT|MOUSE_FLAG_CTRL|MOUSE_FLAG_WHEEL))return 0;
 if(flags&MOUSE_FLAG_MOTION){
  if(id!=v->pressed||x!=v->pressX||y!=v->pressY)v->pressed=0;
  if(id!=v->candidate)v->candidate=0;
  if(v->hover!=id){v->hover=id;SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);}
  return (flags&3)==3;
 }
 if(!inside){v->pressed=v->candidate=0;return 0;}
 if(flags&3){v->pressed=v->candidate=0;return 1;}
 if(flags&MOUSE_FLAG_RELEASE){
  int same=id&&id==v->pressed&&x==v->pressX&&y==v->pressY&&!(flags&3);
  v->pressed=0;
  if(same&&v->candidate==id&&gtd->utime-v->clickTime<=450000){
   v->candidate=0;
   if(id==v->here)center_view(v);else if(v->steps>0)walk_start(v,id);
  }else{
   v->candidate=same?id:0;
   v->clickTime=gtd->utime;
  }
  return 1;
 }
 if(body){
  v->dragging=1;v->originX=v->panX;v->originY=v->panY;
  v->pressX=x;v->pressY=y;
 }
 v->pressed=body&&!v->walk.route?id:0;
 return 1;
}
static int footer_text(char *buf,int capacity,int cells,const char *msg){
 int n=0,w=0;
 for(const char*p=msg;*p&&n<capacity-8;){
  if(*p==27){int k=skip_vt102_codes((char*)p);p+=UMAX(1,k);continue;}
  if((unsigned char)*p<32||*p==127){p++;continue;}
  int width=1,k=is_utf8_head((char*)p)?get_utf8_width((char*)p,&width,NULL):1;
  if(k<1||k>4||width<0){p++;continue;}
  if(w+width>cells-1){memcpy(buf+n,"…",3);n+=3;w++;break;}
  memcpy(buf+n,p,k);n+=k;w+=width;p+=k;
 }
 buf[n]=0;
 return w;
}
static void info_row(struct view*v,int line,const char*msg){
 char buf[BUFFER_SIZE];
 int w=0,n=0;
 if(line==1){
  const char *zone=sw_value(v->owner,"gmcp[room][info][area]");
  if(!*zone)zone=sw_value(v->owner,"MSDP_AREA_NAME");
  if(*zone){
   // Keep space for hover, target and travel details in the same row.
   if(!*msg)msg=zone;
   else{
    w=footer_text(buf,sizeof buf,UMAX(3,v->w/2-3),zone);
    n=strlen(buf);
    memcpy(buf+n," · ",4);n+=4;w+=3;
   }
  }else if(!*msg)msg="Hover a room or click to preview";
 }
 w+=footer_text(buf+n,sizeof buf-n,v->w-w,msg);
 print_stdout(0,0,"\033[%d;%dH\033[0;48;2;44;50;59;38;2;224;232;240m%s%*s\033[0m",v->y+v->h-2+line,v->x,buf,v->w-w,"");
}
#include "doorview.inc"
static void view_footer(struct session*s){
 struct view *v=view_of(s);if(!v||!v->here)return;
 char msg[BUFFER_SIZE];struct room_data *r=s->map->room_list[v->here];
 door_overlay(v);draw_toolbar(v);
 const char *nearby=party_label(s,v->here);
 if(nearby)snprintf(msg,sizeof msg,"Here [%d] %s+%s · %s",v->here,vertical_symbol(r->exit_dirs),nearby,r->name);
 else snprintf(msg,sizeof msg,"Here [%d] %s%s",v->here,vertical_symbol(r->exit_dirs),r->name);
 door_summary(s,v->here,msg);info_row(v,0,msg);
 int id=v->hover?v->hover:v->goal;r=id?s->map->room_list[id]:NULL;
 struct walk *w=&v->walk;
 if(w->commands)snprintf(msg,sizeof msg,"Path %d/%d",w->confirmed,w->total);
 else if(w->route)snprintf(msg,sizeof msg,"Walk [%d] %d/%d%s",w->route[w->total],w->completed+w->confirmed,w->completed+w->total,w->retried?" rerouted":"");
 else if(!r&&intel_map_label(s,v->here))snprintf(msg,sizeof msg,"Here · %s",intel_map_label(s,v->here));
 else if(!r&&intel_map_label(s,0))snprintf(msg,sizeof msg,"%s",intel_map_label(s,0));
 else if(!r)msg[0]=0;
 else if(v->hover&&party_label(s,id))snprintf(msg,sizeof msg,"%s [%d] %s%s · %s",(db_marker(s,id)&2)?"DANGER":"Party",id,vertical_symbol(r->exit_dirs),party_label(s,id),r->name);
 else if(db_marker(s,id)&2)snprintf(msg,sizeof msg,"DANGER [%d] %s%s",id,vertical_symbol(r->exit_dirs),r->name);
 else if(v->hover&&intel_map_label(s,id))snprintf(msg,sizeof msg,"[%d] %s%s · %s%s%s",id,vertical_symbol(r->exit_dirs),intel_map_label(s,id),r->name,*r->note?" · ":"",r->note);
 else if(v->hover)snprintf(msg,sizeof msg,"Hover [%d] %s%s%s%s",id,vertical_symbol(r->exit_dirs),r->name,*r->note?" · ":"",r->note);
 else if(v->steps<0)snprintf(msg,sizeof msg,"Unreachable [%d] %s",id,r->name);
 else snprintf(msg,sizeof msg,"Target [%d] %d step%s · %s",id,v->steps,v->steps==1?"":"s",r->name);
 if(r&&!w->route&&v->hover)door_summary(s,id,msg);
 info_row(v,1,msg);
}
