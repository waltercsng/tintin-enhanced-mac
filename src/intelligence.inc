// GPL-3.0-or-later. Native NukeFire passive observer. Included by shared.cpp.
// Session pointers and TinTin variables are accessed only by the main loop.
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <sstream>
#include <cctype>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <sys/wait.h>
namespace nf {
using i64=long long;
static i64 now(){return chrono::duration_cast<chrono::milliseconds>(chrono::system_clock::now().time_since_epoch()).count();}
static string trim(string s){
 auto i=s.find_first_not_of(" \r\n\t");
 return i==string::npos?"":s.substr(i,s.find_last_not_of(" \r\n\t")-i+1);
}
static string lower(string s){for(char &c:s)c=tolower((unsigned char)c);return s;}
static string clean(string s){
 for(char &c:s)if((unsigned char)c<32||c==127)c=' ';
 return trim(s.substr(0,400));
}
static string mobname(string s){
 s=lower(clean(s));
 for(auto a:{"a ","an ","the "})if(s.rfind(a,0)==0)return trim(s.substr(strlen(a)));
 return s;
}
struct Possession{string slot,name;int qty;};
struct Event{
 vector<Possession> snapshot;
 string profession;
 int remorts=-1;
 i64 client=0,at=0;
 string path,actor,zone,name,kind,item,looter,query;
 int room=0,level=0;
 bool participant=false,respawnPoll=false;
};
#include "gear.inc"
#include "catalog.inc"
#include "respawn.inc"
static const char schema[]=R"SQL(
BEGIN IMMEDIATE;
CREATE TABLE IF NOT EXISTS mobs(id INTEGER PRIMARY KEY,name TEXT COLLATE NOCASE NOT NULL,zone TEXT COLLATE NOCASE NOT NULL,level INTEGER,last_seen INTEGER,last_room INTEGER,last_kill INTEGER,kill_room INTEGER,UNIQUE(name,zone));
CREATE TABLE IF NOT EXISTS locations(mob INTEGER REFERENCES mobs,room INTEGER,first_seen INTEGER,last_seen INTEGER,visits INTEGER DEFAULT 0,PRIMARY KEY(mob,room));
CREATE INDEX IF NOT EXISTS by_room ON locations(room);
CREATE TABLE IF NOT EXISTS sightings(mob INTEGER REFERENCES mobs,room INTEGER,actor TEXT,kind TEXT,at INTEGER);
CREATE INDEX IF NOT EXISTS sight_age ON sightings(at);
CREATE TABLE IF NOT EXISTS daily(day INTEGER,mob INTEGER,room INTEGER,kind TEXT,n INTEGER,PRIMARY KEY(day,mob,room,kind));
CREATE TABLE IF NOT EXISTS kills(id INTEGER PRIMARY KEY,mob INTEGER REFERENCES mobs,room INTEGER,at INTEGER);
CREATE INDEX IF NOT EXISTS by_death ON kills(mob,room,at);
CREATE TABLE IF NOT EXISTS witnesses(death INTEGER REFERENCES kills,actor TEXT COLLATE NOCASE,kind TEXT,at INTEGER,participant INTEGER,PRIMARY KEY(death,actor,kind));
CREATE TABLE IF NOT EXISTS items(id INTEGER PRIMARY KEY,name TEXT COLLATE NOCASE UNIQUE);
CREATE TABLE IF NOT EXISTS loot(id INTEGER PRIMARY KEY,mob INTEGER REFERENCES mobs,item INTEGER REFERENCES items,room INTEGER,at INTEGER,looter TEXT COLLATE NOCASE,death INTEGER REFERENCES kills,confidence TEXT);
CREATE INDEX IF NOT EXISTS by_loot ON loot(mob,room,at);
CREATE INDEX IF NOT EXISTS by_item ON loot(item);
CREATE INDEX IF NOT EXISTS by_link ON loot(death);
CREATE TABLE IF NOT EXISTS loot_seen(drop_id INTEGER REFERENCES loot,actor TEXT COLLATE NOCASE,source TEXT,PRIMARY KEY(drop_id,actor));
CREATE TABLE IF NOT EXISTS housekeeping(id INTEGER PRIMARY KEY,day INTEGER);
CREATE TABLE IF NOT EXISTS catalog(v INTEGER PRIMARY KEY,name TEXT COLLATE NOCASE,raw TEXT,active INTEGER);
CREATE INDEX IF NOT EXISTS catalog_names ON catalog(name,active);
CREATE VIEW IF NOT EXISTS catalog_matches AS
 SELECT i.id,i.name,count(c.v) matches,CASE WHEN count(c.v)=1 THEN min(c.v) END v
 FROM items i LEFT JOIN catalog c ON c.name=i.name AND c.active GROUP BY i.id;
CREATE TABLE IF NOT EXISTS attributes(v INTEGER,field TEXT,value);
CREATE INDEX IF NOT EXISTS attr_item ON attributes(v);
CREATE INDEX IF NOT EXISTS attr_search ON attributes(field,value,v);
CREATE TABLE IF NOT EXISTS catalog_sync(id INTEGER PRIMARY KEY,success INTEGER,attempt INTEGER,modified TEXT,state TEXT,changed INTEGER,retired INTEGER);
INSERT OR IGNORE INTO catalog_sync VALUES(1,0,0,'','pending',0,0);
CREATE TABLE IF NOT EXISTS possessions(actor TEXT COLLATE NOCASE,kind TEXT,slot TEXT,name TEXT COLLATE NOCASE,qty INTEGER,at INTEGER);
CREATE INDEX IF NOT EXISTS possession_actor ON possessions(actor,kind);
CREATE TABLE IF NOT EXISTS wishes(actor TEXT COLLATE NOCASE,target TEXT COLLATE NOCASE,PRIMARY KEY(actor,target));
CREATE TABLE IF NOT EXISTS gear_weights(scope TEXT PRIMARY KEY,fs REAL,dr REAL,hp REAL,hr REAL,avg REAL);
CREATE TABLE IF NOT EXISTS gear_alerts(actor TEXT COLLATE NOCASE,filter TEXT,value TEXT,PRIMARY KEY(actor,filter));
CREATE INDEX IF NOT EXISTS respawn_sights ON sightings(mob,room,at) WHERE kind IN ('here','combat');
CREATE INDEX IF NOT EXISTS respawn_recent ON kills(at);
CREATE INDEX IF NOT EXISTS respawn_zone ON mobs(zone);
CREATE TABLE IF NOT EXISTS respawn_watch(actor TEXT COLLATE NOCASE,target TEXT COLLATE NOCASE,PRIMARY KEY(actor,target));
CREATE TABLE IF NOT EXISTS respawn_sent(actor TEXT COLLATE NOCASE,mob INTEGER,room INTEGER,killed INTEGER,seen INTEGER,at INTEGER,PRIMARY KEY(actor,mob,room,killed,seen));
CREATE VIEW IF NOT EXISTS respawn_evidence AS
 SELECT k.mob,k.room,k.at killed,s.at seen FROM kills k JOIN sightings s ON s.rowid=(
 SELECT x.rowid FROM sightings x WHERE x.mob=k.mob AND x.room=k.room AND x.kind IN ('here','combat')
 AND x.at>k.at AND x.at<=k.at+21600000 ORDER BY x.at LIMIT 1)
 WHERE k.room>0 AND s.at>=k.at+10000 AND NOT EXISTS(
 SELECT 1 FROM kills n WHERE n.mob=k.mob AND n.room=k.room AND n.at BETWEEN k.at AND s.at AND n.id<>k.id);
CREATE TABLE IF NOT EXISTS farm_runs(id INTEGER PRIMARY KEY,actor TEXT COLLATE NOCASE,start INTEGER,finish INTEGER,label TEXT);
CREATE UNIQUE INDEX IF NOT EXISTS farm_open ON farm_runs(actor) WHERE finish IS NULL;
CREATE INDEX IF NOT EXISTS farm_time ON farm_runs(actor,start);
CREATE INDEX IF NOT EXISTS farm_players ON witnesses(actor,death) WHERE participant=1;
CREATE TABLE IF NOT EXISTS farm_watch(actor TEXT COLLATE NOCASE,kind TEXT,target TEXT COLLATE NOCASE,threshold INTEGER,added INTEGER,sent INTEGER,PRIMARY KEY(actor,kind,target));
PRAGMA user_version=1;
COMMIT;
)SQL";
struct Database{
 sqlite3 *db=nullptr;
 i64 maintained=-1;
 ~Database(){if(db)sqlite3_close(db);}
 void exec(const char *q){if(sqlite3_exec(db,q,nullptr,nullptr,nullptr))throw runtime_error(sqlite3_errmsg(db));}
 template<class... Args> i64 run(const char *q,Args... args){
  SQL st(db,q);int i=0; (st.bind(++i,args),...);
  return st.step()?st.num():0;
 }
 void open(const string &path){
  if(sqlite3_open_v2(path.c_str(),&db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE,nullptr)!=SQLITE_OK)throw runtime_error("cannot open intelligence.sqlite3");
  chmod(path.c_str(),0600);sqlite3_busy_timeout(db,10000);
  if(run("PRAGMA user_version")>1)throw runtime_error("newer intelligence schema");
  exec("PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; PRAGMA cache_size=-2048;");
  exec(schema);
 }
 void rollup(i64 at){
  i64 day=at/86400000;
  if(maintained==day)return;
  if(run("SELECT day FROM housekeeping WHERE id=1")<day){
   const auto cutoff=(day-90)*86400000;
   run("INSERT INTO daily SELECT at/86400000,mob,room,kind,count(*) FROM sightings WHERE at<? GROUP BY 1,2,3,4 ON CONFLICT DO UPDATE SET n=n+excluded.n",cutoff);
   run("DELETE FROM sightings WHERE at<?",cutoff);
   run("DELETE FROM respawn_sent WHERE at<?",at-2*respawn::day);
   run("INSERT OR REPLACE INTO housekeeping VALUES(1,?)",day);
  }
 }
 void observe(const Event &e){
  if(e.kind=="gear"||e.kind=="inventory"){
   run("DELETE FROM possessions WHERE actor=? AND kind=?",e.actor,e.kind);
   SQL q(db,"INSERT INTO possessions VALUES(?,?,?,?,?,?)");
   for(auto &p:e.snapshot){
    q.bind(1,e.actor);q.bind(2,e.kind);q.bind(3,p.slot);q.bind(4,p.name);
    q.bind(5,p.qty);q.bind(6,e.at);q.step();
   }
   return;
  }
  run("INSERT OR IGNORE INTO mobs(name,zone) VALUES(?,?)",e.name,e.zone);
  auto m=run("SELECT id FROM mobs WHERE name=? AND zone=?",e.name,e.zone);
  if(e.kind=="scan"||e.kind=="ledger"){
   run("INSERT INTO sightings VALUES(?,?,?,?,?)",m,0,e.actor,e.kind,e.at);return;
  }
  if(e.kind=="loot"){drop(m,e);return;}
  run("UPDATE mobs SET last_seen=?,last_room=?,level=coalesce(nullif(?,0),level) WHERE id=? AND coalesce(last_seen,0)<=?",e.at,e.room,e.level,m,e.at);
  run("INSERT INTO locations VALUES(?,?,?,?,1) ON CONFLICT(mob,room) DO UPDATE SET last_seen=max(last_seen,excluded.last_seen),first_seen=min(first_seen,excluded.first_seen),visits=visits+1",m,e.room,e.at,e.at);
  if(e.kind!="death"&&e.kind!="resolved"){
   run("INSERT INTO sightings VALUES(?,?,?,?,?)",m,e.room,e.actor,e.kind,e.at);return;
  }
  // Pair alternate signals and other observers, never two same-kind reports from one actor.
  i64 k=run("SELECT id FROM kills k WHERE mob=? AND room=? AND at BETWEEN ? AND ? AND NOT EXISTS (SELECT 1 FROM witnesses WHERE death=k.id AND actor=? AND kind=?) ORDER BY at,id LIMIT 1",m,e.room,e.at-1800,e.at+1800,e.actor,e.kind);
  if(!k){
   run("INSERT INTO kills(mob,room,at) VALUES(?,?,?)",m,e.room,e.at);
   k=sqlite3_last_insert_rowid(db);
   // Late, out-of-order kill reports can make an earlier match ambiguous.
   run("UPDATE loot SET death=NULL,confidence='ambiguous' WHERE mob=? AND room=? AND death IS NOT NULL AND at BETWEEN ? AND ?",m,e.room,e.at+1,e.at+5000);
   run("UPDATE mobs SET last_kill=?,kill_room=? WHERE id=? AND coalesce(last_kill,0)<=?",e.at,e.room,m,e.at);
  }
  run("INSERT INTO witnesses VALUES(?,?,?,?,?)",k,e.actor,e.kind,e.at,int(e.participant));
  // A different client may commit an early loot line first.
  run("UPDATE loot SET death=?,confidence='linked' WHERE mob=? AND room=? AND death IS NULL AND confidence='unmatched' AND at BETWEEN ? AND ?",k,m,e.room,e.at,e.at+5000);
 }
 void drop(i64 m,const Event &e){
  run("INSERT OR IGNORE INTO items(name) VALUES(?)",e.item);
  auto item=run("SELECT id FROM items WHERE name=?",e.item);
  auto id=run("SELECT id FROM loot l WHERE mob=? AND room=? AND item=? AND looter=? AND at BETWEEN ? AND ? AND NOT EXISTS(SELECT 1 FROM loot_seen WHERE drop_id=l.id AND actor=?) ORDER BY at,id LIMIT 1",m,e.room,item,e.looter,e.at-1800,e.at+1800,e.actor);
  if(!id){
   auto k=run("SELECT CASE WHEN count(*)=1 THEN max(id) WHEN count(*)=0 THEN 0 ELSE -1 END FROM kills WHERE mob=? AND room=? AND at BETWEEN ? AND ?",m,e.room,e.at-5000,e.at);
   run("INSERT INTO loot(mob,item,room,at,looter,death,confidence) VALUES(?,?,?,?,?,nullif(?,0),?)",m,item,e.room,e.at,e.looter,max(0LL,k),string(k<0?"ambiguous":k?"linked":"unmatched"));
   id=sqlite3_last_insert_rowid(db);
  }
  run("INSERT INTO loot_seen VALUES(?,?,?)",id,e.actor,string(lower(e.actor)==lower(e.looter)?"personal":"group"));
 }
 string backup(const string &path){
  string dest=path+"."+to_string(now())+"."+to_string(getpid())+".backup";
  sqlite3 *raw=nullptr;
  int rc=sqlite3_open(dest.c_str(),&raw);
  unique_ptr<sqlite3,decltype(&sqlite3_close)> out(raw,sqlite3_close);
  if(rc)throw runtime_error("backup open failed");
  chmod(dest.c_str(),0600);
  auto b=sqlite3_backup_init(raw,"main",db,"main");
  if(!b)throw runtime_error("backup init failed");
  rc=sqlite3_backup_step(b,-1);
  int done=sqlite3_backup_finish(b);
  if(rc!=SQLITE_DONE||done)throw runtime_error("backup incomplete");
  SQL check(raw,"PRAGMA quick_check");
  if(!check.step()||check.str()!="ok")throw runtime_error("backup check failed");
  return "Verified backup "+dest;
 }
 vector<string> query(const Event &e){
  auto pos=e.query.find(' ');
  string op=lower(e.query.substr(0,pos)),term=pos==string::npos?"":trim(e.query.substr(pos+1));
  if(op=="catalog")return catalog_query(db,e,term);
  if(op=="timer"||op=="timers"||op=="ready"||op=="soon"||op=="history"||
     op=="track"||op=="untrack"||op=="watch"||op=="unwatch"||op=="reset"||op=="resets")
   return respawn::timers(db,e,op,term);
  if(op=="backup")return {backup(e.path)};
  if(op=="check"){SQL q(db,"PRAGMA integrity_check");q.step();return {"Integrity "+q.str()};}
  if(op=="status"||op=="stats"||op.empty()){
   return {"Intel SQLite v1 | mobs "+to_string(run("SELECT count(*) FROM mobs"))+" | kills "+to_string(run("SELECT count(*) FROM kills"))+" | items "+to_string(run("SELECT count(*) FROM items"))+" | drops "+to_string(run("SELECT count(*) FROM loot"))+" | unresolved "+to_string(run("SELECT count(*) FROM loot WHERE death IS NULL"))};
  }
  string sql;
  if(op=="find"||op=="where"||op=="zone"||op=="room"||op=="here"||op=="recent"||op=="info"){
   sql="SELECT m.name,m.zone,coalesce(l.room,'?'),coalesce(datetime(l.last_seen/1000,'unixepoch','localtime'),'indirect'),coalesce(m.level,'?'),coalesce(m.kill_room,'-'),coalesce(datetime(m.last_kill/1000,'unixepoch','localtime'),'-') FROM mobs m LEFT JOIN locations l ON m.id=l.mob WHERE ";
   if(op=="room"||op=="here"){if(op=="here")term=to_string(e.room);sql+="l.room=?";}
   else if(op=="zone")sql+="instr(lower(zone),lower(?))";
   else sql+="instr(lower(name),lower(?))";
   sql+=" ORDER BY l.last_seen DESC";
  }else if(op=="item"||op=="drops"){
   sql="SELECT i.name,m.name,m.zone,l.room,count(*),sum(l.death IS NOT NULL),datetime(max(l.at)/1000,'unixepoch','localtime') FROM loot l JOIN mobs m ON m.id=l.mob JOIN items i ON i.id=l.item WHERE instr(lower("+string(op=="item"?"i":"m")+".name),lower(?)) GROUP BY l.item,l.mob,l.room ORDER BY max(l.at) DESC";
  }else if(op=="kills"){
   sql="SELECT m.name,m.zone,k.room,count(distinct k.id),count(distinct case when w.participant then k.id end),datetime(max(k.at)/1000,'unixepoch','localtime') FROM kills k JOIN mobs m ON k.mob=m.id LEFT JOIN witnesses w ON k.id=w.death AND w.actor=? WHERE instr(lower(m.name),lower(?)) GROUP BY m.id,k.room ORDER BY max(k.at) DESC";
  }else if(op=="rate"){
   sql=R"SQL(WITH totals AS (
    SELECT k.mob,count(*) AS n,sum(EXISTS(SELECT 1 FROM loot WHERE death=k.id)) AS seen
    FROM kills k JOIN mobs m ON m.id=k.mob WHERE instr(lower(m.name),lower(?)) GROUP BY k.mob)
    SELECT m.name,m.zone,i.name,count(DISTINCT l.death),t.n,t.n-t.seen,
     printf('%.1f%%',100.0*count(DISTINCT l.death)/t.n),
     CASE WHEN t.n<30 OR t.seen*2<t.n THEN 'low' ELSE 'partial' END
    FROM totals t JOIN mobs m ON m.id=t.mob JOIN loot l ON l.mob=t.mob AND l.death IS NOT NULL
    JOIN items i ON i.id=l.item GROUP BY t.mob,l.item ORDER BY count(DISTINCT l.death) DESC)SQL";
  }else return {"mob farm|efficiency|rare|timer|ready|soon|history|track|untrack|reset|map|status|check|backup|recent|here|find|where|zone|room|kills|drops|rate|item TEXT"};
  SQL q(db,(sql+" LIMIT 21").c_str());
  if(op=="kills"){q.bind(1,e.actor);q.bind(2,term);}else q.bind(1,term);
  vector<string> rows;
  if(op=="rate")rows.push_back("Mob | Zone | Item | Kills with item | All kills | No visible loot | Observed % | Evidence");
  else if(op=="kills")rows.push_back("Mob | Zone | Room | Kills | My confirmed participation | Last kill");
  else if(op=="item"||op=="drops")rows.push_back("Item | Mob | Zone | Loot room | Drops | Linked | Last loot");
  else rows.push_back("Mob | Zone | Seen room | Last seen | Level | Last kill room | Last killed");
  while(q.step()){
   if(rows.size()>20){rows.push_back("More results. Narrow the search.");break;}
   string row;
   for(int j=0;j<sqlite3_column_count(q.s);j++)row+=(j?" | ":"")+q.str(j);
   rows.push_back(row);
  }
  if(rows.size()==1)rows.push_back("No matching observations.");
  return rows;
 }
};
#include "farm.inc"
#include "analytics.inc"
struct Result {
 i64 client;
 string title;
 vector<string> rows;
 enum Mode { Message, Pin, Drop, Live, Overlay, Farm, Tour } mode;
 int stops=0;
 unordered_map<int,string> markers{};
 int layer=0;
 farm::Plan plan{};
};
// Resolve local evidence on the database thread. Only a bounded snapshot
// crosses to the renderer. Never change mapper rooms, notes, costs or paths.
static Result map_result(Database &db,const Event &e,bool item,string term){
 Result out{e.client,"",{},Result::Overlay};
 string key=lower(term);
 if(key=="off"||key=="clear"){
  out.rows={"Intel map cleared"};
  return out;
 }
 bool kills=!item&&key.rfind("kills ",0)==0;
 if(kills)term=trim(term.substr(6));
 if(term.empty()||key=="help"||(!item&&key=="kills")){
  out.mode=Result::Message;
  out.rows={"mob map <name> | mob map kills <name> | item map <name or item vnum> | mob map off"};
  return out;
 }
 bool numeric=item&&(term=="-1"||term.find_first_not_of("0123456789")==string::npos);
 out.title=string(item?"Drops":kills?"Kills":"Seen")+" / "+clean(term);
 if(numeric){
  SQL q(db.db,"SELECT name,(SELECT count(*) FROM catalog b WHERE b.active AND b.name=a.name) FROM catalog a WHERE v=? AND active");
  q.bind(1,term);
  if(!q.step()){out.rows={"Unknown item vnum. Check item status"};return out;}
  if(q.num(1)!=1){out.rows={"Ambiguous item name. Use item map with its name for combined observations"};return out;}
  term=q.str();
 }
 string source;
 if(item)source=string("SELECT l.room,l.at,1 n,l.death IS NOT NULL linked,i.name||' / '||m.name label "
    "FROM loot l JOIN mobs m ON m.id=l.mob JOIN items i ON i.id=l.item WHERE ")+
    (numeric?"i.name=?":"instr(lower(i.name),lower(?))");
 else if(kills)source="SELECT k.room,k.at,1 n,0 linked,m.name label FROM kills k JOIN mobs m ON m.id=k.mob WHERE instr(lower(m.name),lower(?))";
 else source="SELECT l.room,l.last_seen at,l.visits n,0 linked,m.name label FROM locations l JOIN mobs m ON m.id=l.mob WHERE instr(lower(m.name),lower(?))";
 // SQLite's single max() aggregate selects the label from a latest row.
 string sql="WITH evidence AS ("+source+") SELECT room,sum(n),sum(linked),label,max(at),"
   "datetime(max(at)/1000,'unixepoch','localtime') FROM evidence WHERE room BETWEEN 1 AND 999999999 "
   "GROUP BY room ORDER BY max(at) DESC,room LIMIT 257";
 SQL q(db.db,sql.c_str());q.bind(1,term);
 out.layer=item?3:kills?2:1;
 string kind=item?"Drops":kills?"Kills":"Seen";
 while(q.step()){
  if(out.markers.size()==256)break;
  string detail=kind+" "+q.str(1)+(item?" ("+q.str(2)+" linked)":"")+" "+clean(q.str(3));
  out.markers.emplace(int(q.num()),detail);
  if(out.rows.size()<15)out.rows.push_back("["+q.str()+"] "+detail+" | "+q.str(5));
 }
 auto n=out.markers.size();
 if(!n){out.rows={"No observed rooms. Intel map cleared"};out.layer=0;}
 else{
  if(n>15)out.rows.push_back("Showing latest 15 rooms. Narrow the search for more detail");
  string color=item?"gold":kills?"orange":"teal";
  out.rows.insert(out.rows.begin(),kind+" / "+color+" / "+to_string(n)+(n==256?" room limit":" observed rooms"));
 }
 return out;
}

