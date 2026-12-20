const char *db_actor(struct session *s){return s->name;}
void db_message(struct session *s,const char *msg){tintin_printf2(s,"%s",msg);}
char *room_dump(struct session *s,int id)
{
 struct room_data *r=s->map->room_list[id];
 if(!r)return strdup("");
 char *p=NULL;size_t len=0;FILE *f=open_memstream(&p,&len);
 if(!f)return NULL;
 fprintf(f,"R {%d}{%d}{%s}{%s}{%s}{%s}{%s}{%s}{%s}{%s}{%.3f}{%s}\n",id,r->flags&~ROOM_FLAG_PATH,r->color,r->name,r->symbol,r->desc,r->area,r->note,r->terrain,r->data,r->weight,r->id);
 for(struct exit_data *e=r->f_exit;e;e=e->next)
  fprintf(f,"E {%d}{%s}{%s}{%d}{%d}{%s}{%.3f}{%s}{%.2f}\n",e->vnum,e->name,e->cmd,e->dir,e->flags,e->data,e->weight,e->color,e->delay);
 if(fclose(f)){free(p);return NULL;}
 return p;
}
static int applying;
void room_apply(struct session *s,int id,const char *data)
{
 struct map_data *m=s->map;
 struct room_data *old=m->room_list[id];
 int flags=m->flags;
 if(!*data&&id==m->in_room){db_message(s,"MapDB deleted current room. Keeping local position until next load.");return;}
 applying=1;
 m->flags=(flags|MAP_FLAG_READ)&~MAP_FLAG_SYNC;
 if(old){
  while(old->f_exit)delete_exit(s,id,old->f_exit);
  delete_room_data(old);
  m->room_list[id]=NULL;
 }
 char *copy=strdup(data),*line,*next=copy;
 while((line=strsep(&next,"\n"))&&*line){
  if(*line=='R')create_room(s,"%s",line+2);
  else create_exit(s,id,"%s",line+2);
 }
 free(copy);
 if(old){
  if(m->room_list[id]){*old=*m->room_list[id];free(m->room_list[id]);m->room_list[id]=old;}
  else{
   memset(m->grid_rooms,0,m->max_grid_x*m->max_grid_y*sizeof(*m->grid_rooms));
   free(old);
  }
 }
 m->flags=flags;applying=0;
 ui_invalidate(s);SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
}
int db_position(struct session *s){return s->map->in_room;}
