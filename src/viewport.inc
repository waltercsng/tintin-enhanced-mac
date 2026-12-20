// Per-session camera. The actual room and mapper center remain unchanged.
static const int levels[]={25,50,100,150,200};
static const int widths[]={1,3,5,7,9};
static const int heights[]={1,1,2,3,4};
static struct view *camera(struct session *s)
{
    struct view *v=view_of(s);
    if(!v){
        v=calloc(1,sizeof *v);
        v->owner=s;v->next=views;views=v;
        v->zoom=2;v->toolbar=1;
    }
    return v;
}
static void redraw_view(struct view *v)
{
    v->candidate=v->pressed=v->hover=0;
    v->pending=1;
    SET_BIT(v->owner->flags,SES_FLAG_UPDATEVTMAP);
}
static void center_view(struct view *v)
{
    v->panX=v->panY=v->floor=v->dragging=0;
    v->anchor=0;v->until=0;v->hold=0;
    redraw_view(v);
}
static void explore_view(struct view *v)
{
    if(!v->anchor)v->anchor=v->owner->map->in_room;
    v->until=gtd->utime+10000000;
    redraw_view(v);
}
static void camera_timer(void)
{
    struct view *v=view_of(gtd->ses);
    if(v&&v->until&&gtd->utime>=v->until&&!v->hold)center_view(v);
}
static void zoom_view(struct view *v,int n)
{
    v->zoom=URANGE(0,n,4);
    v->dragging=0;
    if(v->anchor)v->until=gtd->utime+10000000;
    redraw_view(v);
}
static void move_floor(struct view *v,int n)
{
    v->floor=URANGE(-50,n,50);
    v->dragging=0;
    explore_view(v);
}
static void view_command(struct session*s,char *arg)
{
    if(!s->map){db_message(s,"Load a map first.");return;}
    struct view *v=camera(s);
    char cmd[24]="",value[24]="";
    sscanf(arg,"%23s %23s",cmd,value);
    if(!strcmp(cmd,"center"))center_view(v);
    else if(!strcmp(cmd,"zoom")&&*value){
        int i=0;
        for(;i<5;i++)if(atoi(value)==levels[i]&&strspn(value,"0123456789")==strlen(value))break;
        if(i==5){db_message(s,"mapzoom 25|50|100|150|200");return;}
        zoom_view(v,i);
    }else if(!strcmp(cmd,"floor")&&*value){
        if(!strcmp(value,"auto"))center_view(v);
        else if(!strcmp(value,"up"))move_floor(v,v->floor+1);
        else if(!strcmp(value,"down"))move_floor(v,v->floor-1);
        else{
            char *end;
            long n=strtol(value,&end,10);
            if(*end||n< -50||n>50){db_message(s,"mfloor up|down|auto|-50..50");return;}
            move_floor(v,(int)n);
        }
    }else if((!strcmp(cmd,"toolbar")||!strcmp(cmd,"follow"))&&*value){
        int on=!strcmp(value,"on");
        if(!on&&strcmp(value,"off")){db_message(s,"Use on or off.");return;}
        if(!strcmp(cmd,"toolbar")){v->toolbar=on;redraw_view(v);}
        else{
            v->hold=!on;
            if(on)center_view(v);else explore_view(v);
        }
    }
    tintin_printf2(s,"Map zoom %d%% floor %+d pan %d,%d toolbar %s follow %s",
        levels[v->zoom],v->floor,v->panX,v->panY,v->toolbar?"on":"off",
        v->hold?"off":v->anchor?"auto":"on");
}
static int toolbar_height(struct view*v,int h){return v->toolbar&&h>=5;}
static int tile_height(struct view*v,int rows){return UMIN(heights[v->zoom],rows);}
static void draw_camera_grid(struct session *s,struct view *v)
{
    struct map_data *m=s->map;
    if(v->anchor&&(v->anchor>=m->size||!m->room_list[v->anchor]))center_view(v);
    int x=m->center_x,y=m->center_y,z=m->center_z;
    int pancake=HAS_BIT(m->flags,MAP_FLAG_PANCAKE);
    m->center_x=v->panX;m->center_y=-v->panY;m->center_z=-v->floor;
    DEL_BIT(m->flags,MAP_FLAG_PANCAKE);
    displaygrid_build(s,v->anchor?v->anchor:m->in_room,map_grid_x,map_grid_y,0);
    if(pancake)SET_BIT(m->flags,MAP_FLAG_PANCAKE);
    m->center_x=x;m->center_y=y;m->center_z=z;
}
static const char *vertical_symbol(long long d)
{
    if(d & MAP_DIR_U)return (d & MAP_DIR_D) ? "↕" : "↑";
    return (d & MAP_DIR_D) ? "↓" : "";
}
static void scaled_grid(struct view *v)
{
    int cw=v->cw,ch=v->ch;
    char row[BUFFER_SIZE];
    for(int j=0;j<v->rows;j++){
        for(int l=0;l<ch;l++){
            char *out=row;
            for(int i=0;i<v->cols;i++){
                if(out-row>BUFFER_SIZE-64)break;
                int id=v->cells[j*v->cols+i];
                if(!id){memset(out,32,cw);out+=cw;continue;}
                struct room_data *r=v->owner->map->room_list[id];
                long long d=r->exit_dirs;
                const char *color=id==v->hover?"255;255;255":id==v->here?"95;230;125":
                    (db_marker(v->owner,id)&2)&&!v->hideDanger?"255;72;88":id==v->goal?"255;210;77":v->goal&&v->path[id]?"40;225;252":place_color(v,id,1);
                const char *symbol=id==v->here?"@":id==v->goal?"*":id==v->hover?"#":
                    party_label(v->owner,id)?"P":
                    intel_map_layer(v->owner,id)==1?"M":intel_map_layer(v->owner,id)==2?"K":
                    intel_map_layer(v->owner,id)==3?"D":"o";
                const char *vertical=vertical_symbol(d);
                if(cw<=3 && *vertical)symbol=vertical;
                char cell[32];
                if(cw==1)snprintf(cell,sizeof cell,"%s",symbol);
                else if(cw==3)snprintf(cell,sizeof cell,"%c%s%c",d&MAP_DIR_W?'-':' ',symbol,d&MAP_DIR_E?'-':' ');
                else{
                    memset(cell,' ',cw);cell[cw]=0;
                    if(ch==2&&l==1){
                        cell[1]=cell[cw-2]='|';cell[cw/2]=symbol[0];
                    }else if(l==0||l==ch-1){
                        memset(cell+1,'-',cw-2);
                        cell[1]=cell[cw-2]='+';
                        if(d&(l?MAP_DIR_S:MAP_DIR_N))cell[cw/2]='|';
                    }else{
                        cell[1]=cell[cw-2]='|';
                        if(l==1){
                            cell[cw/2]=symbol[0];
                            if(d&MAP_DIR_W)cell[0]='-';
                            if(d&MAP_DIR_E)cell[cw-1]='-';
                        }else{
                            char label[8];if(id>99999)strcpy(label," ... ");else snprintf(label,sizeof label,"%05d",id);
                            memcpy(cell+2,label,5);
                        }
                    }
                }
                if(cw>=7 && l==(ch>1?1:0)){
                    if(d&MAP_DIR_U)cell[cw/2-1]='^';
                    if(d&MAP_DIR_D)cell[cw/2+1]='v';
                }
                out+=sprintf(out,"\033[%s38;2;%sm%s\033[0m",
                             cw<=3 && *vertical && id==v->here ? "7;" : "",color,cell);
            }
            *out=0;
            print_stdout(0,0,"\033[%d;%dH%s",v->y+j*ch+l,v->x,row);
        }
    }
}
static void draw_toolbar(struct view *v)
{
    if(!v->bar)return;
    char text[128];
    if(v->w>=35)snprintf(text,sizeof text,"[-][+][H][^][v][*][X] %3d%% F%+d%s",levels[v->zoom],v->floor,v->anchor?" *":"");
    else snprintf(text,sizeof text,"-+H^v*X %d%% %+d",levels[v->zoom],v->floor);
    print_stdout(0,0,"\033[%d;%dH\033[0;48;2;29;52;65;38;2;161;231;238m%-*.*s\033[0m",
                 v->y+v->h-3,v->x,v->w,v->w,text);
}
static void toolbar_action(struct view*v,int b)
{
    switch(b){
        case 0:zoom_view(v,v->zoom-1);break;
        case 1:zoom_view(v,v->zoom+1);break;
        case 2:center_view(v);break;
        case 3:move_floor(v,v->floor+1);break;
        case 4:move_floor(v,v->floor-1);break;
        case 5:
            if(v->goal||!v->pin){
                v->pin=v->goal?v->goal:v->here;
                tintin_printf2(v->owner,"Session pin [%d]. Click empty space then * to revisit.",v->pin);
            }else if(v->pin<v->size&&v->owner->map->room_list[v->pin]){
                center_view(v);v->anchor=v->pin;explore_view(v);
            }
            break;
        case 6:walk_cancel(v->owner,"toolbar");break;
    }
}
