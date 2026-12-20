#include <cstring>
#include <algorithm>
// GPL-3.0-or-later. One connection and one optimistic baseline per map.
#include "shared.h"
#include <sqlite3.h>
#include <map>
#include <array>
#include <set>
#include <unordered_map>
#include <vector>
#include <string>
#include <memory>
#include <chrono>
#include <stdexcept>
#include <fstream>
#include <filesystem>
#include <ctime>
#include <unistd.h>
#include <sys/stat.h>
using namespace std;
namespace fs=std::filesystem;
using Clock=chrono::steady_clock;
struct SQL {
 sqlite3_stmt *s=nullptr;
 sqlite3 *db;
 SQL(sqlite3 *d,const char *q):db(d){
  if(sqlite3_prepare_v2(db,q,-1,&s,nullptr)!=SQLITE_OK) throw runtime_error(sqlite3_errmsg(db));
 }
 ~SQL(){sqlite3_finalize(s);}
 void bind(int i,const string &v){if(sqlite3_bind_text(s,i,v.data(),v.size(),SQLITE_TRANSIENT)) throw runtime_error("bind");}
 void bind(int i,long long n){if(sqlite3_bind_int64(s,i,n))throw runtime_error("bind");}
 bool step(){int r=sqlite3_step(s);if(r==SQLITE_ROW)return true;if(r!=SQLITE_DONE)throw runtime_error(sqlite3_errmsg(db));sqlite3_reset(s);return false;}
 long long num(int i=0){return sqlite3_column_int64(s,i);}
 string str(int i=0){auto p=sqlite3_column_text(s,i);return p?(const char*)p:"";}
};
using Fields=vector<string>;
using Records=map<string,Fields>;
static Records parse(const string &data){
 Records r;
 for(size_t p=0;p<data.size();){
  size_t e=data.find('\n',p);
  if(e==string::npos||e-p>30000)throw runtime_error("invalid map line");
  Fields f;
  int level=0;
  size_t start=p;
  for(size_t i=p+2;i<e;i++){
   if(data[i]=='{' && !level++)start=i+1;
   if(data[i]=='}' && !--level)f.push_back(data.substr(start,i-start));
  }
  bool room=data[p]=='R';
  if(level||f.size()!=(room?12:9))throw runtime_error("unbalanced map fields");
  string key=room?"":"E"+f[1];
  if(!r.emplace(key,f).second)throw runtime_error("duplicate exit");
  p=e+1;
 }
 return r;
}
static string pack(const Records &r){
 string out;
 for(auto &v:r){out+=v.first.empty()?"R ":"E ";for(auto &x:v.second)out+="{"+x+"}";out+='\n';}
 return out;
}
extern "C" int db_position(session *);
#include "party.inc"
struct Store {
 Party party;
 unordered_map<int,array<int,6>> doors;
 map<pair<int,int>,string> doorWords;
 long long doorVersion=-1;
 void refreshDoors(){
  auto version=scalar("PRAGMA data_version");
  if(version==doorVersion)return;
  decltype(doors) next;
  SQL q(db,"SELECT room,dir,state FROM doors WHERE dir BETWEEN 0 AND 5 AND state BETWEEN 1 AND 4");
  while(q.step())next[q.num(0)][q.num(1)]=q.num(2);
  SQL words(db,"SELECT room,dir,keyword FROM door_words");
  doorWords.clear();
  while(words.step())doorWords[{words.num(0),words.num(1)}]=words.str(2);
  if(doors!=next){doors.swap(next);party_redraw(s);}
  doorVersion=version;
 }
 session *s;
 sqlite3 *db=nullptr;
 string file,dir,who;
 int size;
 long long rev=0;
 unordered_map<int,string> base;
 set<int> dirty,overlay,deferred;
 set<pair<int,int>> disputed;
 long long conflictVersion=-1;
 void refreshConflicts(){
  long long version=scalar("SELECT IFNULL(MAX(n),0) FROM conflicts")+scalar("SELECT count(*) FROM reviewed");
  if(version==conflictVersion)return;
  disputed.clear();
  SQL q(db,"SELECT id,local,remote FROM conflicts WHERE n NOT IN (SELECT n FROM reviewed)");
  while(q.step()){
   auto l=parse(q.str(1)),r=parse(q.str(2));
   for(auto &e:r)if(!e.first.empty()&&(!l.count(e.first)||l[e.first][0]!=e.second[0]))
      disputed.emplace(q.num(),stoi(e.second[0]));
  }
  conflictVersion=version;ui_invalidate(s);
 }
 // A reserved !VNUM key distinguishes danger flags from named bookmarks.
 long long placesVersion=-1;
 unordered_map<int,int> markers;
 void refreshPlaces(){
  auto version=scalar("PRAGMA data_version");
  if(version==placesVersion)return;
  unordered_map<int,int> next;
  SQL q(db,"SELECT name,id FROM places");
  while(q.step())next[q.num(1)]|=q.str()[0]=='!'?2:1;
  if(next!=markers){markers.swap(next);places_changed(s);}
  placesVersion=version;
 }
 bool temporary=false;
 Clock::time_point poll{},maintenance{};
 bool failed=false;
 ~Store(){if(db)sqlite3_close(db);}
 void run(const char*q){if(sqlite3_exec(db,q,nullptr,nullptr,nullptr))throw runtime_error(sqlite3_errmsg(db));}
 long long scalar(const char*q){SQL a(db,q);return a.step()?a.num():0;}
 string dump(int id){
  unique_ptr<char,decltype(&free)> p(room_dump(s,id),free);
  if(!p)throw runtime_error("snapshot failed");
  return p.get();
 }
 void start(const string &path,int count){
  file=path;size=count;dir=fs::path(path).parent_path().string()+"/";
  string name=dir+"mapper.sqlite3";
  if(sqlite3_open(name.c_str(),&db))throw runtime_error("cannot open mapper.sqlite3");
  chmod(name.c_str(),0600);
  sqlite3_busy_timeout(db,3000);
  run("PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL; BEGIN IMMEDIATE;");
  run("CREATE TABLE IF NOT EXISTS places(name TEXT PRIMARY KEY COLLATE NOCASE,id INTEGER NOT NULL);"
      "CREATE TABLE IF NOT EXISTS reviewed(n INTEGER PRIMARY KEY,stamp DEFAULT CURRENT_TIMESTAMP);CREATE TABLE IF NOT EXISTS rooms(id INTEGER PRIMARY KEY,data TEXT NOT NULL,rev INTEGER);"
      "CREATE INDEX IF NOT EXISTS changed ON rooms(rev);"
      "CREATE TABLE IF NOT EXISTS meta(header TEXT,capacity INTEGER);"
      "CREATE TABLE IF NOT EXISTS history(rev INTEGER PRIMARY KEY,id INTEGER,actor TEXT,old TEXT,new TEXT,stamp DEFAULT CURRENT_TIMESTAMP);"
      "CREATE TABLE IF NOT EXISTS conflicts(n INTEGER PRIMARY KEY,id INTEGER,actor TEXT,base TEXT,local TEXT,remote TEXT,stamp DEFAULT CURRENT_TIMESTAMP);");
  SQL meta(db,"SELECT capacity FROM meta");
  bool first=!meta.step();
  if(!first&&meta.num()!=count)throw runtime_error("legacy map capacity changed");
  if(first){
   ifstream in(file);string head,line;
   while(getline(in,line)&&line.rfind("R ",0)!=0)head+=line+"\n";
   if(!in||head.empty())throw runtime_error("invalid seed");
   SQL h(db,"INSERT INTO meta VALUES(?,?)");h.bind(1,head);h.bind(2,count);h.step();
   SQL put(db,"INSERT INTO rooms VALUES(?,?,0)");
   for(int i=1;i<count;i++){
    auto data=dump(i);if(data.empty())continue;
    parse(data);
    put.bind(1,i);put.bind(2,data);put.step();base[i]=std::move(data);
   }
   if(base.empty())throw runtime_error("empty seed");
   size_t nr=0,ne=0,actual=0;
   for(auto &entry:base)actual+=std::count(entry.second.begin(),entry.second.end(),'\n')-1;
   do{nr+=line.rfind("R ",0)==0;ne+=line.rfind("E ",0)==0;}while(getline(in,line));
   if(nr!=base.size()||ne!=actual)throw runtime_error("seed counts changed or exits invalid; retry from a stable map");
   run("CREATE TABLE seed AS SELECT id,data FROM rooms");
  }else{
   SQL rows(db,"SELECT id,data FROM rooms");
   while(rows.step()){
    int id=rows.num();if(id<1||id>=size)throw runtime_error("invalid vnum");
    base[id]=rows.str(1);
   }
   for(int i=1;i<count;i++){
    auto it=base.find(i);auto data=dump(i);
    if(it==base.end() && data.empty())continue;
    if(data!=base[i])room_apply(s,i,base[i].c_str());
   }
  }
  rev=scalar("SELECT IFNULL(MAX(rev),0) FROM history");
  if(!scalar("SELECT count(*) FROM sqlite_master WHERE name='links'")){
   run("CREATE TABLE links(src INTEGER,dst INTEGER); CREATE INDEX srcidx ON links(src); CREATE INDEX dstidx ON links(dst)");
   SQL put(db,"INSERT INTO links VALUES(?,?)");
   for(auto &v:base)for(auto &rec:parse(v.second))if(!rec.first.empty()){
    put.bind(1,v.first);put.bind(2,stoi(rec.second[0]));put.step();
   }
  }
  run("CREATE TABLE IF NOT EXISTS door_words(room INTEGER,dir INTEGER,keyword TEXT,PRIMARY KEY(room,dir))");
  run("CREATE TABLE IF NOT EXISTS doors(room INTEGER,dir INTEGER,state INTEGER,PRIMARY KEY(room,dir))");
  run("COMMIT");refreshDoors();refreshPlaces();sqlite3_busy_timeout(db,30);
 }
 string merge(int id,const string &before,const string &local,const string &remote,bool deleted){
  if(local==remote||local==before)return remote;
  if(before==remote&&!deleted)return local;
  auto b=parse(before),l=parse(local),r=parse(remote);
  bool conflict=false;
  if(deleted||l.empty()||r.empty())conflict=true;
  else{
   set<string> keys;
   for(auto &p:b)keys.insert(p.first);
   for(auto &p:l)keys.insert(p.first);
   for(auto &k:keys){
    auto &x=b[k],&y=l[k];auto it=r.find(k);
    Fields z=it==r.end()?Fields():it->second;
    if(x==y||y==z)continue;
    if(x==z){if(y.empty())r.erase(k);else r[k]=y;continue;}
    if(y.empty()||z.empty()||(!k.empty()&&y[0]!=z[0])){conflict=true;continue;}
    for(size_t j=0;j<y.size();j++){
     string old=x.empty()?"":x[j];
     if(y[j]==old||y[j]==z[j])continue;
     if(z[j]==old)r[k][j]=y[j];else conflict=true;
    }
   }
  }
  if(conflict){
   SQL q(db,"INSERT INTO conflicts(id,actor,base,local,remote) VALUES(?,?,?,?,?)");
   q.bind(1,id);q.bind(2,who);q.bind(3,before);q.bind(4,local);q.bind(5,remote);q.step();
  }
  return pack(r);
 }
 void sync(){
  if(!db)throw runtime_error("offline");
  map<int,string> incoming;
  for(auto it=deferred.begin();it!=deferred.end();){
   if(*it==db_position(s)){++it;continue;}
   room_apply(s,*it,base[*it].c_str());it=deferred.erase(it);
  }
  try{
   if(!dirty.empty()){
    for(auto it=dirty.begin();it!=dirty.end();){
     if(dump(*it)==base[*it])it=dirty.erase(it);else ++it;
    }
   }
   if(!dirty.empty()){
    run("BEGIN IMMEDIATE");
    run("SAVEPOINT edits");
    for(int id:dirty){
     auto local=dump(id);auto &b=base[id];
     if(local==b)continue;
     parse(local);
     SQL read(db,"SELECT data FROM rooms WHERE id=?");read.bind(1,id);
     bool exists=read.step();string remote=exists?read.str():"";
     string next=merge(id,b,local,remote,exists&&remote.empty());
     if(next!=remote){
      SQL clear(db,"DELETE FROM links WHERE src=?");clear.bind(1,id);clear.step();
      SQL edge(db,"INSERT INTO links VALUES(?,?)");
      for(auto &rec:parse(next))if(!rec.first.empty()){
       edge.bind(1,id);edge.bind(2,stoi(rec.second[0]));edge.step();
      }
      SQL log(db,"INSERT INTO history(id,actor,old,new) VALUES(?,?,?,?)");
      log.bind(1,id);log.bind(2,who);log.bind(3,remote);log.bind(4,next);log.step();
      SQL write(db,"INSERT OR REPLACE INTO rooms VALUES(?,?,last_insert_rowid())");
      write.bind(1,id);write.bind(2,next);write.step();
     }
     incoming[id]=next;
    }
    // A concurrent deletion can race with an incoming link. Quarantine the
    // whole edit group if a merged graph would leave a dangling pointer.
    bool orphan=false;
    for(auto &v:incoming){
     SQL check(db,v.second.empty()?"SELECT 1 FROM links WHERE dst=? LIMIT 1":
      "SELECT 1 FROM links LEFT JOIN rooms ON dst=id WHERE src=? AND (data IS NULL OR data='') LIMIT 1");
     check.bind(1,v.first);
     if(check.step()){orphan=true;break;}
    }
    if(orphan){
     run("ROLLBACK TO edits");
     for(int id:dirty){
      SQL read(db,"SELECT data FROM rooms WHERE id=?");read.bind(1,id);
      incoming[id]=read.step()?read.str():"";
      SQL log(db,"INSERT INTO conflicts(id,actor,base,local,remote) VALUES(?,?,?,?,?)");
      log.bind(1,id);log.bind(2,who);log.bind(3,base[id]);log.bind(4,dump(id));log.bind(5,incoming[id]);log.step();
     }
    }
    run("COMMIT");
   }
   SQL changes(db,"SELECT id,data,rev FROM rooms WHERE rev>? ORDER BY rev");changes.bind(1,rev);
   long long last=rev;
   while(changes.step()){incoming[changes.num()]=changes.str(1);last=changes.num(2);}
   for(auto &p:incoming){
    int i=p.first;if(i<1||i>=size)throw runtime_error("vnum outside map");
    if(!overlay.count(i)&&dump(i)!=p.second){
     if(p.second.empty()&&db_position(s)==i)deferred.insert(i);
     else room_apply(s,i,p.second.c_str());
    }
    base[i]=std::move(p.second);
   }
   rev=last;dirty.clear();refreshConflicts();refreshPlaces();failed=false;
  }catch(...){sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr);throw;}
 }
 void backup(bool manual){
  time_t now=time(nullptr);char day[32];strftime(day,sizeof day,"%Y-%m-%d",localtime(&now));
  string folder=dir+"map-backups/";
  fs::create_directories(folder);chmod(folder.c_str(),0700);
  string stem=folder+"mapper-"+day+(manual?"-"+to_string(now):"");
  string tmp=stem+"."+to_string(getpid())+".tmp";
  if(!fs::exists(stem+".sqlite3")){
   fs::remove(tmp);
   SQL q(db,"VACUUM INTO ?");q.bind(1,tmp);q.step();
   chmod(tmp.c_str(),0600);fs::rename(tmp,stem+".sqlite3");
  }
  if(!fs::exists(stem+".map")){
   ofstream out(tmp);out.exceptions(ios::badbit|ios::failbit);
   SQL h(db,"SELECT header FROM meta");if(!h.step())throw runtime_error("missing header");
   out<<h.str();SQL rows(db,"SELECT data FROM rooms WHERE data<>'' ORDER BY id");
   while(rows.step())out<<"\n"<<rows.str();
   out.close();chmod(tmp.c_str(),0600);fs::rename(tmp,stem+".map");
  }
  for(auto &e:fs::directory_iterator(folder)){
   auto n=e.path().filename().string();
   if(n.rfind("mapper-",0)==0&&(n.size()==21||n.size()==25)&&n[11]=='-'&&n[14]=='-'&&n[17]=='.'&&n.substr(7,10).find_first_not_of("0123456789-")==string::npos&&
      (e.path().extension()==".map"||e.path().extension()==".sqlite3")&&
      fs::file_time_type::clock::now()-e.last_write_time()>chrono::hours(720))fs::remove(e);
  }
 }
};
static map<session*,unique_ptr<Store>> stores;
static void warn(Store &m,const exception &e){
 if(!m.failed){m.failed=true;db_message(m.s,(string("MapDB error: ")+e.what()).c_str());}
}
extern "C" const char *db_actor(session*);
void db_open_map(session *s,const char *file,int size){
 try{
  auto path=fs::weakly_canonical(file);
  if(path.filename()!="msdp.map")return;
  auto &m=stores[s];m=make_unique<Store>();m->s=s;m->who=db_actor(s);
  m->start(path.string(),size);
 }catch(const exception &e){
  if(stores.count(s)){auto &m=*stores[s];sqlite3_close(m.db);m.db=nullptr;warn(m,e);}
 }
}
void db_mark(session*s,int i){
 auto p=stores.find(s);if(p!=stores.end()&&i>0&&i<p->second->size)(p->second->temporary?p->second->overlay:p->second->dirty).insert(i);
}
void db_tick(){
 auto now=Clock::now();
 for(auto &p:stores){
  Store &m=*p.second;
  m.party.update(m.s,m.dir,m.temporary);
  if(!m.db||((m.failed||m.dirty.empty())&&now<m.poll))continue;
  m.poll=now+chrono::milliseconds(150);
  try{
   m.refreshDoors();m.sync();
   if(now>=m.maintenance){m.maintenance=now+chrono::minutes(5);m.backup(false);}
  }catch(const exception &e){warn(m,e);}
 }
}
void db_close_map(session*s){
 auto p=stores.find(s);if(p==stores.end())return;
 auto &m=*p->second;
 if(!m.dirty.empty())try{
  if(m.db)sqlite3_busy_timeout(m.db,3000);m.sync();
 }catch(const exception &e){
  warn(m,e);
  string path=m.dir+"pending-"+to_string(getpid())+"-"+to_string(Clock::now().time_since_epoch().count())+".delta";
  ofstream out(path);chmod(path.c_str(),0600);
  for(int id:m.dirty)out<<"V "<<id<<"\n"<<m.dump(id);
  out.close();db_message(s,out?path.c_str():"MapDB recovery write failed");
 }
 stores.erase(p);
}
int db_save(session*s,const char *path){
 auto p=stores.find(s);
 try{
  auto name=fs::weakly_canonical(path);
  if(name.filename().string().rfind("mapper.sqlite3",0)==0)return -1;
  if(p==stores.end()||name!=p->second->file){
   if(name.filename()=="msdp.map"&&fs::exists(name.parent_path()/"mapper.sqlite3"))return -1;
  }
  if(p==stores.end())return 0;
  auto &m=*p->second;
  if(name!=m.file){
   if(name.string().rfind(m.dir+"mapper.sqlite3",0)==0)throw runtime_error("database is not an export target");
   m.sync();return 0;
  }
  m.sync();return 1;
 }catch(const exception &e){if(p!=stores.end())warn(*p->second,e);return -1;}
}
void db_command(session*s,const char *cmd){
 auto it=stores.find(s);if(it==stores.end()){db_message(s,"MapDB inactive. Load msdp.map.");return;}
 auto &m=*it->second;
 try{
  if(!strcmp(cmd,"temporary")){
   if(!m.temporary){m.temporary=true;m.sync();}
   return;
  }
  if(strcmp(cmd,"permanent"))m.sync();
  if(!strcmp(cmd,"permanent")){
   m.temporary=false;
   for(int id:m.overlay){
    if(m.base[id].empty()&&db_position(s)==id)m.deferred.insert(id);
    else room_apply(s,id,m.base[id].c_str());
   }
   m.overlay.clear();return;
  }
  int id=0;
  if(sscanf(cmd,"review %d",&id)==1||sscanf(cmd,"keep %d",&id)==1){
   SQL q(m.db,"SELECT id,local,remote FROM conflicts WHERE n=?");q.bind(1,id);
   if(!q.step()){db_message(s,"No such conflict.");return;}
   if(*cmd=='k'){
    SQL done(m.db,"INSERT OR IGNORE INTO reviewed(n) VALUES(?)");done.bind(1,id);done.step();
    db_message(s,"Kept current map. Conflict archived.");return;
   }
   for(int i=1;i<=2;i++){
    string data=q.str(i);size_t pos=0;
    db_message(s,i==1?"Submitted change":"Previously committed");
    if(!data.size())db_message(s,"(deleted)");
    while(pos<data.size()){
     size_t end=data.find('\n',pos);
     auto line=data.substr(pos,end-pos);
     for(auto &c:line)if((unsigned char)c<32)c=' ';
     db_message(s,line.substr(0,1000).c_str());pos=end+1;
    }
   }
   return;
  }
  if(!strcmp(cmd,"backup")||!strcmp(cmd,"export")){m.backup(true);db_message(s,("Snapshot saved in "+m.dir+"map-backups").c_str());}
  else if(*cmd&&strcmp(cmd,"status")&&strcmp(cmd,"history")&&strcmp(cmd,"conflicts")&&strcmp(cmd,"sync")&&strcmp(cmd,"save")){
   db_message(s,"#map db status|save|sync|history|conflicts|backup|export|temporary|permanent");return;
  }
  if(!strcmp(cmd,"conflicts")||!strcmp(cmd,"history")){
   SQL q(m.db,!strcmp(cmd,"conflicts")?"SELECT n,id,actor FROM conflicts WHERE n NOT IN (SELECT n FROM reviewed) ORDER BY n DESC LIMIT 10":"SELECT rev,id,actor FROM history ORDER BY rev DESC LIMIT 10");
   while(q.step())db_message(s,("#"+to_string(q.num())+" room "+to_string(q.num(1))+" "+q.str(2)).c_str());
  }
  db_message(s,("MapDB revision "+to_string(m.rev)+" conflicts "+to_string(m.scalar("SELECT count(*) FROM conflicts WHERE n NOT IN (SELECT n FROM reviewed)"))+" pending "+to_string(m.dirty.size())).c_str());
 }catch(const exception &e){db_message(s,e.what());}
}

