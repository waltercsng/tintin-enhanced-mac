// GPL-3.0-or-later. Optional full_nuke panels, owned by the interpreter.
#include "tintin.h"
#include "shared.h"
#include <unistd.h>
#include <strings.h>

enum { MAIN, P_CHAT, P_MAP, HUD, CHARACTER, XP, MONEY, COMBAT, P_INTEL, ROOM, EXITS, GROUP, QUEUE, FEED, COUNT };
enum { LEFT=COUNT, RIGHT, NDIM };
static const char *names[COUNT]={"main","chat","map","hud","character","xp","money","combat","intel","room","exits","group","queue","feed"};
static const char *sources[COUNT]={NULL,NULL,NULL,"_line4","character_info","exp_info","money_info","combat_info",NULL,"room_info","exit_info","group_info","queue_block",NULL};
static const int defaults[NDIM]={[P_CHAT]=11,[P_MAP]=17,[HUD]=3,[CHARACTER]=5,[XP]=2,[MONEY]=2,[COMBAT]=3,[P_INTEL]=7,[ROOM]=3,[EXITS]=7,[GROUP]=16,[QUEUE]=3,[LEFT]=30,[RIGHT]=45};
static int dims[NDIM],loaded,saved_layout,revision,mouse_users,mouse_owned;

struct pane {
    int x,y,w,h,offset,unread,disabled;
    int cap,n,first,added,snapshot;
    int *heights,wrap;
    char **lines;
    char *cache;
};
struct panel_state {
    struct pane p[COUNT];
    int rows,cols,rev,dirty,layout,busy,locked,editing,borders_visible,max,drag,origin,start,last,moved;
    int badge[COUNT],main_thumb;
    unsigned long long clicked,next;
    char *combat_key;
};

static void preferences(int save)
{
    char file[4096],tmp[4120];
    const char *home=getenv("HOME");
    if (!loaded) { memcpy(dims,defaults,sizeof dims); loaded=1; }
    if (!home || snprintf(file,sizeof file,"%s/.tintin/panels-v1",home)>=(int)sizeof file) return;
    if (!save) {
        FILE *f=fopen(file,"r");
        if (!f) return;
        // Keep all original v1 slots in place. Intel height is an optional suffix.
        int a[NDIM],i;
        for (i=0;i<NDIM;i++) if (fscanf(f,"%d",&a[i])!=1 || a[i]<0 || a[i]>4096) break;
        if (i>=NDIM-1) {
            for (int j=0;j<NDIM;j++) if (j!=P_INTEL) dims[j]=a[j-(j>P_INTEL)];
            dims[P_INTEL]=i==NDIM?a[NDIM-1]:defaults[P_INTEL];
            saved_layout=1;
        }
        fclose(f);
        return;
    }
    snprintf(tmp,sizeof tmp,"%s.XXXXXX",file);
    int fd=mkstemp(tmp);
    if (fd<0) return;
    FILE *f=fdopen(fd,"w");
    if (!f) { close(fd); unlink(tmp); return; }
    for (int i=0;i<NDIM;i++) if (i!=P_INTEL) fprintf(f,"%d\n",dims[i]);
    fprintf(f,"%d\n",dims[P_INTEL]);
    if (fclose(f) || rename(tmp,file)) unlink(tmp);
    else saved_layout=1;
}

static struct listnode *variable(struct session *s,const char *key)
{
    return search_nest_node_ses(s,(char *)key);
}
static void append(struct pane *p,const char *text)
{
    if (!p->lines) p->lines=calloc(p->cap,sizeof(char *));
    if (!p->heights) p->heights=calloc(p->cap,sizeof(int));
    if (!p->heights || !p->lines) return;
    char *copy=strndup(text,8192);
    if (!copy) return;
    if (p->n==p->cap) {
        free(p->lines[p->first]);
        p->first=(p->first+1)%p->cap;
        p->n--;
    }
    p->heights[(p->first+p->n)%p->cap]=0;
    p->lines[(p->first+p->n)%p->cap]=copy;
    p->n++;
    if (p->offset) { p->added++; p->unread++; }
}
void panels_free(struct session *s)
{
    struct panel_state *u=s->panels;
    if (!u) return;
    walk_cancel(s,"panels disabled");
    s->panels=NULL;
    for (int i=0;i<COUNT;i++) {
        struct pane *p=&u->p[i];
        for (int j=0;p->lines && j<p->n;j++) free(p->lines[(p->first+j)%p->cap]);
        free(p->heights); free(p->lines); free(p->cache);
    }
    if (!u->locked) DEL_BIT(s->config_flags,CONFIG_FLAG_SCROLLLOCK);
    free(u->combat_key);
    free(u);
    if (--mouse_users==0 && mouse_owned) {
        DEL_BIT(gtd->flags,TINTIN_FLAG_MOUSETRACKING);
        print_stdout(0,0,"\033[?1000l\033[?1003l\033[?1002l\033[?1006l");
    }
}
void panels_focus(struct session *s)
{
    if (s->panels) { s->panels->layout=1; s->panels->drag=-1; }
}
int panels_hide_map(struct session *s)
{
    return !s->panels->p[P_MAP].h;
}
void panels_line(struct session *s)
{
    if (s->scroll->line>=0) {
        s->panels->p[MAIN].unread++;
        s->panels->dirty=1;
    }
}

