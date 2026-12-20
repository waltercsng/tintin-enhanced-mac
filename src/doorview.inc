// Draw at fixed cell coordinates after the map, leaving mouse hit boxes intact.
static void door_overlay(struct view *v){
 for(int j=0;j<v->rows;j++)for(int i=0;i<v->cols;i++){
  int id=v->cells[j*v->cols+i];
  if(!id)continue;
  int w=v->cw,h=v->ch,compact=0;
  for(int d=0;d<6;d++){
   int st=door_get(v->owner,id,d);
   if(!st)continue;
   int x=w/2,y=0;
   if(h==1&&(w==1||(d!=2&&d!=3))){
    compact=UMAX(compact,st);continue;
   }
   if(w==5){
    static const int dx[]={3,3,4,0,1,1};
    x=dx[d];y=d==1||d==5;
   }else{
    if(d==1)y=h-1;
    if(d>=2){y=h>1?1:0;x=d==2?w-1:d==3?0:d==4?w/2-1:w/2+1;}
   }
   if(x<w&&y<h&&i*w+x<v->w&&j*h+y<v->h-2-v->bar)
    print_stdout(0,0,"\033[%d;%dH\033[38;2;%sm%s\033[0m",v->y+j*h+y,v->x+i*w+x,door_colors[st],door_marks[st]);
  }
  if(compact&&id!=v->here&&id!=v->goal&&id!=v->hover&&!(v->goal&&v->path[id])&&
    !(db_marker(v->owner,id)&2)&&!party_label(v->owner,id)&&!intel_map_layer(v->owner,id)&&
    !(v->owner->map->room_list[id]->exit_dirs&(MAP_DIR_U|MAP_DIR_D)))
   print_stdout(0,0,"\033[%d;%dH\033[38;2;%sm%s\033[0m",v->y+j*h,v->x+i*w+w/2,door_colors[compact],door_marks[compact]);
 }
}
static void door_summary(struct session *s,int id,char *msg){
 char labels[64]="";
 for(int i=0;i<6;i++){
  int st=door_get(s,id,i);
  if(st)snprintf(labels+strlen(labels),sizeof labels-strlen(labels),"%c:%s ","NSEWUD"[i],door_marks[st]);
 }
 char *at=strstr(msg,"] ");
 if(!*labels||!at)return;
 at+=2;
 size_t n=strlen(labels),limit=BUFFER_SIZE-(at-msg)-n-1;
 size_t len=UMIN(strlen(at),limit);memmove(at+n,at,len);memcpy(at,labels,n);
 at[n+len]=0;
}