struct Worker{
 mutex lock;
 condition_variable wake;
 deque<Event> jobs;
 deque<Result> output;
 bool stopping=false;
 thread worker;
 Worker():worker([this]{loop();}){}
 ~Worker(){
  {lock_guard<mutex> g(lock);stopping=true;}
  wake.notify_one();worker.join();
 }
 bool submit(Event e){
  lock_guard<mutex> g(lock);
  if(jobs.size()>=8192)return false;
  jobs.push_back(std::move(e));wake.notify_one();return true;
 }
 void reply(Result result){
  lock_guard<mutex> g(lock);
  if(output.size()>=1024)output.pop_front();
  output.push_back(std::move(result));
 }
 void reply(i64 id,const string &s){reply({id,"",{s},Result::Message});}
 // The display lookup runs after commit. A display error must never replay a kill.
 void latest(Database &db,const Event &e){
  vector<string> rows={clean(e.item),clean(e.name)+" | room "+to_string(e.room)};
  try{
   SQL q(db.db,"SELECT v,json_extract(raw,'$.affects.FIGHTSPEED'),json_extract(raw,'$.affects_str') FROM catalog WHERE active AND name=? LIMIT 2");
   q.bind(1,e.item);
   if(!q.step())rows.push_back("No catalogue match");
   else{
    string item="Item "+q.str()+" | FS "+(q.str(1).empty()?"-":q.str(1)),stats=clean(q.str(2));
    if(q.step())rows.push_back("Ambiguous item name");
    else{rows.push_back(item);if(!stats.empty())rows.push_back(stats);}
   }
  }catch(const exception &){rows.push_back("Stats unavailable");}
  reply({e.client,"Intel / Latest drop",std::move(rows),Result::Drop});
 }
 void loop(){
  map<string,unique_ptr<Database>> connections;
  while(true){
   vector<Event> batch;
   {
    unique_lock<mutex> g(lock);
    wake.wait(g,[&]{return stopping||!jobs.empty();});
    if(jobs.empty())return;
    do{batch.push_back(std::move(jobs.front()));jobs.pop_front();}
    while(batch.size()<100&&!jobs.empty()&&jobs.front().path==batch[0].path&&jobs.front().kind!="command"&&batch[0].kind!="command");
   }
   auto &e=batch[0];auto &p=connections[e.path];
   for(int retry=0;;retry++)try{
    if(!p){
     auto fresh=make_unique<Database>();fresh->open(e.path);
     if(sqlite3_create_function(fresh->db,"farm_units",1,SQLITE_UTF8|SQLITE_DETERMINISTIC,nullptr,farm::units,nullptr,nullptr)!=SQLITE_OK)
      throw runtime_error("Cannot initialize farming reports");
     p=std::move(fresh);
    }
    if(e.kind=="command"){
     if(e.query=="init"||e.query=="daily"){
      if(!getenv("TT_CATALOG_OFFLINE")&&p->run("SELECT success<=? AND attempt<=? FROM catalog_sync",now()/1000-86400,now()/1000-3600))
       launch_catalog(e.path,false);
     }else if(e.respawnPoll){
      for(auto &row:respawn::timers(p->db,e,"notify",""))reply(e.client,row);
      for(auto &row:farm::notifications(*p,e))reply(e.client,row);
     }else if(lower(e.query)=="live")reply({e.client,"",{},Result::Live});
     else if(e.query=="map"||e.query.rfind("map ",0)==0)
      reply(map_result(*p,e,false,trim(e.query.substr(3))));
     else if(e.query=="catalog map"||e.query.rfind("catalog map ",0)==0)
      reply(map_result(*p,e,true,trim(e.query.substr(11))));
     else if(e.query=="farm"||e.query.rfind("farm ",0)==0||e.query=="efficiency"||e.query.rfind("efficiency ",0)==0||
             e.query=="rare"||e.query.rfind("rare ",0)==0){
      string term=e.query,op=word(term);
      auto rows=op=="farm"?farm::sessions(*p,e,term):op=="rare"?farm::watch(*p,e,"rare",term):farm::efficiency(*p,e,term);
      reply({e.client,clean("Mob / "+e.query),std::move(rows),Result::Pin});
     }
     else if(e.query.rfind("catalog ",0)==0){
      string term=trim(e.query.substr(8));string op=word(term);
      Result result{e.client,clean("Item / "+e.query.substr(8)),{},Result::Pin};
      string rest=term,sub=word(rest);
      if(op=="farm"&&sub=="route"){
       if(!rest.empty()&&(rest.size()!=1||rest[0]<'1'||rest[0]>'6'))result.rows={"Use item farm route [1-6]"};
       else{result.mode=Result::Tour;result.stops=rest.empty()?4:atoi(rest.c_str());}
      }else if(op=="farm"&&(sub=="start"||sub=="stop"||sub=="status"||sub=="sessions"||sub=="daily"||sub=="leaders"))
       result.rows=farm::sessions(*p,e,term);
      else if(op=="dry")result.rows=farm::watch(*p,e,"dry",term);
      else if(op=="wish"&&sub=="history")result.rows=farm::completion(*p,e);
      else if(op=="streak"||(op=="farm"&&(sub=="zones"||sub=="eta"))){
       p->exec("BEGIN");
       result.rows=farm::streak(*p,e,op=="streak"?term:rest,op=="farm");
       p->exec("COMMIT");
      }else if(op=="farm"||op=="zone"||op=="rate"){
       p->exec("BEGIN");
       if(op=="farm"){
        result.mode=Result::Farm;
        result.rows=farm::collect(*p,e,term,result.plan);
       }else result.rows=farm::rates(*p,e,term,op=="zone",result.plan);
       p->exec("COMMIT");
      }else result.rows=p->query(e);
      reply(std::move(result));
     }else{
      auto rows=p->query(e);
      string title=e.query.rfind("catalog ",0)==0?"Item / "+e.query.substr(8):"Mob / "+e.query;
      reply({e.client,clean(title),std::move(rows),Result::Pin});
     }
    }else{
     p->exec("BEGIN IMMEDIATE");
     p->rollup(e.at);
     for(auto &v:batch)p->observe(v);
     p->exec("COMMIT");p->maintained=e.at/86400000;
     // Check every committed drop, including earlier items in one display burst.
     for(auto &v:batch)if(v.kind=="loot"){
      try{
       string alert=loot_alert(p->db,v);
       if(!alert.empty())reply(v.client,alert);
      }catch(const exception &){reply(v.client,"Loot alert unavailable");}
     }
     // Coalesce burst loot per session. Keep all observations in the database.
     set<i64> seen;
     for(auto i=batch.rbegin();i!=batch.rend();++i)
      if(i->kind=="loot" && seen.insert(i->client).second)latest(*p,*i);
    }
    break;
   }catch(const exception &x){
    if(p)sqlite3_exec(p->db,"ROLLBACK",nullptr,nullptr,nullptr);
    if(retry<2&&e.query!="backup"){this_thread::sleep_for(chrono::milliseconds(80));continue;}
    for(auto &v:batch)reply(v.client,string("Intel operation failed: ")+x.what());
    break;
   }
  }
 }
};
static Worker &worker(){static Worker w;return w;}
struct Client{
 Event capture;
 i64 id=0,xp=0,last=0;
 string path,opponent,ledger,previous;
 vector<string> pinned,live;
 vector<int> farmRooms;
 unordered_map<int,string> markers;
 string legend;
 int layer=0;
 Clock::time_point poll=Clock::now()+chrono::seconds(3);
 Clock::time_point due=Clock::now()+chrono::minutes(30);
 i64 pending=0;
 int room=0;
 bool overflow=false;
};
static map<session*,Client> clients;
static i64 serial=0;
static int number(string s){
 if(s.empty()||s.size()>9||s.find_first_not_of("0123456789")!=string::npos)return 0;
 return atoi(s.c_str());
}
static Event context(session *s,Client &c){
 Event e;e.client=c.id;e.at=now();e.path=c.path;
 e.actor=clean(intel_value(s,"gmcp[char][status][name]"));
 if(e.actor.empty())e.actor=clean(intel_value(s,"MSDP_CHARACTER_NAME"));
 if(e.actor.empty())e.actor=clean(intel_value(s,"char_name"));
 if(e.actor.empty())e.actor=db_actor(s);
 e.room=number(intel_value(s,"gmcp[room][info][num]"));
 if(e.room)e.zone=clean(intel_value(s,"gmcp[room][info][area]"));
 if(!e.room)e.room=number(intel_value(s,"MSDP_ROOM_VNUM"));
 if(e.zone.empty())e.zone=clean(intel_value(s,"MSDP_AREA_NAME"));
 if(e.zone.empty())e.zone=clean(intel_value(s,"gmcp[room][info][zone]"));
 if(c.room!=e.room){c.room=e.room;c.opponent.clear();c.xp=c.pending=0;c.ledger.clear();}
 return e;
}
static void enqueue(Client &c,Event e){
 if(e.kind!="command"){
  e.name=mobname(e.name);
  if(!e.room||e.zone.empty()||e.name.empty()||e.name=="you"||e.name==lower(e.actor))return;
 }
 if(!worker().submit(std::move(e)))c.overflow=true;
}
static void opponent(session *s,Client &c,Event &e){
 string name=mobname(intel_value(s,"gmcp[char][vitals][opponent][name]"));
 int level=number(intel_value(s,"gmcp[char][vitals][opponent][level]"));
 if(name.empty()){
  name=mobname(intel_value(s,"MSDP_OPPONENT_NAME"));
  level=number(intel_value(s,"MSDP_OPPONENT_LEVEL"));
 }
 if(name.empty()||name=="none"){
  name=mobname(intel_value(s,"gmcp[group][enemies][1][name]"));level=0;
 }
 if(name.empty()||name=="none"){c.previous.clear();return;}
 if(!e.room||e.zone.empty())return;
 if(name==c.previous&&c.opponent.empty())return;
 c.previous=name;
 if(c.opponent==name&&e.at-c.last<30000)return;
 c.last=e.at;c.opponent=name;
 auto v=e;v.name=name;v.kind="combat";v.level=level;enqueue(c,v);
}
static bool loot(const string &line,Event &e){
 if(line.rfind("[AUTOLOOT] ",0)!=0)return false;
 auto a=line.find(' ',11);
 if(a==string::npos)return false;
 e.looter=line.substr(11,a-11);
 if(e.looter=="You")e.looter=e.actor;
 auto b=line.find(' ',a+1);
 if(b==string::npos)return false;
 string verb=line.substr(a+1,b-a-1);
 if(verb!="retrieve"&&verb!="retrieves"&&verb!="snatches"&&verb!="snatch")return false;
 for(auto tag:{" from the corpse of "," from the remains of "}){
  auto i=line.rfind(tag);
  if(i==string::npos||i<=b+1)continue;
  e.item=clean(line.substr(b+1,i-b-1));
  e.name=trim(line.substr(i+strlen(tag)));
  if(!e.name.empty()&&e.name.back()=='.')e.name.pop_back();
  for(auto suffix:{" with practiced speed"," (it's material)"," (it's a key)"," (inscribed:"}){
   auto j=e.name.rfind(suffix);if(j!=string::npos)e.name.resize(j);
  }
  e.kind="loot";return !e.item.empty()&&!e.looter.empty();
 }
 return false;
}
static string death(const string &line){
 static const pair<string,string> patterns[]={
 #include "deaths.inc"
 };
 for(auto &p:patterns)if(line.size()>p.first.size()+p.second.size()&&line.compare(0,p.first.size(),p.first)==0&&
   line.compare(line.size()-p.second.size(),p.second.size(),p.second)==0)
   return line.substr(p.first.size(),line.size()-p.first.size()-p.second.size());
 return "";
}
#include "capture.inc"
static void set_gear_context(session *s,Event &e){
 e.profession=clean(intel_value(s,"MSDP_CLASS"));
 auto r=clean(intel_value(s,"MSDP_CLASS_REMORTS"));
 if(integer_arg(r))e.remorts=number(r);
}
static void receive(session *s,Client &c,const string &line){
 if(line.empty()||line.size()>1500)return;
 if(line.rfind("[AUTOLOOT] ",0)==0){
  auto e=context(s,c);
  if(loot(line,e)){
   set_gear_context(s,e);
   // Only a fresh kill confirmation can promote an otherwise unlinked corpse.
   if(e.at-c.pending<1500){
    Event k=e;k.kind="resolved";k.participant=true;enqueue(c,k);
    c.pending=0;
   }
   enqueue(c,e);
  }
  return;
 }
 if(line.rfind("You receive ",0)==0&&line.find("experience points.")!=string::npos){
  context(s,c);c.xp=now();return;
 }
 if(line=="[Action queue cleared: kill resolved]"){
  auto e=context(s,c);
  // Use the live opponent only. A subsequent named death is authoritative.
  opponent(s,c,e);e.name=c.opponent;e.kind="resolved";e.participant=true;
  if(!e.name.empty()&&e.at-c.last<=30000){enqueue(c,e);c.pending=0;}
  else c.pending=e.at;
  c.opponent.clear();return;
 }
 if(line.front()=='['&&line.find("You see: ")!=string::npos){
  istringstream in(line);string dir,dist,you,see;in>>dir>>dist>>you>>see;
  if(you!="You"||see!="see:"||dist.empty()||dist.front()!='[')return;
  auto e=context(s,c);string name;
  while(getline(in,name,',')){
   name=trim(name);auto pos=name.find("x ");
   if(pos!=string::npos&&number(name.substr(0,pos)))name=name.substr(pos+2);
   e.kind=(dir=="[HERE]"||dist=="[HERE]")?"here":"scan";e.name=name;enqueue(c,e);
  }
  return;
 }
 if(line=="Mobcount - Creatures Here"||line=="Mobcount - Area Ledger"){
  c.ledger=line=="Mobcount - Creatures Here"?"here":"ledger";return;
 }
 if(!c.ledger.empty()){
  if(line.front()=='<')c.ledger.clear();
  else if(isdigit((unsigned char)line[0])){
   auto e=context(s,c); istringstream in(line);string seq,code,name;
   if(c.ledger=="ledger")in>>seq;
   in>>code;getline(in,name);name=trim(name);
   if(name.size()>6&&name.substr(name.size()-6)==" kills")name.resize(name.size()-6);
   auto pos=name.rfind(' ');
   if(number(code)&&pos!=string::npos&&name.find_first_not_of("0123456789",pos+1)==string::npos){
    e.kind=c.ledger;e.name=name.substr(0,pos);enqueue(c,e);
   }
   return;
  }else if(line.rfind("Zone:",0)!=0)c.ledger.clear();
 }
 auto at=line.find(" is here, fighting YOU!");
 if(at!=string::npos&&at<120&&line.front()!='['){
  auto e=context(s,c);e.name=line.substr(0,at);e.kind="here";enqueue(c,e);return;
 }
 auto name=death(line);
 if(name.empty())return;
 auto e=context(s,c);e.name=name;e.kind="death";
 e.participant=e.at-c.xp<2500||e.at-c.pending<1500||mobname(name)==c.opponent;c.pending=0;
 c.xp=0;c.opponent.clear();enqueue(c,e);
}
} // namespace nf
void intel_line(session *s,const char *raw,int prompt){
 auto it=nf::clients.find(s);
 if(it!=nf::clients.end()){
  auto line=nf::trim(raw);
  nf::capture(s,it->second,line,prompt);
  nf::receive(s,it->second,line);
 }
}
void intel_command(session *s,const char *arg){
 using namespace nf;
 string cmd=trim(arg);
 if(cmd=="init"){
  string dir=intel_value(s,"db");
  if(dir.empty()){db_message(s,"Intel: missing database directory.");return;}
  string path=dir+"/nukefire/intelligence.sqlite3";
  auto &c=clients[s];if(c.path==path)return;
  c=Client{};c.id=++serial;c.path=path;
 }
 auto it=clients.find(s);
 if(it==clients.end()){db_message(s,"Load the NukeFire intel module first.");return;}
 auto &c=it->second;Event e=context(s,c);
 if(cmd=="sight"||cmd.rfind("sight ",0)==0){
  e.name=cmd.size()>6?cmd.substr(6):c.opponent;
  if(e.name.empty()||!e.room||e.zone.empty()){db_message(s,"Need a name, room and area.");return;}
  e.kind="manual";
 }else{e.kind="command";e.query=cmd;set_gear_context(s,e);}
 enqueue(c,e);
}
// Main thread only. Zero requests the active legend for the idle footer.
const char *intel_map_label(session *s,int room){
 auto it=nf::clients.find(s);
 if(it==nf::clients.end()||!it->second.layer)return nullptr;
 auto &c=it->second;
 if(!room)return c.legend.c_str();
 auto m=c.markers.find(room);
 return m==c.markers.end()?nullptr:m->second.c_str();
}
int intel_map_layer(session *s,int room){
 auto it=nf::clients.find(s);
 if(it==nf::clients.end()||!it->second.layer)return 0;
 return it->second.markers.count(room)?it->second.layer:0;
}
// Borrow immutable strings only during a main-loop draw.
int intel_snapshot(session *s,const char **dest,int capacity){
 static const vector<string> idle={"Intel / Live","Waiting for loot","item find help","mob here"};
 auto it=nf::clients.find(s);
 const auto *view=&idle;
 if(it!=nf::clients.end()){
  auto &c=it->second;
  if(!c.pinned.empty())view=&c.pinned;
  else if(!c.live.empty())view=&c.live;
 }
 int n=min(capacity,(int)view->size());
 for(int i=0;i<n;i++)dest[i]=(*view)[i].c_str();
 return n;
}
void intel_close(session *s){nf::clients.erase(s);}
void intel_tick(){
 using namespace nf;
 if(clients.empty())return;
 static auto next=Clock::now();
 auto t=Clock::now();if(t<next)return;next=t+chrono::milliseconds(150);
 deque<Result> lines;
 {auto &w=worker();lock_guard<mutex> g(w.lock);lines.swap(w.output);}
 for(auto &entry:clients){
  auto &c=entry.second;auto e=context(entry.first,c);
  opponent(entry.first,c,e);
  if(t>=c.poll){
   c.poll=t+chrono::seconds(15);
   Event poll=e;poll.kind="command";poll.respawnPoll=true;enqueue(c,poll);
  }
  if(t>=c.due){
   c.due=t+chrono::minutes(30);
   e.kind="command";e.query="daily";enqueue(c,e);
  }
  if(c.overflow){lines.push_back({c.id,"",{"Intel queue full: event dropped."},Result::Message});c.overflow=false;}
 }
 for(auto &result:lines)for(auto &it:clients)if(it.second.id==result.client){
  auto &c=it.second;
  session *s=it.first;
  if(result.mode==Result::Tour)result.rows=farm::tour(s,c.farmRooms,result.stops);
  if(result.mode==Result::Farm){
   int rank=result.plan.preview;
   if(rank){
    if(rank>(int)c.farmRooms.size())db_message(s,"Choose a listed rank from item farm first");
    else farm_preview(s,c.farmRooms[rank-1]);
    break;
   }
   farm::rank(s,result.plan,c.farmRooms,result.rows);
  }
  if(result.plan.overlay){
   result.mode=Result::Overlay;
   for(auto &candidate:result.plan.choices)
    result.markers.emplace(candidate.room,clean(candidate.text));
   result.layer=result.markers.empty()?0:3;
  }
  if(result.mode==Result::Overlay){
   c.markers=std::move(result.markers);
   c.layer=result.layer;
   c.legend=result.title;
   party_redraw(s); // Request only a redraw, preserving hover and preview.
   if(!c.layer)result.title="Intel map";
  }
  if(result.mode==Result::Live){
   c.pinned.clear();panel_intel_changed(s);
   db_message(s,"Intel panel live");
  }else{
   if(result.mode!=Result::Message){
    bool drop=result.mode==Result::Drop;
    auto &view=drop?c.live:c.pinned;
    view={result.title};
    for(auto &row:result.rows)view.push_back(clean(row));
    if(view.size()>30){view.resize(30);view.push_back("More rows in main window");}
    if(!drop)view.push_back("mob live to resume");
    if(!drop||c.pinned.empty())panel_intel_changed(s);
   }
   if(result.mode!=Result::Drop)for(auto &row:result.rows)db_message(s,row.c_str());
  }
  break;
 }
}
