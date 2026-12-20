// Preserve the ordered command list on the first attempt and throughout confirmed runs.
static int saved_dir(const char *name){
    int d=door_index(name);
    if(d>=0)return d;
    static const char *diag[][2]={{"ne","northeast"},{"nw","northwest"},{"se","southeast"},{"sw","southwest"}};
    for(int i=0;i<4;i++)if(!strcasecmp(name,diag[i][0])||!strcasecmp(name,diag[i][1]))return i+6;
    return -1;
}
static int saved_matches(struct view *v){
    struct listroot *p=v->owner->list[LIST_PATH];
    struct walk *w=&v->walk;
    return p->used==w->total&&p->update==w->confirmed&&
        (p->update==p->used||!strcmp(p->list[p->update]->arg1,w->commands[p->update]));
}
static int saved_init(struct view *v){
    struct listroot *p=v->owner->list[LIST_PATH];
    struct walk *w=&v->walk;
    w->total=p->used;
    w->sent=w->confirmed=p->update;
    w->route=calloc(p->used+1,sizeof(int));
    w->commands=calloc(p->used,sizeof(char*));
    if(!w->route||!w->commands)goto failed;
    for(int i=p->update;i<p->used;i++){
        w->commands[i]=strdup(p->list[i]->arg1);
        if(!w->commands[i])goto failed;
    }
    w->route[p->update]=v->owner->map->in_room;
    w->ready=gtd->utime+50000;
    return 1;
failed:
    walk_clear(w);
    return 0;
}
static int saved_destination(struct session *s,int id,int d){
    int to=0;
    for(struct exit_data *e=s->map->room_list[id]->f_exit;e;e=e->next){
        if(saved_dir(e->name)!=d)continue;
        if((to&&to!=e->vnum)||HAS_BIT(e->flags,EXIT_FLAG_BLOCK|EXIT_FLAG_AVOID))return -1;
        to=e->vnum;
    }
    if(d<6&&id==sw_here(s)){
        char key[96];
        snprintf(key,sizeof key,"gmcp[room][info][exits][%s]",door_dirs[d]);
        int report=atoi(sw_value(s,key)),detail=atoi(door_detail(s,d,"to"));
        if(detail>0&&report>0&&detail!=report)return -1;
        if(report<=0)report=detail;
        if(report>0&&to&&report!=to)return -1;
        if(report>0)to=report;
    }
    if(to&&(to<=0||to>=s->map->size||db_disputed(s,id,to)||(db_marker(s,to)&2)||
       (s->map->room_list[to]&&HAS_BIT(s->map->room_list[to]->flags,ROOM_FLAG_BLOCK|ROOM_FLAG_AVOID))))return -1;
    return to;
}
static void saved_step(struct view *v){
    struct session *s=v->owner;
    struct walk *w=&v->walk;
    if(!saved_matches(v)){sw_finish(v,"path changed");return;}
    int i=w->confirmed,here=w->route[i];
    struct listnode *node=s->list[LIST_PATH]->list[i];
    int d=saved_dir(node->arg1);
    if(d<0){
        // Consume a custom command exactly once. It may modify the path or close the session.
        char *cmd=strdup(node->arg1);
        if(!cmd){sw_finish(v,"out of memory");return;}
        w->route[i+1]=here;
        w->sent=w->confirmed=++s->list[LIST_PATH]->update;
        script_driver(s,LIST_COMMAND,cmd);
        free(cmd);
        return;
    }
    int dest=saved_destination(s,here,d);
    if(dest<0){sw_finish(v,"blocked or conflicting path exit");return;}
    w->route[i+1]=dest;

    int state=door_get(s,here,d);
    if(!w->doorPhase&&state>=DR_CLOSED)door_request(v,d,state);
    if(w->doorPhase==NEED_OPEN||w->doorPhase==NEED_UNLOCK){door_send(v);return;}
    w->deadline=gtd->utime+8000000;
    w->sent++;
    char out[BUFFER_SIZE];
    int len=substitute(s,node->arg1,out,SUB_EOL);
    write_line_mud(s,out,len);
}

static int saved_pending(struct view *v){
    if(!v->lateUntil)return 0;
    struct listroot *p=v->owner->list[LIST_PATH];
    if(gtd->utime>=v->lateUntil||p->used!=v->lateCount||p->update!=v->lateIndex||
       saved_dir(p->list[p->update]->arg1)!=v->lateDir){
        v->lateUntil=0;return 0;
    }
    return 1;
}
static void saved_late_room(struct view *v,int here){
    if(!saved_pending(v)||here==v->lateFrom)return;
    if(here==v->lateTo){
        v->owner->list[LIST_PATH]->update++;
        db_message(v->owner,"Last path step confirmed. Path remains stopped.");
    }
    v->lateUntil=0;
}
