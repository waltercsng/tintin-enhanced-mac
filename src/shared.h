#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
struct session;
void intel_line(struct session*,const char*,int);
void intel_tick(void);
int farm_origin(struct session*);
void farm_preview(struct session*,int);
const char *intel_map_label(struct session*,int);
int intel_map_layer(struct session*,int);
int intel_snapshot(struct session*,const char**,int);
void panel_intel_changed(struct session*);
void intel_close(struct session*);
void intel_command(struct session*,const char*);
const char *intel_value(struct session*,const char*);
const char *party_label(struct session*,int);
void party_redraw(struct session*);
int party_known(struct session*,int);
const char *party_self(struct session*,int*);
const char *party_member(struct session*,int,int*);
int party_command(struct session*,const char*,const char*);
FILE *db_input(struct session*,const char*);
int db_disputed(struct session*,int,int);
int db_marker(struct session*,int);
int db_places(struct session*,int,const char*,const char*,int);
void places_changed(struct session*);
int db_active(struct session*);
int panel_map_bounds(struct session*,int*,int*,int*,int*);
void db_open_map(struct session *, const char *, int);
void db_close_map(struct session *);
void db_mark(struct session *,int);
void db_tick(void);
int db_save(struct session *, const char *);
void db_command(struct session *,const char *);
char *room_dump(struct session *,int);
void room_apply(struct session *,int,const char *);
void db_message(struct session *,const char *);
void ui_free(struct session *);
void ui_invalidate(struct session *);
int ui_mouse(struct session *,int,int,int);
int ui_hover_enabled(struct session *);
void ui_tracking(void);
const char *door_word(struct session*,int,int,const char*);
int door_get(struct session*,int,int);
void door_save(struct session*,int,int,int,int);
void door_sent(struct session*,const char*,int);
void walk_line(struct session *, const char *);
void walk_command(struct session *, char *);
void walk_tick(void);
int saved_path_start(struct session *,char *);
int map_run_active(struct session *);
int map_run_stop(struct session *);
void walk_cancel(struct session *,const char *);
#ifdef __cplusplus
}
#endif