// A read-only weighted search. Never touch LIST_PATH, the search stamp or the
// mapper cursor. Route entries are room IDs, never executable exit strings.
#include <queue>
extern "C" void *route_edge(session*,int,void*,int*,double*);
extern "C" int preview_path(session*s,int from,int goal,unsigned char *mask,int **route,int failFrom,int failTo){
 using Node=pair<double,int>;
 priority_queue<Node,vector<Node>,greater<Node>> todo;
 unordered_map<int,pair<double,int>> seen;
 seen[from]={0,0};todo.push({0,from});
 while(!todo.empty()){
  auto [cost,id]=todo.top();todo.pop();
  if(cost!=seen[id].first)continue;
  if(id==goal){
   int n=0;
   for(int at=id;at!=from;at=seen[at].second){if(mask)mask[at]=1;n++;}
   if(route){
    *route=(int*)calloc(n+1,sizeof(int));
    if(!*route)return -1;
    for(int i=n;i>=0;--i){(*route)[i]=id;id=seen[id].second;}
   }
   return n;
  }
  int next;double w;
  void *edge=nullptr;
  while((edge=route_edge(s,id,edge,&next,&w))){
   if(id==failFrom&&next==failTo)continue;
   double d=cost+w;
   if(!seen.count(next)||seen[next].first>d){
    seen[next]={d,id};todo.push({d,next});
   }
  }
 }
 return -1;
}