static void rect(struct pane *p,int x,int y,int w,int h)
{
    p->x=x; p->y=y; p->w=w; p->h=h;
}
static void number(struct session *s,char *key,int n)
{
    set_nest_node_ses(s,key,"%d",n);
}
static void geometry(struct session *s)
{
    struct panel_state *u=s->panels;
    struct pane *p=u->p;
    int W=gtd->screen->cols,H=gtd->screen->rows;
    int l=0,r=0,t=0,b=0;
    int gap=u->editing;
    u->rows=H; u->cols=W; u->rev=revision; u->layout=0;
    for (int i=0;i<COUNT;i++) {
        rect(p+i,0,0,0,0);
        free(p[i].cache); p[i].cache=NULL;
    }
    if (H<6 || W<10) return;
    u->main_thumb=0;
    if (u->max>MAIN) {
        t=H-3;
        rect(p+u->max,1,1,W,t-gap);
    } else if (u->max<0 && W>=72 && H>=19) {
        l=URANGE(14,dims[LEFT],W-42);
        r=URANGE(16,dims[RIGHT],W-l-26);
        b=2; // One status line plus the dedicated prompt above command input.
        t=URANGE(3,dims[P_CHAT],H-b-7);
        int h=H-b-2;
        // Compute editable sizes first. Reclaim borders only in the view,
        // without changing the shared preferences or the drag coordinates.
        rect(p+P_CHAT,l+gap,1,W-l-r+2*(1-gap),t-gap);
        rect(p+HUD,1,H-b,W,1);
        int y=1;
        for (int i=CHARACTER;i<=EXITS;i++) {
            int avail=h-y+1-2*(EXITS-i);
            // Keep room and exit information reachable on shorter screens.
            if (i==P_INTEL) avail=UMAX(1,avail-URANGE(0,dims[ROOM]-1,2)-2);
            int n=i==EXITS?avail:URANGE(1,dims[i],avail);
            rect(p+i,1,y,l-1,n);
            y+=n+1;
        }
        int m=URANGE(4,dims[P_MAP],h-4);
        rect(p+P_MAP,W-r+2,1,r-1,m);
        int g=URANGE(1,dims[GROUP],h-m-3);
        rect(p+GROUP,W-r+2,m+2,r-1,g);
        rect(p+QUEUE,W-r+2,m+g+3,r-1,h-m-g-2);
        if (!gap) {
            for (int i=CHARACTER;i<=QUEUE;i++) p[i].h++;
            p[P_MAP].h++;
            l--; r--;
        }
    }
    rect(p+MAIN,l+1,t+1,W-l-r,H-b-t-1);
    if (b) p[MAIN].h-=gap;
    // Keep valid script widths while a pane is hidden or maximized.
    if (l) {
        number(s,"left_panel",p[CHARACTER].w+1); number(s,"left_rightside",p[CHARACTER].w);
        number(s,"right_panel",p[P_MAP].w+1); number(s,"top_rows",t); number(s,"bottom_rows",b);
        number(s,"map_left",p[P_MAP].x); number(s,"map_height",p[P_MAP].h);
        number(s,"bottom_left",l+1); number(s,"bottom_right",r+1);
    }
    int line=s->scroll->line;
    gtd->level->quiet++;
    command(s,do_split,"%d %d %d %d",t,b?b+gap:0,l,r);
    gtd->level->quiet--;
    if (p[P_MAP].h) {
        save_pos(s);
        for (int y=1;y<=p[P_MAP].h;y++) {
            goto_pos(s,y,p[P_MAP].x);
            print_stdout(0,0,"\033[0m%*s",p[P_MAP].w,"");
        }
        restore_pos(s);
    }
    if (s->map && p[P_MAP].h) {
        s->map->sav_top_row=1; s->map->sav_top_col=p[P_MAP].x;
        s->map->sav_bot_row=p[P_MAP].h; s->map->sav_bot_col=W;
        map_offset(s,NULL,NULL,NULL,NULL);
        SET_BIT(s->map->flags,MAP_FLAG_VTMAP);
        SET_BIT(s->flags,SES_FLAG_UPDATEVTMAP);
    }
    if (line>=0 && line<s->scroll->used) { s->scroll->line=line; show_buffer(s); }
    else buffer_end(s,"","","");
    u->dirty=1;
}

