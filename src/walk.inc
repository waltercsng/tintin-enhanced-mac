// Session-local mapper travel. Never execute commands embedded in a map exit.
static const char *sw_value(struct session *s,const char *key)
{
    struct listnode *n=search_nest_node_ses(s,(char*)key);
    return n?n->arg2:"";
}
static int sw_on(struct session *s,const char *key)
{
    return !strcmp(sw_value(s,key),"1");
}
static int sw_here(struct session *s)
{
    return atoi(sw_value(s,"gmcp[room][info][num]"));
}
static const char *sw_mode(struct session *s)
{
    const char *m=sw_value(s,"_sw_mode");
    if(!strcmp(m,"off"))return "off";
    return !strcmp(m,"turbo")?"turbo":!strcmp(m,"safe")?"safe":"instant";
}
static int sw_batch(struct session *s)
{
    int n=atoi(sw_value(s,"_sw_batch"));
    return n>=1&&n<=10?n:3;
}
static const char *sw_guard(struct session *s,int mapRun)
{
    if(s!=gtd->ses||!s->map||(!mapRun&&!ui_hover_enabled(s))||!HAS_BIT(s->flags,SES_FLAG_CONNECTED)||
       HAS_BIT(s->flags,SES_FLAG_CLOSED|SES_FLAG_LINKLOST|SES_FLAG_RUN))return "inactive session";
    if(!sw_on(s,"_sw_ready")||!HAS_BIT(s->map->flags,MAP_FLAG_NOFOLLOW))return "load the NukeFire mapper";
    if(strcasecmp(sw_value(s,"MSDP_POSITION"),"standing")||
       !strcasecmp(sw_value(s,"gmcp_combat_position"),"fighting")||
       atoi(sw_value(s,"gmcp[char][vitals][opponent][hp]"))>0)return "combat or not standing";
    struct listroot *path=s->list[LIST_PATH];
    if((path->update<path->used&&path->list[path->update]->val64>0)||
       sw_on(s,"maprun_paused")||sw_on(s,"ghmoving")||sw_on(s,"ghmrmoving")||
       sw_on(s,"ar_saved")||sw_on(s,"trackautohunt")||atoi(sw_value(s,"bh_remort_pending"))>0)
        return "another movement or recovery is in progress";
    const char *stage=sw_value(s,"bh_state");
    if(sw_on(s,"bh_active")?strcmp(stage,"HUNTING"):(*stage&&strcmp(stage,"IDLE")))return "Bothunt is busy";
    return NULL;
}
static const char *sw_direction(struct session *s,int from,int to)
{
    static const char *names[][2]={{"n","north"},{"s","south"},{"e","east"},{"w","west"},
        {"u","up"},{"d","down"},{"ne","northeast"},{"nw","northwest"},{"se","southeast"},{"sw","southwest"}};
    if(from<=0||from>=s->map->size||to<=0||to>=s->map->size||!s->map->room_list[from])return NULL;
    int dest;double weight;
    struct exit_data *e=NULL;
    while((e=route_edge(s,from,e,&dest,&weight))){
        if(dest!=to)continue;
        for(size_t i=0;i<sizeof names/sizeof *names;i++){
            if(strcasecmp(e->cmd,names[i][0])&&strcasecmp(e->cmd,names[i][1]))continue;
            if(strcasecmp(e->name,names[i][0])&&strcasecmp(e->name,names[i][1]))continue;
            // Refuse contradictory short and long aliases.
            for(struct exit_data *a=s->map->room_list[from]->f_exit;a;a=a->next)
                if(a->vnum!=to&&(!strcasecmp(a->name,names[i][0])||!strcasecmp(a->name,names[i][1])))return NULL;
            if(from==sw_here(s)){
                char key[96];
                snprintf(key,sizeof key,"gmcp[room][info][exits][%s]",names[i][1]);
                const char *reported=sw_value(s,key);
                if(!strcasecmp(reported,"closed")||!strcasecmp(reported,"locked")||!strcasecmp(reported,"open")){
                    snprintf(key,sizeof key,"gmcp[room][info][exit_details][%s][to]",names[i][1]);
                    reported=sw_value(s,key);
                }
                if(*reported&&atoi(reported)!=to)return NULL;
            }
            return names[i][0];
        }
    }
    return NULL;
}
static int saved_dir(const char *name);
static void sw_finish(struct view *v,const char *reason)
{
    struct session *s=v->owner;
    struct walk *w=&v->walk;
    if(!w->route)return;
    int goal=w->route[w->total],pause=w->paused,mapRun=w->mapRun;
    if(!w->burst&&w->commands&&w->sent>w->confirmed&&reason&&
       (!strcmp(reason,"cancelled")||!strcmp(reason,"Escape"))&&w->route[w->sent]){
        v->lateFrom=w->route[w->confirmed];v->lateTo=w->route[w->sent];
        v->lateIndex=w->confirmed;v->lateCount=w->total;
        v->lateDir=saved_dir(w->commands[w->confirmed]);v->lateUntil=w->deadline;
    }
    walk_clear(w);
    v->candidate=v->pressed=v->goal=0;
    SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
    if(reason){
        tintin_printf2(s,"Speedwalk stopped: %s.%s",reason,pause?" Hunt remains paused.":"");
        return;
    }
    tintin_printf2(s,"Speedwalk arrived [%d].",goal);
    if(mapRun){
        check_all_events(s,EVENT_FLAG_MAP,0,0,"END OF RUN");
        if(view_of(s)!=v||v->walk.route)return;
    }
    if(!pause||sw_guard(s,mapRun)||sw_here(s)!=goal)return;
    if(pause==1&&sw_on(s,"maphunt_paused")&&!sw_on(s,"maphunt_paused_by_death")){
        if(sw_on(s,"bh_active")&&strcmp(sw_value(s,"bh_state"),"HUNTING"))return;
        script_driver(s,LIST_COMMAND,"maphunt_resume_saved");
    }else if(pause==2&&sw_on(s,"gh_pause_active"))script_driver(s,LIST_COMMAND,"ghon");
}
#include "doors.inc"
#include "savedpath.inc"
void walk_cancel(struct session *s,const char *reason)
{
    struct view *v=view_of(s);
    if(v)sw_finish(v,reason);
}
// Mirror the actual safe route in #path without scheduling any unconfirmed sends.
static void map_run_path(struct session *s,struct walk *w)
{
    kill_list(s->list[LIST_PATH]);
    for(int i=0;i<w->total;i++){
        int from=w->route[i],to=w->route[i+1];
        const char *dir=sw_direction(s,from,to);
        double delay=0;
        for(struct exit_data *e=s->map->room_list[from]->f_exit;e;e=e->next)
            if(e->vnum==to&&e->delay>delay&&e->delay<1.e12)delay=e->delay;
        check_append_path(s,(char*)dir,"",delay,1,0);
    }
}
static int sw_plan(struct view *v,int goal,int avoid)
{
    struct session *s=v->owner;
    struct walk *w=&v->walk;
    int *route=NULL,from=s->map->in_room;
    int n=preview_path(s,from,goal,NULL,&route,from,avoid);
    if(n<=0){free(route);return 0;}
    for(int i=0;i<n;i++){
        if(!sw_direction(s,route[i],route[i+1])){free(route);return 0;}
    }
    free(w->route);w->route=route;w->total=n;
    w->completed+=w->confirmed;
    w->doorAttempts=w->doorPhase=0;
    w->confirmed=w->sent=w->failed=0;
    if(w->mapRun)map_run_path(s,w);
    w->ready=gtd->utime+50000;
    SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
    return 1;
}
#include "burst.inc"
static void walk_begin(struct view *v,int goal,int mapRun)
{
    struct session *s=v->owner;
    if(saved_pending(v)){db_message(s,"Waiting for the last path step to settle.");return;}
    if(mapRun!=2&&(db_marker(s,goal)&2)){db_message(s,"Dangerous destination refused.");return;}
    if(v->walk.route){if(mapRun)db_message(s,"Stop the current walk first.");return;}
    if(!sw_on(s,"_sw_ready")||(!mapRun&&!strcmp(sw_mode(s),"off")))return;
    const char *why=sw_guard(s,mapRun);
    if(!why&&(sw_here(s)<=0||sw_here(s)!=s->map->in_room||(!mapRun&&sw_here(s)!=v->here)))why="room not confirmed";
    if(!why&&sw_on(s,"bh_active")&&!sw_on(s,"maphunt"))why="Bothunt is not ready";
    if(why){tintin_printf2(s,"Speedwalk unavailable: %s.",why);return;}
    if(!(mapRun==2?saved_init(v):sw_plan(v,goal,0))){db_message(s,"No safe directional route.");return;}
    v->walk.mapRun=mapRun;
    int fast=mapRun==2?burst_mapped(s,&v->walk):1;
    if(fast<0){sw_finish(v,"blocked or conflicting path exit");return;}
    v->walk.burst=fast&&(!strcmp(sw_mode(s),"instant")||(mapRun&&!strcmp(sw_mode(s),"off")));
    v->walk.actual=sw_here(s);
    if(v->walk.burst)v->observedUntil=0;
    if(mapRun==1)map_run_path(s,&v->walk);
    v->walk.bothunt=sw_on(s,"bh_active");
    if(sw_on(s,"maphunt")){
        if(search_index_list(s->list[LIST_ALIAS],"maphunt_pause_save",NULL)<0||
           search_index_list(s->list[LIST_ALIAS],"maphunt_resume_saved",NULL)<0){
            sw_finish(v,"no hunt pause handler");return;
        }
        script_driver(s,LIST_COMMAND,"maphunt_pause_save");
        if(view_of(s)!=v||!v->walk.route)return;
        if(!sw_on(s,"maphunt_paused")||sw_on(s,"maphunt")){sw_finish(v,"hunt still active");return;}
        v->walk.paused=1;
        set_nest_node_ses(s,"keephunt","0");
    }else if(!strcmp(sw_value(s,"keephunt"),"9")){
        if(search_index_list(s->list[LIST_ALIAS],"^ghoff$",NULL)<0){sw_finish(v,"no autopilot pause handler");return;}
        script_driver(s,LIST_COMMAND,"ghoff");
        if(view_of(s)!=v||!v->walk.route)return;
        if(!sw_on(s,"gh_pause_active")){sw_finish(v,"autopilot still active");return;}
        v->walk.paused=2;
    }
    if(v->walk.burst){
        tintin_printf2(s,"Instant run to [%d], %d steps. Stop cancels retries only.",v->walk.route[v->walk.total],v->walk.total-v->walk.confirmed);
        return;
    }
    if(mapRun==2){tintin_printf2(s,"Path run: %d remaining. #path stop cancels.",v->walk.total-v->walk.confirmed);return;}
    tintin_printf2(s,"Speedwalk %s to [%d], %d steps. Esc or swstop cancels pending moves.",mapRun?"map run (confirmed)":sw_mode(s),goal,v->walk.total);
}
int saved_path_start(struct session *s,char *delay){
    if(!sw_on(s,"_sw_ready")||!s->map)return 0;
    struct listroot *path=s->list[LIST_PATH];
    int i=path->update;
    while(i<path->used&&saved_dir(path->list[i]->arg1)<0)i++;
    if(i==path->used)return 0;
    walk_begin(camera(s),0,2);
    return 1;
}
static void walk_start(struct view *v,int goal){walk_begin(v,goal,0);}
int map_run_active(struct session *s){
    struct view *v=view_of(s);
    return v&&v->walk.route&&v->walk.mapRun;
}
int map_run_stop(struct session *s){
    struct view *v=view_of(s);
    if(!v||!v->walk.route||(!v->walk.mapRun&&!v->walk.burst))return 0;
    sw_finish(v,"cancelled");
    return 1;
}
void walk_command(struct session *s,char *arg)
{
    char op[32]="",value[32]="";
    sscanf(arg,"%31s %31s",op,value);
    struct view *v=view_of(s);
    struct walk *w=v?&v->walk:NULL;
    int active=w&&w->route;
    if(!strcmp(op,"room")){
        int id=sw_here(s);
        if(s->map&&id>0&&id<s->map->size&&s->map->in_room==id&&s->map->room_list[id]){
            v=camera(s);door_room(v,id);
            if(!active)saved_late_room(v,id);
            if(!v->limit)v->limit=50;
            if(!v->hideTrail&&(!v->count||v->trail[0]!=id)){
                if(v->count<v->limit)v->count++;
                memmove(v->trail+1,v->trail,(v->count-1)*sizeof(int));
                v->trail[0]=id;
                SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
            }
        }
        if(!active)return;
        const char *why=sw_guard(s,w->mapRun);
        if(why){sw_finish(v,why);return;}
        int here=sw_here(s);
        if(here<=0||here!=s->map->in_room){sw_finish(v,"unconfirmed room");return;}
        if(w->burst){burst_progress(v,here);return;}
        if(here==w->route[w->confirmed])return;
        if(w->commands&&!saved_matches(v)){sw_finish(v,"path changed");return;}
        if(w->commands&&w->confirmed<w->sent&&!w->route[w->confirmed+1])w->route[w->confirmed+1]=here;
        if(w->confirmed==w->sent||here!=w->route[w->confirmed+1]){
            sw_finish(v,"unexpected room");return;
        }
        int from=w->route[w->confirmed];
        const char *step=w->commands?w->commands[w->confirmed]:sw_direction(s,from,here);
        int d=step?door_index(step):-1;
        if(d>=0&&door_get(s,from,d))door_note(s,from,d,DR_OPEN);
        w->doorPhase=w->doorAttempts=0;
        if(w->mapRun){
            struct listroot *path=s->list[LIST_PATH];
            if(path->used!=w->total||path->update!=w->confirmed){sw_finish(v,"path changed");return;}
            path->update++;
        }
        w->confirmed++;
        w->ready=gtd->utime+75000;
        SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
        return;
    }
    if(!strcmp(op,"stop")){if(active)sw_finish(v,"cancelled");else db_message(s,"Speedwalk idle.");return;}
    if(!strcmp(op,"combat")){if(active)sw_finish(v,"combat");return;}
    if(*value&&active){db_message(s,"Stop speedwalk before changing settings.");return;}
    if(*value&&!strcmp(op,"mode")){
        if(strcmp(value,"off")&&strcmp(value,"instant")&&strcmp(value,"safe")&&strcmp(value,"turbo")){
            db_message(s,"swmode instant|turbo|safe|off");return;
        }
        set_nest_node_ses(s,"_sw_mode","%s",value);
    }
    if(*value&&!strcmp(op,"batch")){
        if(strlen(value)>2||strspn(value,"0123456789")!=strlen(value)||atoi(value)<1||atoi(value)>10){
            db_message(s,"swbatch 1-10");return;
        }
        set_nest_node_ses(s,"_sw_batch","%s",value);
    }
    if(!strcmp(op,"status"))set_nest_node_ses(s,"_sw_status","%s",active?"active":"idle");
    tintin_printf2(s,"Speedwalk %s, mode %s, turbo batch %d.",active?"active":"idle",sw_mode(s),sw_batch(s));
}
void walk_line(struct session *s,const char *line)
{
    struct view *v=view_of(s);
    if(!v)return;
    if(v->suppressPick){set_nest_node_ses(s,"_sw_door_event","0");v->suppressPick=0;}
    if(v->walk.route&&(strstr(line,"closed.")||strstr(line,"locked")||strstr(line,"You open"))){
        set_nest_node_ses(s,"_sw_door_event","1");v->suppressPick=1;
    }
    door_line(v,line);
    if(!v->walk.route)return;

    if(!strncmp(line,"You can't move while fighting",29)||!strncmp(line,"No way! You're fighting",23)){
        sw_finish(v,"combat");return;
    }
    if(v->walk.burst)return;
    if(v->walk.doorPhase&&v->walk.sent==v->walk.confirmed)return;
    if(!strncmp(line,"Alas, you cannot go that way",28)||!strncmp(line,"You cannot go that way",22)||
       !strncmp(line,"You can't go that way",21)||!strncmp(line,"The guard humiliates you, and blocks your way.",46)||
       !strcmp(line,"It is locked.")||!strcmp(line,"It is closed.")||
       (!strncmp(line,"The ",4)&&(strstr(line," is closed.")||strstr(line," is locked.")))){
        struct walk *w=&v->walk;
        if(w->failed||w->retried||w->sent-w->confirmed!=1){sw_finish(v,"movement failed or batch position uncertain");return;}
        w->failed=1;w->ready=gtd->utime+200000;
    }
}
void walk_tick(void)
{
    for(struct view *p=views;p;p=p->next){
        if(p->walk.route&&p->owner!=gtd->ses){sw_finish(p,"session changed");return;}
    }
    struct session *s=gtd->ses;
    struct view *v=view_of(s);
    if(!v||!v->walk.route)return;
    struct walk *w=&v->walk;
    if(gtd->macro_buf[0]==27&&!gtd->macro_buf[1]){
        if(!w->escape)w->escape=gtd->utime;
        if(gtd->utime-w->escape>=50000){
            gtd->macro_buf[0]=0;sw_finish(v,"Escape");
        }
        return;
    }
    w->escape=0;
    const char *why=sw_guard(s,w->mapRun);
    if(why){sw_finish(v,why);return;}
    if(w->bothunt!=sw_on(s,"bh_active")||sw_on(s,"maphunt")||!strcmp(sw_value(s,"keephunt"),"9")||
       (w->paused==1&&!sw_on(s,"maphunt_paused"))||(w->paused==2&&!sw_on(s,"gh_pause_active"))){
        sw_finish(v,"automation changed");return;
    }
    if(w->burst){burst_tick(v);return;}
    if(sw_here(s)!=w->route[w->confirmed]||s->map->in_room!=sw_here(s)){sw_finish(v,"map out of sync");return;}
    if(gtd->utime<w->ready)return;
    if(w->doorPhase==WAIT_OPEN||w->doorPhase==WAIT_UNLOCK){
        if(gtd->utime>=w->deadline)sw_finish(v,"door confirmation timed out");
        return;
    }
    if(w->failed){
        if(w->commands){sw_finish(v,"path movement failed");return;}
        if(w->confirmed>=w->sent||!sw_plan(v,w->route[w->total],w->route[w->confirmed+1])){
            sw_finish(v,"no alternate route");return;
        }
        w->retried=1;db_message(s,"Speedwalk rerouted once.");return;
    }
    if(w->sent>w->confirmed){
        if(gtd->utime>=w->deadline)sw_finish(v,"room confirmation timed out");
        return;
    }
    if(w->confirmed==w->total){sw_finish(v,NULL);return;}
    if(w->commands){saved_step(v);return;}
    const char *mode=w->mapRun?"safe":sw_mode(s);
    int batch=!strcmp(mode,"safe")?1:!strcmp(mode,"instant")?w->total:sw_batch(s);
    int end=UMIN(w->total,w->sent+batch);
    w->deadline=gtd->utime+8000000;
    while(w->sent<end){
        const char *dir=sw_direction(s,w->route[w->sent],w->route[w->sent+1]);
        if(!dir){
            if(w->sent==w->confirmed&&!w->retried&&
               sw_plan(v,w->route[w->total],w->route[w->sent+1])){
                w->retried=1;db_message(s,"Speedwalk rerouted once.");return;
            }
            sw_finish(v,"route is no longer safe");return;
        }
        if(w->mapRun){
            struct listroot *path=s->list[LIST_PATH];
            if(path->used!=w->total||path->update!=w->sent||strcmp(path->list[w->sent]->arg1,dir)){
                sw_finish(v,"path changed");return;
            }
        }
        int d=door_index(dir);
        int state=d<0?0:door_get(s,w->route[w->sent],d);
        if(w->doorPhase||state){
            if(w->sent!=w->confirmed)return;
            end=w->sent+1;
            if(w->doorPhase&&w->doorDir!=d){sw_finish(v,"door direction changed");return;}
            if(!w->doorPhase&&state>=DR_CLOSED)door_request(v,d,state);
            if(w->doorPhase==NEED_OPEN||w->doorPhase==NEED_UNLOCK){door_send(v);return;}
        }
        w->sent++;
        // Match #send line endings without recording the mapper leg into a user path.
        char line[BUFFER_SIZE];
        int length=substitute(s,(char*)dir,line,SUB_EOL);
        write_line_mud(s,line,length);
        if(view_of(s)!=v||!w->route||w->failed)return;
        if(w->sent<end&&(why=sw_guard(s,w->mapRun))){sw_finish(v,why);return;}
    }
}