// Take a consistent SQLite read snapshot. Never reread a concurrently written
// legacy file once the first import is committed.
extern "C" FILE *db_input(session *s,const char *name){
 auto it=stores.find(s);
 try{
  if(it!=stores.end())it->second->sync();
  auto path=fs::weakly_canonical(name);
  auto dbpath=path.parent_path()/"mapper.sqlite3";
  if(path.filename()!="msdp.map"||!fs::exists(dbpath))return fopen(name,"r");
  Store reader;
  if(sqlite3_open_v2(dbpath.c_str(),&reader.db,SQLITE_OPEN_READONLY,nullptr)!=SQLITE_OK)throw runtime_error("cannot read mapper.sqlite3");
  sqlite3_busy_timeout(reader.db,3000);
  if(!reader.scalar("SELECT count(*) FROM sqlite_master WHERE name='meta'"))return fopen(name,"r");
  SQL header(reader.db,"SELECT header FROM meta");
  if(!header.step())throw runtime_error("missing seed header");
  unique_ptr<FILE,decltype(&fclose)> f(tmpfile(),fclose);
  if(!f||fputs(header.str().c_str(),f.get())<0)throw runtime_error("snapshot write failed");
  SQL rows(reader.db,"SELECT data FROM rooms WHERE data<>'' ORDER BY id");
  while(rows.step())if(fputs(rows.str().c_str(),f.get())<0)throw runtime_error("snapshot full");
  if(fflush(f.get())||fseek(f.get(),0,SEEK_SET))throw runtime_error("snapshot incomplete");
  return f.release();
 }catch(const exception &e){db_message(s,e.what());return nullptr;}
}
#include "doorstore.inc"
extern "C" int db_active(session*s){return stores.count(s);}