// GMCP can leave JSON escapes and TinTin-quoted semicolons in SGR.
// Decode only colour sequences, never general escapes or script expressions.
static void normalize_display(char *buf,int id)
{
    char *out=buf;
    for (char *q=buf;*q;) {
        if (id==QUEUE && q[0]=='\\' && q[1]=='n') {
            *out++='\n'; q+=2; continue;
        }
        if (id==P_CHAT && (*q=='\\' || *q==27)) {
            char *a=q;
            if (*a==27) a++;
            else {
                while (*a=='\\') a++;
                if (strncasecmp(a,"u001b",5)) { *out++=*q++; continue; }
                a+=5;
            }
            if (*a=='[') {
                char *end=++a;
                while (*end && end-a<128) {
                    if (*end=='\\' && end[1]==';') end++;
                    if (!strchr("0123456789;:",*end)) break;
                    end++;
                }
                if (*end=='m') {
                    *out++=27; *out++='[';
                    while (a<end) { if (*a!='\\') *out++=*a; a++; }
                    *out++='m'; q=end+1; continue;
                }
            }
        }
        *out++=*q++;
    }
    *out=0;
}

// Convert only TinTin colours. Never evaluate message content as commands.
static char *colour(struct session *s,char *text,int id)
{
    char *buf=malloc(STRING_SIZE);
    if (!buf) return NULL;
    char *shortened=strndup(text,8192);
    if (!shortened) { free(buf); return NULL; }
    normalize_display(shortened,id);
    substitute(s,shortened,buf,SUB_COL);
    free(shortened);
    // Match the channel before wrapping, ignoring colours around the verb.
    if (id==P_CHAT && (strcasestr(buf,"gossip") || strcasestr(buf,"tell"))) {
        char plain[STRING_SIZE];
        strip_vt102_codes(buf,plain);
        char *quote=strstr(plain,", '");
        if (quote) *quote=0;
        int white=(quote && quote-plain>=10 && !strcasecmp(quote-10," tells you")) ||
                  !strncasecmp(plain,"You tell ",9);
        if (quote) *quote=',';
        char *verb=strcasestr(plain," gossips,");
        if (!verb) verb=strcasestr(plain," gossip,");
        if (white || (verb && (!quote || quote>verb)))
            strcpy(buf,plain);
    }
    return buf;
}

static void rowout(struct session *s,int x,int y,const char *str)
{
    goto_pos(s,y,x);
    print_stdout(y,x,"%s",str);
}
static void rule(struct session *s,int x,int y,int w,int count)
{
    char *str;
    char label[48]="";
    if (count) snprintf(label,sizeof label," +%d new ",count);
    if (w<1 || y<1 || y>=gtd->screen->rows) return;
    int n=strlen(label);
    if (n>w) n=0;
    const char *style=s->panels->editing?"\033[0;36;44m":"\033[0m";
    if (asprintf(&str,"%s%.*s%*s\033[0m",style,n,label,w-n,"")<0) return;
    if (s->panels->editing) memset(str+strlen(style)+n,'-',w-n);
    rowout(s,x,y,str); free(str);
}

// Map default and ANSI green chat foregrounds to white. Treat extended
// colours as a unit so a component such as 32 cannot change the foreground.
#define CHAT_WHITE "\033[38;2;255;255;255m"
static int chat_white(const char *q,const char *end)
{
    int white=0;
    do {
        char *next;
        long code=strtol(q,&next,10);
        if (code==0 || code==39 || code==32 || code==92) white=1;
        else if ((code>=30 && code<=37) || (code>=90 && code<=97)) white=0;
        if (code==38 || code==48 || code==58) {
            if (code==38) white=0;
            if (*next==';') {
                long mode=strtol(next+1,&next,10);
                int count=mode==2?3:mode==5?1:0;
                while (count-- && *next==';') strtol(next+1,&next,10);
            }
        }
        while (next<end && *next!=';') next++;
        if (next==end) break;
        q=next+1;
    } while (q<=end);
    return white;
}

