// Preflight the entire saved suffix before sending anything. A mixed or
// incomplete route stays on the confirmed runner, including its custom actions.
static int burst_mapped(struct session *s,struct walk *w)
{
    for(int i=w->confirmed;i<w->total;i++)
        if(saved_dir(w->commands[i])<0)return 0;
    for(int i=w->confirmed;i<w->total;i++){
        int from=w->route[i],d=saved_dir(w->commands[i]);
        int to=saved_destination(s,from,d);
        if(to<0)return -1;
        if(!to||!s->map->room_list[to])return 0;
        int found=0;
        for(struct exit_data *e=s->map->room_list[from]->f_exit;e;e=e->next){
            if(saved_dir(e->name)!=d)continue;
            if(e->vnum!=to)return -1;
            if(saved_dir(e->cmd)!=d)return 0;
            found=1;
        }
        if(!found)return 0;
        w->route[i+1]=to;
    }
    return 1;
}
static const char *burst_dir(struct session *s,struct walk *w,int i){
    return w->commands?w->commands[i]:sw_direction(s,w->route[i],w->route[i+1]);
}
static int burst_write(struct view *v,const char *cmd){
    struct session *s=v->owner;
    char out[BUFFER_SIZE];
    int len=substitute(s,(char*)cmd,out,SUB_EOL);
    write_line_mud(s,out,len);
    return view_of(s)==v&&v->walk.route&&v->walk.burst;
}
static void burst_send(struct view *v){
    struct session *s=v->owner;
    struct walk *w=&v->walk;
    w->actual=s->map->in_room;
    w->diverged=0;
    w->deadline=gtd->utime+5000000;
    while(w->sent<w->total){
        int i=w->sent,from=w->route[i];
        const char *dir=burst_dir(s,w,i);
        if(!dir){sw_finish(v,"route changed");return;}
        int d=door_index(dir);
        if(d>=0&&door_get(s,from,d)>=DR_CLOSED){
            char word[24],cmd[96];
            snprintf(word,sizeof word,"%s",door_safe_word(s,from,d));
            snprintf(cmd,sizeof cmd,"unlock %s %s",word,door_dirs[d]);
            if(!burst_write(v,cmd))return;
            snprintf(cmd,sizeof cmd,"open %s %s",word,door_dirs[d]);
            if(!burst_write(v,cmd))return;
        }
        w->sent++;
        if(!burst_write(v,dir))return;
    }
    SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
}
static int burst_path_ok(struct view *v){
    struct walk *w=&v->walk;
    if(!w->mapRun)return 1;
    struct listroot *p=v->owner->list[LIST_PATH];
    return p->used==w->total&&p->update==w->confirmed&&(!w->commands||saved_matches(v));
}
static void burst_progress(struct view *v,int here){
    struct walk *w=&v->walk;
    struct session *s=v->owner;
    if(here==w->actual)return; // repeated room data is not progress
    if(!burst_path_ok(v)){sw_finish(v,"path changed");return;}
    w->actual=here;
    w->deadline=gtd->utime+5000000;
    int i=w->confirmed;
    if(i<w->sent&&w->route[i+1]==here){
        const char *dir=burst_dir(s,w,i);
        int d=dir?door_index(dir):-1;
        if(!w->diverged&&d>=0&&door_get(s,w->route[i],d))door_note(s,w->route[i],d,DR_OPEN);
        w->confirmed++;
        w->diverged=0;
    }else if(here==w->route[w->total]&&w->sent==w->total){
        w->confirmed=w->total;
        w->diverged=0;
    }else{
        w->diverged=1;
        // The server can coalesce intermediate room reports.
        for(int j=i+2;j<=w->sent;j++)if(w->route[j]==here){
            w->confirmed=j;w->diverged=0;break;
        }
    }
    if(w->mapRun)s->list[LIST_PATH]->update=w->confirmed;
    SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
}
static void burst_tick(struct view *v){
    struct session *s=v->owner;
    struct walk *w=&v->walk;
    if(sw_here(s)!=w->actual||s->map->in_room!=w->actual){sw_finish(v,"map out of sync");return;}
    if(!burst_path_ok(v)){sw_finish(v,"path changed");return;}
    int goal=w->route[w->total];
    if(w->confirmed==w->total&&w->actual==goal){sw_finish(v,NULL);return;}
    if(w->sent==w->confirmed&&!w->diverged){burst_send(v);return;}
    if(gtd->utime<w->deadline)return;
    if(w->retried){sw_finish(v,"second stall, no further retry");return;}
    int avoid=w->diverged||w->confirmed>=w->total?0:w->route[w->confirmed+1];
    // The second attempt uses a newly calculated route, never old commands.
    if(w->commands){
        for(int i=0;i<w->total;i++)free(w->commands[i]);
        free(w->commands);w->commands=NULL;
    }
    if(!sw_plan(v,goal,avoid)&&(!avoid||!sw_plan(v,goal,0))){
        sw_finish(v,"no safe route from last confirmed room");return;
    }
    w->retried=1;
    db_message(s,"Speedwalk stalled for 5 seconds. Retrying once.");
    if(view_of(s)==v&&w->route&&w->burst)burst_send(v);
}