int db_disputed(session *s,int from,int to){
 auto i=stores.find(s);
 return i!=stores.end()&&i->second->disputed.count({from,to});
}

int db_marker(session *s,int id){
 auto it=stores.find(s);
 if(it==stores.end())return 0;
 auto &markers=it->second->markers;
 auto m=markers.find(id);
 return m==markers.end()?0:m->second;
}
int db_places(session *s,int danger,const char *op,const char *name,int id){
 try{
  auto it=stores.find(s);
  if(it==stores.end()||!it->second->db)throw runtime_error("Load shared msdp.map first.");
  auto &m=*it->second;
  if(m.temporary)throw runtime_error("Temporary map active.");
  string key=danger?"!"+to_string(id):name;
  if(!strcmp(op,"list")){
   SQL q(m.db,"SELECT name,id FROM places WHERE (substr(name,1,1)='!')=? ORDER BY name");
   q.bind(1,danger);
   int count=0;
   while(q.step()){
    string msg=(danger?"Danger":q.str())+" ["+to_string(q.num(1))+"]";
    db_message(s,msg.c_str());count++;
   }
   if(!count)db_message(s,"No entries.");
  }else if(!strcmp(op,"show")||!strcmp(op,"go")){
   SQL q(m.db,"SELECT id FROM places WHERE name=?");
   q.bind(1,key);
   if(!q.step())throw runtime_error("Unknown bookmark.");
   return q.num();
  }else{
   bool add=!strcmp(op,"add");
   SQL q(m.db,add?"INSERT INTO places(name,id) VALUES(?,?) ON CONFLICT(name) DO NOTHING":"DELETE FROM places WHERE name=?");
   q.bind(1,key);if(add)q.bind(2,id);q.step();
   if(!sqlite3_changes(m.db))throw runtime_error(add?"Already marked.":"No such entry.");
   m.placesVersion=-1;m.refreshPlaces();
   db_message(s,add?"Saved shared marker.":"Removed shared marker.");
  }
 }catch(const exception &e){db_message(s,e.what());}
 return 0;
}