// Chat rows contain only validated SGR escapes. Restore the pane background
// after each style change, including resets before the trailing padding.
static void chat_row(FILE *out,const char *line,const char *bg)
{
    const char *esc;
    fputs(CHAT_WHITE,out);
    while ((esc=strchr(line,27))) {
        const char *end=strchr(esc,'m');
        if (!end) break;
        fwrite(line,1,end+1-line,out);
        if (chat_white(esc+2,end)) fputs(CHAT_WHITE,out);
        fputs(bg,out);
        line=end+1;
    }
    fputs(line,out);
}

void panel_intel_changed(struct session *s)
{
    if (!s->panels) return;
    s->panels->p[P_INTEL].offset=0;
    s->panels->dirty=1;
}

static void draw_pane(struct session *s,int id)
{
    struct pane *p=&s->panels->p[id];
    if (!p->h || !p->w) return;
    int history=p->cap>0;
    struct listnode *v=sources[id]?variable(s,sources[id]):NULL;
    int n=history?p->n:(v && v->root?v->root->used:!!v);
    const char *intel[32];
    if (id==P_INTEL) {
        n=intel_snapshot(s,intel,32);
        p->n=n;
    }
    int h=p->h;
    // Separate label text from game output without reserving a divider.
    int edge=!s->panels->editing && s->panels->max<0 &&
             (id==CHARACTER || id==MONEY || id==ROOM || id==EXITS || id==P_INTEL || id==COMBAT);
    int gutter=s->panels->editing || edge || id==HUD;
    int w=p->w-gutter;
    if (w<1) return;
    // Wrap logical lines into terminal cells. Keep only the visible rows.
    char **rows=calloc(h,sizeof *rows);
    if (!rows) return;
    int total=0,used=0;
    int begin=history?n-1:0,delta=history?-1:1;
    if (history && p->wrap!=w) {
        if (p->heights) memset(p->heights,0,p->cap*sizeof(int));
        p->wrap=w;
    }
    int skip=p->offset;
    int added=p->added;
    p->added=0;
    for (int i=begin;i>=0 && i<n;i+=delta) {
        // At the live edge show one combat snapshot. Older ones remain scrollable.
        if (id==COMBAT && !p->offset && p->snapshot && i<n-p->snapshot) break;
        int slot=history?(p->first+i)%p->cap:0;
        if (history && p->heights[slot] && skip>=p->heights[slot] && i<n-added) {
            skip-=p->heights[slot]; total+=p->heights[slot]; continue;
        }
        char *text=id==P_INTEL?(char *)intel[i]:history?p->lines[(p->first+i)%p->cap]:(v->root?v->root->list[i]->arg2:v->arg2);
        char compact[160];
        if (id==HUD && h==1 && w<114) {
            static const char *keys[]={"MSDP_HEALTH","MSDP_HEALTH_MAX","MSDP_MANA","MSDP_MANA_MAX","MSDP_MOVEMENT","MSDP_MOVEMENT_MAX"};
            const char *val[6];
            for (int j=0;j<6;j++) {
                struct listnode *item=variable(s,keys[j]);
                val[j]=item?item->arg2:"?";
            }
            snprintf(compact,sizeof compact,"HP %.8s/%.8s  Mana %.8s/%.8s  Move %.8s/%.8s",
                val[0],val[1],val[2],val[3],val[4],val[5]);
            text=compact;
        }
        char *buf=id==P_INTEL?strdup(text):colour(s,text,id);
        if (!buf) continue;
        char **parts=NULL;
        int k=0;
        char chunk[STRING_SIZE+128],*q=buf;
        do {
            int cells=0,len=0;
            while (*q && *q!='\n') {
                int bytes=1,width=1;
                if (*q==27) {
                    bytes=skip_vt102_codes(q);
                    if (bytes<=0) { q++; continue; }
                    if (!(q[1]=='[' && q[bytes-1]=='m' && strspn(q+2,"0123456789;:")==bytes-3) &&
                        !(id!=P_CHAT && bytes>6 && !strncmp(q,"\033]68;",5) && !memchr(q,'\n',bytes))) { q+=bytes; continue; }
                    width=0;
                } else if ((unsigned char)*q<32) { q++; continue; }
                else if (is_utf8_head(q)) {
                    bytes=get_utf8_width(q,&width,NULL);
                    if (bytes<=0) { q++; continue; }
                    if (width==1 && !strncmp(q+bytes,"\xef\xb8\x8f",3)) width=2;
                }
                if (width>w) { q+=bytes; continue; }
                if (cells+width>w) break;
                memcpy(chunk+len,q,bytes); len+=bytes; cells+=width; q+=bytes;
            }
            if (*q=='\n') q++;
            chunk[len]=0;
            char **next=realloc(parts,(k+1)*sizeof *parts);
            if (!next) break;
            parts=next;
            if (id==HUD) {
                // Include the reserved final column in the visual width.
                int pad=(p->w-cells)/2;
                if (asprintf(&parts[k],"%*s%s%*s",pad,"",chunk,w-cells-pad,"")<0) break;
            } else if (asprintf(&parts[k],"%s%*s",chunk,w-cells,"")<0) break;
            k++;
        } while (*q);
        free(buf);
        if (history) {
            p->heights[slot]=k;
            if (i>=n-added) { p->offset+=k; skip+=k; }
        }
        for (int j=0;j<k;j++) {
            int z=history?k-1-j:j;
            total++;
            if (skip>0) { skip--; free(parts[z]); }
            else if (used<h) rows[used++]=parts[z];
            else free(parts[z]);
        }
        free(parts);
        if (history && used==h && (i>0 || total>h)) { if (i>0 && total==h) total++; break; }
    }
    if (p->offset && used<h) {
        int old=p->offset;
        p->offset=UMAX(0,total-h);
        if (old==p->offset) p->offset=0;
        for (int i=0;i<used;i++) free(rows[i]);
        free(rows); draw_pane(s,id); return;
    }
    if (!p->offset) p->added=p->unread=0;
    int more=!p->disabled && (history?(p->offset || n>h || total>h):total>h);
    int thumb=(h-1)*p->offset/UMAX(1,UMAX(n,total)-h);
    thumb=URANGE(0,thumb,h-1);
    if (history) thumb=h-1-thumb;
    char *frame=NULL;
    size_t size=0;
    FILE *mem=open_memstream(&frame,&size);
    if (!mem) { for(int i=0;i<used;i++) free(rows[i]); free(rows); return; }
    for (int i=0;i<h;i++) {
        int idx=history?h-1-i:i;
        if (id==COMBAT && !p->offset) idx=used-1-i;
        char *bg=id==P_INTEL?"\033[48;2;22;53;59m":id==COMBAT?"\033[48;2;28;40;56m":id==GROUP?"\033[48;2;133;103;143m":id>=CHARACTER && id<=COMBAT?"\033[48;2;95;129;157m":"\033[48;2;55;59;65m";
        fprintf(mem,"\033[0m%s",bg);
        if (!s->panels->editing && p->unread && i==h-1 && h>1) {
            char badge[48];
            snprintf(badge,sizeof badge,"+%d new",p->unread);
            fprintf(mem,"%*.*s",w,w,badge);
        } else if (idx>=0 && idx<used) {
            // In locked mode a scroll marker may use padding, never a content cell.
            char *line=rows[idx];
            size_t len=strlen(line);
            if (!edge && !gutter && more && i==thumb && len && line[len-1]==' ') {
                line[len-1]=0;
                if (id==P_CHAT) chat_row(mem,line,bg);
                else fputs(line,mem);
                fprintf(mem,"\033[0;36m%s#",id==P_CHAT?bg:"");
            } else if (id==P_CHAT) chat_row(mem,line,bg);
            else fputs(line,mem);
        } else fprintf(mem,"%*s",w,"");
        if (edge || id==HUD) fputs(" \033[0m\n",mem);
        else if (!gutter) fputs("\033[0m\n",mem);
        else fprintf(mem,"\033[0;36m%c\033[0m\n",more?(i==thumb?'#':(s->panels->editing?'|':' ')):' ');
    }
    fclose(mem);
    for (int i=0;i<used;i++) free(rows[i]);
    free(rows);
    if (!p->cache || strcmp(frame,p->cache)) {
        free(p->cache); p->cache=frame;
        char *q=frame;
        for (int i=0;i<h;i++) {
            char *end=strchr(q,'\n');
            if (!end) break;
            *end=0; rowout(s,p->x,p->y+i,q); *end='\n'; q=end+1;
        }
    } else free(frame);
}

