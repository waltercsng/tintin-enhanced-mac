// Local presence is separate from durable rooms, revisions and backups.
struct Party {
 sqlite3 *db=nullptr;
 bool enabled=false,reported=false;
 string token,name;
 int room=0;
 Clock::time_point poll{},heartbeat{};
 map<string,int> members;
 map<int,string> labels;

 ~Party(){
  if(db){
   try{withdraw();}catch(...){}
   sqlite3_close(db);
  }
 }
 void withdraw(){
  if(name.empty())return;
  SQL del(db,"DELETE FROM presence WHERE token=?");
  del.bind(1,token);del.step();
  name.clear();room=0;
 }
 void open(const string &dir){
  if(db)return;
  string path=dir+"mapper-party.sqlite3";
  if(sqlite3_open(path.c_str(),&db)!=SQLITE_OK){
   sqlite3_close(db);db=nullptr;throw runtime_error("Party storage unavailable.");
  }
  chmod(path.c_str(),0600);
  sqlite3_busy_timeout(db,25);
  if(sqlite3_exec(db,"CREATE TABLE IF NOT EXISTS presence(token TEXT PRIMARY KEY,name TEXT,room INTEGER,stamp INTEGER)",nullptr,nullptr,nullptr)){
   sqlite3_close(db);db=nullptr;throw runtime_error("Party storage busy.");
  }
  token=to_string(getpid())+"-"+to_string(sqlite3_randomness_token());
 }
 static long long sqlite3_randomness_token(){
  long long r;sqlite3_randomness(sizeof r,&r);return r;
 }
 static bool valid(const string &n){
  return !n.empty()&&n.size()<=40&&n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-'")==string::npos;
 }
 void display(session *s,map<string,int> next){
  if(next==members)return;
  members.swap(next);labels.clear();
  for(auto &entry:members)if(entry.second){
   auto &label=labels[entry.second];
   if(!label.empty())label+=", ";
   label+=entry.first;
  }
  party_redraw(s);
 }
 void update(session *s,const string &dir,bool temporary,bool force=false){
  if(!enabled&&name.empty())return;
  auto now=Clock::now();
  if(!force&&now<poll)return;
  poll=now+chrono::milliseconds(400);
  try{
   int here=0;
   string me=party_self(s,&here);
   map<string,int> next;
   if(enabled&&!temporary&&valid(me)&&here>0){
    for(int i=0;i<256;i++){
     int local=0;
     auto member=party_member(s,i,&local);
     if(!member)break;
     if(valid(member)&&strcasecmp(me.c_str(),member))next[member]=local?here:0;
    }
   }
   if(next.empty()){display(s,{});withdraw();return;}
   open(dir);
   long long stamp=time(nullptr);
   if(me!=name||here!=room||now>=heartbeat){
    SQL put(db,"INSERT OR REPLACE INTO presence VALUES(?,?,?,?)");
    put.bind(1,token);put.bind(2,me);put.bind(3,here);put.bind(4,stamp);put.step();
    name=me;room=here;
    heartbeat=now+chrono::seconds(4);
    SQL prune(db,"DELETE FROM presence WHERE stamp<? OR stamp>?");
    prune.bind(1,stamp-12);prune.bind(2,stamp+1);prune.step();
   }
   SQL read(db,"SELECT name,min(room),max(room) FROM presence WHERE stamp BETWEEN ? AND ? GROUP BY name COLLATE NOCASE");
   read.bind(1,stamp-12);read.bind(2,stamp+1);
   while(read.step()){
    if(read.num(1)!=read.num(2)||read.num(1)==here||!party_known(s,read.num(1)))continue;
    for(auto &entry:next)if(!entry.second&&!strcasecmp(entry.first.c_str(),read.str(0).c_str()))
     entry.second=read.num(1);
   }
   display(s,std::move(next));reported=false;
  }catch(const exception &e){
   display(s,{});
   if(!reported)db_message(s,"Party positions unavailable. Retrying.");
   reported=true;
  }
 }
};
