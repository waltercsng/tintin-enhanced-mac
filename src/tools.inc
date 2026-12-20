void places_changed(struct session *s)
{
    ui_invalidate(s);
    SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
}
static const char *place_color(struct view *v,int id,int rgb)
{
    static const char *colors[][2]={
        {"<Fba86ff>","186;134;255"},{"<F9582d6>","149;130;214"},
        {"<F776ca9>","119;108;169"},{"<F5e5784>","94;87;132"}};
    if(party_label(v->owner,id))return rgb?"255;110;199":"<Fff6ec7>";
    if(db_marker(v->owner,id)&1)return rgb?"255;184;60":"<Fffb83c>";
    switch(intel_map_layer(v->owner,id)){
        case 1:return rgb?"39;219;180":"<F27dbb4>";
        case 2:return rgb?"255;134;58":"<Fff863a>";
        case 3:return rgb?"246;224;92":"<Ff6e05c>";
    }
    if(!v->hideTrail)for(int i=0;i<v->count;i++)
        if(v->trail[i]==id)return colors[4*i/v->limit][rgb];
    return rgb?"150;171;194":NULL;
}
static char *place_word(char **p)
{
    char *word=*p;
    word+=strspn(word," ");
    *p=word+strcspn(word," ");
    if(**p){*(*p)++=0;*p+=strspn(*p," ");}
    return word;
}
static int place_number(const char *p)
{
    if(!*p||strlen(p)>9||p[strspn(p,"0123456789")])return 0;
    return atoi(p);
}
static void place_preview(struct view *v,int id,int go)
{
    struct session *s=v->owner;
    if(v->walk.route){db_message(s,"Walk active.");return;}
    if(id<=0||id>=s->map->size||!s->map->room_list[id]){
        db_message(s,"Room missing.");return;
    }
    if(go){
        if(!strcmp(sw_mode(s),"off")){db_message(s,"Speedwalk disabled.");return;}
        walk_start(v,id);return;
    }
    center_view(v);v->anchor=id;explore_view(v);
    v->here=s->map->in_room;v->size=s->map->size;
    v->goal=id;free(v->path);v->path=calloc(v->size,1);
    v->steps=preview_path(s,v->here,id,v->path,NULL,0,0);
    tintin_printf2(s,"Preview [%d] %s",id,s->map->room_list[id]->name);
}
int farm_origin(struct session *s)
{
    if(!s->map)return 0;
    int id=s->map->in_room;
    return id>0 && id<s->map->size && s->map->room_list[id]?id:0;
}
void farm_preview(struct session *s,int id)
{
    int here=farm_origin(s);
    if(!here||id<=0||id>=s->map->size||!s->map->room_list[id]){
        db_message(s,"Farm preview unavailable. Check map position and destination.");return;
    }
    if((db_marker(s,id)&2)||preview_path(s,here,id,NULL,NULL,0,0)<0){
        db_message(s,"No safe route to this farming location.");return;
    }
    if(id==here){db_message(s,"Already at this farming location.");return;}
    place_preview(camera(s),id,0);
}
static void place_search(struct view *v,char *query,int notes)
{
    struct session *s=v->owner;
    int exact=notes?0:place_number(query),count=0,first=0;
    if(!*query){db_message(s,"Enter search text or VNUM.");return;}
    for(int id=1;id<s->map->size;id++){
        struct room_data *r=s->map->room_list[id];
        if(!r||(exact?id!=exact:!strcasestr(notes?r->note:r->name,query)))continue;
        if(++count>10){db_message(s,"More matches. Narrow the search.");break;}
        if(!first)first=id;
        int n=preview_path(s,s->map->in_room,id,NULL,NULL,0,0);
        char dist[32];
        if(db_marker(s,id)&2)strcpy(dist,"DANGER");
        else if(n<0)strcpy(dist,"unreachable");
        else snprintf(dist,sizeof dist,"%d steps",n);
        tintin_printf2(s,"[%d] %s %s %s",id,dist,r->name,r->note);
    }
    if(count==1)place_preview(v,first,0);
    if(!count)db_message(s,"No matching rooms.");
}
static void tools_command(struct session *s,char *args)
{
    char *kind=place_word(&args);
    if(!strcmp(kind,"mparty")){
        char *action=place_word(&args);
        int target=party_command(s,action,args);
        if(target&&party_known(s,target)&&party_known(s,s->map->in_room))
            place_preview(camera(s),target,0);
        return;
    }
    int here=s->map?s->map->in_room:0;
    if(here<=0||here>=s->map->size||!s->map->room_list[here]){
        db_message(s,"Locate your room first.");return;
    }
    struct view *v=camera(s);
    if(!strcmp(kind,"msearch")){
        int notes=!strncmp(args,"note ",5);
        place_search(v,args+(notes?5:0),notes);return;
    }
    char *op=place_word(&args);
    int add=!strcmp(op,"add"),del=!strcmp(op,"del"),on=!strcmp(op,"on"),off=!strcmp(op,"off");
    if(!strcmp(kind,"mtrail")){
        int n=place_number(args);
        if(!v->limit)v->limit=50;
        if(on||off)v->hideTrail=off;
        else if(!strcmp(op,"clear"))v->count=0;
        else if(!strcmp(op,"size")&&n&&n<=500){v->limit=n;if(v->count>n)v->count=n;}
        else if(*op){db_message(s,"mtrail on|off|clear|size 1-500");return;}
        tintin_printf2(s,"Trail %s %d/%d",v->hideTrail?"off":"on",v->count,v->limit);
        redraw_view(v);return;
    }
    if(!strcmp(kind,"mnote")){
        if(!strcmp(op,"find")){place_search(v,args,1);return;}
        int show=!*op||!strcmp(op,"show");
        int id=show&&*args?place_number(args):here;
        if(!id||id>=s->map->size||!s->map->room_list[id]){db_message(s,"Room missing.");return;}
        struct room_data *r=s->map->room_list[id];
        if(!show){
            int clear=!strcmp(op,"clear");
            if(clear?*args!=0:((!add&&strcmp(op,"edit"))||!*args)){
                db_message(s,"mnote add|edit TEXT, show [VNUM], clear, find TEXT");return;
            }
            char buf[513];
            int append=add&&*r->note;
            if(strpbrk(args,"{}\r\n\033")||snprintf(buf,sizeof buf,"%s%s%s",append?r->note:"",append?" / ":"",args)>=sizeof buf){
                db_message(s,"Use plain text up to 512 bytes without braces.");return;
            }
            RESTRING(r->note,buf);
            db_mark(s,id);redraw_view(v);
        }
        tintin_printf2(s,"Note [%d] %s",id,*r->note?r->note:"(empty)");return;
    }
    int danger=!strcmp(kind,"mdanger");
    if(!danger&&strcmp(kind,"mb"))return;
    if(danger&&(on||off)){
        v->hideDanger=off;redraw_view(v);db_message(s,"Danger avoidance remains active.");return;
    }
    if(!*op||!strcmp(op,"list")){db_places(s,danger,"list","",0);return;}
    char *name=danger?"":place_word(&args);
    int id=*args?place_number(args):here;
    if(!danger&&(!*name||strlen(name)>32||name[strspn(name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")]))goto usage;
    if(add||(danger&&del)){
        if(!id||id>=s->map->size||(add&&!s->map->room_list[id]))goto usage;
    }else if(danger||*args||(!del&&strcmp(op,"show")&&strcmp(op,"go")))goto usage;
    id=db_places(s,danger,op,name,id);
    if(id)place_preview(v,id,!strcmp(op,"go"));
    return;
usage:
    db_message(s,danger?"mdanger add|del [VNUM], list, on|off":"mb add NAME [VNUM], list, show|go|del NAME");
}

void party_redraw(struct session *s){SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);}
int party_known(struct session *s,int id){
    return s->map&&id>0&&id<s->map->size&&s->map->room_list[id]!=NULL;
}
const char *party_self(struct session *s,int *here){
    if(!HAS_BIT(s->flags,SES_FLAG_CONNECTED)||HAS_BIT(s->flags,SES_FLAG_CLOSED|SES_FLAG_LINKLOST))return "";
    int id=place_number(sw_value(s,"gmcp[room][info][num]"));
    if(!party_known(s,id)||s->map->in_room!=id)return "";
    *here=id;
    return sw_value(s,"gmcp[char][status][name]");
}
const char *party_member(struct session *s,int index,int *local){
    struct listnode *group=search_nest_node_ses(s,"gmcp[group][members]");
    if(!group||!group->root||index>=group->root->used)return NULL;
    struct listroot *r=group->root->list[index]->root;
    if(!r)return "";
    struct listnode *name=search_nest_node(r,"name"),*here=search_nest_node(r,"info[here]");
    *local=here&&!strcmp(here->arg2,"1");
    return name?name->arg2:"";
}