static void capture_combat(struct session *s)
{
    struct panel_state *u=s->panels;
    struct listnode *v=variable(s,"combat_info");
    if (!v || !v->root || !v->root->used) return;
    size_t size;
    char *key;
    FILE *f=open_memstream(&key,&size);
    if (!f) return;
    for (int i=0;i<v->root->used;i++) fprintf(f,"%s\n",v->root->list[i]->arg2);
    fclose(f);
    if (!u->combat_key || strcmp(u->combat_key,key)) {
        for (int i=0;i<v->root->used;i++) append(&u->p[COMBAT],v->root->list[i]->arg2);
        u->p[COMBAT].snapshot=v->root->used;
        free(u->combat_key); u->combat_key=key;
    } else free(key);
}

void panels_tick(struct session *s)
{
    struct panel_state *u=s->panels;
    if (!u || u->busy || s!=gtd->ses) return;
    if (u->cols!=gtd->screen->cols || u->rows!=gtd->screen->rows) {
        u->layout=1; u->drag=-1;
    }
    if (u->rev!=revision) u->layout=1;
    if (s->scroll->line<0 && (u->p[MAIN].unread || u->main_thumb)) {
        u->dirty=1; u->p[MAIN].unread=0;
    }
    if ((!u->dirty && !u->layout) || gtd->utime<u->next) return;
    u->next=gtd->utime+50000;
    u->busy=1;
    // Switching mode changes the split region and the mouse hit boxes.
    int full=u->layout || u->borders_visible!=u->editing;
    if (full) geometry(s);
    u->borders_visible=u->editing;
    const char *divider=u->editing?"\033[0;36m|\033[0m":"\033[0m ";
    u->dirty=0;
    struct pane *p=u->p;
    if (p[MAIN].h>0) {
        capture_combat(s);
        save_pos(s);
        if (full && u->editing && p[CHARACTER].h) {
            for (int y=1;y<p[HUD].y-1;y++) {
                rowout(s,p[MAIN].x-1,y,divider);
                rowout(s,p[MAIN].x+p[MAIN].w,y,divider);
            }
            for (int i=CHARACTER;i<EXITS;i++) if (i!=COMBAT)
                rule(s,1,p[i].y+p[i].h,p[i].w,0);
            rule(s,p[P_MAP].x,p[P_MAP].h+1,p[P_MAP].w,0);
            rule(s,p[GROUP].x,p[GROUP].y+p[GROUP].h,p[GROUP].w,0);
        }
        for (int i=P_CHAT;i<COUNT;i++) if (i!=P_MAP) draw_pane(s,i);
        if (!u->editing) {
            if (p[MAIN].unread && s->scroll->line>=0)
                rule(s,p[MAIN].x,p[MAIN].y+p[MAIN].h-1,p[MAIN].w,p[MAIN].unread);
        } else if (p[CHARACTER].h) {
            if (full || u->badge[COMBAT]!=p[COMBAT].unread)
                rule(s,1,p[COMBAT].y+p[COMBAT].h,p[COMBAT].w,p[COMBAT].unread);
            if (full || u->badge[P_CHAT]!=p[P_CHAT].unread)
                rule(s,p[P_CHAT].x,p[P_CHAT].h+1,p[P_CHAT].w,p[P_CHAT].unread);
            if (full || u->badge[MAIN]!=p[MAIN].unread)
                rule(s,1,p[HUD].y-1,u->cols,p[MAIN].unread);
            u->badge[COMBAT]=p[COMBAT].unread;
            u->badge[P_CHAT]=p[P_CHAT].unread;
            u->badge[MAIN]=p[MAIN].unread;
            int thumb=0;
            if (s->scroll->line>=0)
                thumb=p[MAIN].y+(int)((long long)(p[MAIN].h-1)*s->scroll->line/UMAX(1,s->scroll->used-1));
            if (full || thumb!=u->main_thumb) {
                int col=p[MAIN].x+p[MAIN].w;
                if (u->main_thumb) rowout(s,col,u->main_thumb,divider);
                if (thumb) rowout(s,col,thumb,"\033[0;36m#\033[0m");
                u->main_thumb=thumb;
            }
        } else if (u->max>MAIN) rule(s,1,p[MAIN].y-1,u->cols,p[u->max].unread);
        restore_pos(s);
    }
    u->busy=0;
}