const char *party_label(session *s,int id){
 auto it=stores.find(s);
 if(it==stores.end())return nullptr;
 auto &labels=it->second->party.labels;
 auto label=labels.find(id);
 return label==labels.end()?nullptr:label->second.c_str();
}
int party_command(session *s,const char *op,const char *target){
 auto it=stores.find(s);
 if(it==stores.end()||!it->second->db){db_message(s,"Load shared msdp.map first.");return 0;}
 auto &m=*it->second;
 auto &p=m.party;
 if(!strcmp(op,"on"))p.enabled=true;
 else if(!strcmp(op,"off")){p.enabled=false;p.display(s,{});}
 else if(*op&&strcmp(op,"list")&&strcmp(op,"show")){
  db_message(s,"mparty on|off|list|show NAME");return 0;
 }
 p.update(s,m.dir,m.temporary,true);
 if(!p.enabled){db_message(s,"Party tracking off.");return 0;}
 if(!strcmp(op,"show")){
  for(auto &entry:p.members)if(!strcasecmp(entry.first.c_str(),target)&&entry.second)return entry.second;
  db_message(s,"Party location unknown.");return 0;
 }
 db_message(s,p.members.empty()?"Party tracking on. Waiting for group and room data.":"Party tracking on.");
 for(auto &entry:p.members){
  string line=entry.first+(entry.second?" ["+to_string(entry.second)+"]":" [unknown]");
  db_message(s,line.c_str());
 }
 return 0;
}

#include "intelligence.inc"