static int target(struct panel_state *u,int y,int x)
{
    for (int i=0;i<COUNT;i++) {
        struct pane *p=&u->p[i];
        if (x>=p->x && x<p->x+p->w && y>=p->y && y<p->y+p->h) return i;
    }
    return -1;
}
static int border(struct panel_state *u,int y,int x)
{
    struct pane *p=u->p;
    if (!p[CHARACTER].h) return -1;
    if (y==p[HUD].y-1) return -1;
    if (y>=p[HUD].y) return -1;
    if (x==p[MAIN].x-1) return LEFT;
    if (x==p[MAIN].x+p[MAIN].w) return RIGHT;
    int i=target(u,y-1,x);
    if (i>=P_CHAT && i!=HUD && i!=QUEUE && i!=EXITS && y==p[i].y+p[i].h) return i;
    return -1;
}
static void scroll_panel(struct session *s,int i,int amount)
{
    struct panel_state *u=s->panels;
    if (i<0 || i==P_MAP || u->p[i].disabled) return;
    struct pane *p=&u->p[i];
    if (i==MAIN) {
        command(s,do_buffer,amount>0?"up %d":"down %d",abs(amount));
    } else {
        p->offset=UMAX(0,p->offset+(p->cap?amount:-amount));
        if (!p->offset) p->added=p->unread=0;
    }
    u->dirty=1;
}
int panels_mouse(struct session *s,int flags,int y,int x)
{
    struct panel_state *u=s->panels;
    int i=target(u,y,x);
    if (x<1 || y<1 || x>u->cols || y>u->rows || flags&(MOUSE_FLAG_ALT|MOUSE_FLAG_CTRL|MOUSE_FLAG_SHIFT)) {
        if (flags&MOUSE_FLAG_RELEASE) u->drag=-1;
        return 0;
    }
    if (u->busy) return 0;
    if(u->drag<0 && !(i==P_MAP && (flags&MOUSE_FLAG_WHEEL) && u->p[P_MAP].disabled)
       && ui_mouse(s,flags,y,x))return 1;
    if (flags&MOUSE_FLAG_WHEEL) {
        if (i<0 || i==P_MAP || u->p[i].disabled || flags&2) return 0;
        scroll_panel(s,i,(flags&1)?-3:3);
        return 1;
    }
    if (!u->editing) return 0;
    if (flags&(MOUSE_FLAG_MOTION|MOUSE_FLAG_RELEASE)) {
        int k=u->drag;
        if (k<0) return 0;
        int pos=k==LEFT||k==RIGHT?x:y;
        if (pos!=u->origin || u->moved) {
            int n=u->start+(pos-u->origin)*(k==RIGHT?-1:1);
            int min=k==LEFT?14:k==RIGHT?16:k==P_CHAT?3:k==P_MAP?4:1;
            int max=k==LEFT?u->cols-u->p[P_MAP].w-27:k==RIGHT?u->cols-u->p[MAIN].x-25:
                k==P_CHAT?u->rows-9:
                k==P_MAP?u->p[HUD].y-6:k==GROUP?u->p[HUD].y-u->p[P_MAP].h-5:
                u->p[HUD].y-1-u->p[k].y-2*(EXITS-k);
            if (k==P_INTEL) max-=URANGE(0,dims[ROOM]-1,2)+2;
            dims[k]=URANGE(min,n,UMAX(min,max));
            u->moved=1; u->layout=1;
        }
        if (flags&MOUSE_FLAG_RELEASE) {
            if (u->moved) { preferences(1); revision++; u->clicked=0; }
            u->drag=-1; u->next=0;
        }
        return 1;
    }
    if (flags & (MOUSE_FLAG_BUTTON_A|MOUSE_FLAG_BUTTON_B|MOUSE_FLAG_EXTRA)) return 0;
    int k=border(u,y,x);
    if (k<0) { u->drag=-1; u->clicked=0; return 0; }
    if (u->clicked && u->last==k && gtd->utime-u->clicked<450000) {
        dims[k]=defaults[k]; revision++; preferences(1);
        u->layout=1; u->clicked=0; u->drag=-1; return 1;
    }
    u->last=u->drag=k; u->clicked=gtd->utime; u->moved=0;
    u->origin=(k==LEFT||k==RIGHT)?x:y;
    u->start=k==LEFT?u->p[MAIN].x-1:k==RIGHT?u->p[P_MAP].w+1:u->p[k].h+(k==P_CHAT);
    return 1;
}

static int panel_id(char *name)
{
    for (int i=0;i<COUNT;i++) if (!strcasecmp(name,names[i])) return i;
    return -1;
}
DO_COMMAND(do_panel)
{
    struct panel_state *u=ses->panels;
    arg=get_arg_in_braces(ses,arg,arg1,GET_ONE);
    arg=get_arg_in_braces(ses,arg,arg2,GET_ONE);
    get_arg_in_braces(ses,arg,arg3,GET_ALL);
    if (u && u->busy) return ses;
    int startup=!strcasecmp(arg1,"startup");
    if (startup) {
        if (!loaded) preferences(0);
        if (u) {
            number(ses,"_tt_panels",1);
            u->layout=1;
            return ses;
        }
        if (!saved_layout) return ses;
    }
    if (startup || !strcasecmp(arg1,"on")) {
        if (u) { u->editing=1; u->dirty=1; u->next=0; return ses; }
        if (!u) {
            if (!loaded) preferences(0);
            ses->panels=u=calloc(1,sizeof *u);
            if (!u) return ses;
            u->busy=1;
            u->editing=!startup && (strcmp(arg2,"empty") || !gts->panels || gts->panels->editing);
            u->max=u->drag=-1;
            u->locked=HAS_BIT(ses->config_flags,CONFIG_FLAG_SCROLLLOCK)!=0;
            SET_BIT(ses->config_flags,CONFIG_FLAG_SCROLLLOCK);
            if (!mouse_users++) {
                mouse_owned=!HAS_BIT(gtd->flags,TINTIN_FLAG_MOUSETRACKING);
                if (mouse_owned) command(ses,do_configure,"{MOUSE} {ON}");
            }
            u->p[P_CHAT].cap=5000; u->p[COMBAT].cap=10000; u->p[FEED].cap=2000;
            struct listnode *v=variable(ses,"chat[log]");
            if (!*arg2 && v && v->root) for (int i=0;i<v->root->used;i++) append(&u->p[P_CHAT],v->root->list[i]->arg2);
            number(ses,"_tt_panels",1); u->busy=0;
        }
        u->layout=1; u->next=0; panels_tick(ses);
    } else if (!strcasecmp(arg1,"off")) {
        if (u) {
            // End any live drag without discarding scroll state or panel content.
            if (u->drag>=0 && u->moved) { preferences(1); revision++; }
            u->drag=-1; u->clicked=0; u->editing=0; u->dirty=1; u->next=0;
        }
    } else if (!strcasecmp(arg1,"disable")) {
        if (u) {
            panels_free(ses);
            number(ses,"_tt_panels",0);
            if (search_index_list(ses->list[LIST_ALIAS],"layout_init",NULL)>=0) script_driver(ses,LIST_COMMAND,"layout_init");
            else command(ses,do_unsplit,"");
        }
    } else if (!u) {
        tintin_printf2(ses,"Panels off. Use #panel on in full_nuke.");
    } else if (!strcasecmp(arg1,"chat")) {
        struct listnode *v=variable(ses,"gmcp[comm][msg]");
        if (v) append(&u->p[P_CHAT],v->arg2);
        u->dirty=1;
    } else if (!strcasecmp(arg1,"combat")) {
        capture_combat(ses); u->dirty=1;
    } else if (!strcasecmp(arg1,"refresh")) {
        u->dirty=1;
    } else if (!strcasecmp(arg1,"layout")) {
        u->layout=1;
    } else if (!strcasecmp(arg1,"reset")) {
        memcpy(dims,defaults,sizeof dims); revision++; preferences(1);
        u->max=-1; u->layout=1;
    } else if (!strcasecmp(arg1,"restore")) {
        u->max=-1; u->layout=1;
    } else {
        int i=panel_id(arg2);
        if (!strcasecmp(arg1,"max") && i>=0) {
            u->max=u->max==i?-1:i; u->layout=1;
        } else if (!strcasecmp(arg1,"append") && i>=0 && u->p[i].cap) {
            append(&u->p[i],arg3); u->dirty=1;
        } else if (!strcasecmp(arg1,"scroll") && i>=0) {
            u->p[i].disabled=!strcasecmp(arg3,"off"); u->dirty=1;
        } else if (!strcasecmp(arg1,"end") && i>=0) {
            if (i==MAIN) buffer_end(ses,"","","");
            u->p[i].added=u->p[i].offset=u->p[i].unread=0; u->dirty=1;
        } else if (!strcasecmp(arg1,"info")) {
            for (int j=0;j<COUNT;j++) if (j==i || !*arg2) {
                struct pane *p=&u->p[j];
                tintin_printf2(ses,"PANEL %s x=%d y=%d w=%d h=%d offset=%d new=%d count=%d cap=%d wheel=%d editing=%d",names[j],p->x,p->y,p->w,p->h,j==MAIN?ses->scroll->line:p->offset,p->unread,p->n,p->cap,!p->disabled,u->editing);
            }
        } else tintin_printf2(ses,"#panel on|off|disable|info|reset|restore|max NAME|scroll NAME on/off|end NAME|append NAME {text}");
    }
    return ses;
}

int panel_map_bounds(struct session *s,int *x,int *y,int *w,int *h)
{
    if(!s->panels)return 0;
    struct pane *p=s->panels->p+P_MAP;
    if(p->w<6||p->h<4)return 0;
    *x=p->x;*y=p->y;*w=p->w;*h=p->h;
    return 1;
}
