// Local-only Phase 8 queries. All database work runs on the observer worker.
static string word(string &s){
 auto n=s.find(' ');string token=s.substr(0,n);
 s=n==string::npos?"":trim(s.substr(n+1));return lower(token);
}
static bool integer_arg(const string &s){
 size_t i=!s.empty()&&s[0]=='-';
 return s.size()>i&&s.size()<=10&&s.find_first_not_of("0123456789",i)==string::npos;
}
static string gear_name(string s){
 // Remove game decorations, keeping prefixes such as [Apocalyptic].
 for(;;){
  auto pos=s.rfind(" [");
  if(pos!=string::npos&&s.back()==']'&&(s.compare(pos,4," [-<")==0||
     (unsigned char)s[pos+2]>=128)){s=trim(s.substr(0,pos));continue;}
  if(s.size()>4&&s[s.size()-4]==' '&&s[s.size()-3]=='('&&
     strchr("mghib",s[s.size()-2])&&s.back()==')'){s.resize(s.size()-4);continue;}
  return clean(s);
 }
}
struct Gear {
 i64 v=0;
 string name,slots,classes;
 double fs=0,dr=0,hp=0,hr=0,avg=0;
 int rmt=0;
 bool hasFS=false;
};
static int gear_lookup(sqlite3 *db,string key,bool numeric,Gear &g){
 string sql=R"SQL(SELECT v,name,json_extract(raw,'$.affects.FIGHTSPEED'),
 json_extract(raw,'$.affects.DAMROLL'),json_extract(raw,'$.affects.MAXHIT'),
 json_extract(raw,'$.affects.HITROLL'),json_extract(raw,'$.damage_average'),
 json_extract(raw,'$.min_remorts'),json_extract(raw,'$.classes_str'),
 (SELECT group_concat(key,' ') FROM json_each(raw,'$.worn') WHERE value)
 FROM catalog WHERE active AND )SQL";
 SQL q(db,(sql+(numeric?"v=?":"name=?")+" LIMIT 2").c_str());q.bind(1,key);
 if(!q.step())return 0;
 g.v=q.num();g.name=clean(q.str(1));g.hasFS=sqlite3_column_type(q.s,2)!=SQLITE_NULL;
 g.fs=sqlite3_column_double(q.s,2);g.dr=sqlite3_column_double(q.s,3);
 g.hp=sqlite3_column_double(q.s,4);g.hr=sqlite3_column_double(q.s,5);
 g.avg=sqlite3_column_double(q.s,6);g.rmt=q.num(7);g.classes=lower(q.str(8));g.slots=q.str(9);
 return q.step()?2:1;
}
static bool has_token(string list,string key){
 return (" "+list+" ").find(" "+key+" ")!=string::npos;
}
static bool compatible(const Gear &a,const Gear &b){
 istringstream slots(a.slots);string k;
 while(slots>>k)if(has_token(b.slots,k))return true;
 return false;
}
struct Weights {
 double fs=10,dr=1,hp=.01,hr=0,avg=0;
 string scope="default";
 double score(const Gear &g)const{return -fs*g.fs+dr*g.dr+hp*g.hp+hr*g.hr+avg*g.avg;}
};
static Weights weights(sqlite3 *db,const Event &e){
 SQL q(db,"SELECT scope,fs,dr,hp,hr,avg FROM gear_weights WHERE scope IN (?,?) ORDER BY scope LIKE 'char/%' DESC LIMIT 1");
 q.bind(1,"char/"+lower(e.actor));q.bind(2,"class/"+lower(e.profession));
 Weights w;
 if(q.step()){
  w.scope=q.str();w.fs=sqlite3_column_double(q.s,1);w.dr=sqlite3_column_double(q.s,2);
  w.hp=sqlite3_column_double(q.s,3);w.hr=sqlite3_column_double(q.s,4);w.avg=sqlite3_column_double(q.s,5);
 }
 return w;
}
static string decimal(double n){ostringstream out;out<<n;return out.str();}
static string delta(double n){return (n>0?"+":"")+decimal(n);}
static string restriction(const Event &e,const Gear &g){
 if(!e.profession.empty()&&!g.classes.empty()&&g.classes!="all classes"&&!has_token(g.classes,lower(e.profession)))return "class restricted";
 if(e.remorts>=0&&g.rmt>e.remorts)return "requires "+to_string(g.rmt)+" remorts";
 return "";
}
// Only uniquely identified, actually observed worn items can be baselines.
static vector<Gear> worn_gear(sqlite3 *db,const Event &e){
 vector<Gear> gear;
 SQL q(db,"SELECT name,slot FROM possessions WHERE actor=? AND kind='gear' ORDER BY rowid");
 q.bind(1,e.actor);
 while(q.step()){
  Gear old;
  if(gear_lookup(db,q.str(),false,old)!=1)continue;
  // A multi-slot item occupies just one actual slot.
  string slot=lower(q.str(1));
  if(slot=="wielded")old.slots="WIELD";
  else if(slot=="dual wielded")old.slots="DUAL_WIELD";
  else if(old.slots.find(' ')!=string::npos){
   string actual;
   istringstream options(old.slots);string key;
   while(options>>key)if(has_token(slot,lower(key))){
    if(!actual.empty()){actual.clear();break;}
    actual=key;
   }
   if(actual.empty())continue;
   old.slots=actual;
  }
  gear.push_back(std::move(old));
 }
 return gear;
}
static bool baseline(const vector<Gear> &gear,const Gear &g,const Weights &w,Gear &best){
 bool found=false;
 for(auto &old:gear){
  if(!compatible(g,old))continue;
  if(!found||w.score(old)<w.score(best)){best=old;found=true;}
 }
 return found;
}
static vector<string> gear_command(sqlite3 *db,const Event &e,string op,string args){
 vector<string> out;
 if(op=="wish"){
  string action=word(args);
  if(action.empty()||action=="list"){
   SQL q(db,"SELECT target FROM wishes WHERE actor=? ORDER BY target LIMIT 26");
   q.bind(1,e.actor);
   while(q.step())out.push_back(q.str());
   if(out.size()>25)out.back()="Showing first 25 watches";
   if(out.empty())return {"Empty wishlist. Use item wish add <name fragment or vnum>"};
   return out;
  }
  if((action!="add"&&action!="del"&&action!="remove")||args.empty()||args.size()>120)
   return {"item wish list | add <name fragment or vnum> | del <same text>"};
  if(action=="add"&&integer_arg(args)){
   Gear g;if(gear_lookup(db,args,true,g)!=1)return {"Unknown item vnum"};
  }
  SQL q(db,action=="add"?"INSERT OR IGNORE INTO wishes(actor,target) VALUES(?,?)":"DELETE FROM wishes WHERE actor=? AND target=?");
  q.bind(1,e.actor);q.bind(2,args);q.step();
  return {string(action=="add"?"Watching ":"Removed watch if present: ")+clean(args)};
 }
 if(op=="alerts"){
  string action=word(args);
  if(action.empty()||action=="status"){
   SQL q(db,"SELECT filter,value FROM gear_alerts WHERE actor=? ORDER BY filter");
   q.bind(1,e.actor);out={"Defaults: wish on, FS off, upgrade off"};
   while(q.step())out.push_back(q.str()+" "+q.str(1));
   return out;
  }
  args=lower(args);
  if(!((action=="fs"&&(args=="off"||integer_arg(args)))||
     ((action=="wish"||action=="upgrade")&&(args=="on"||args=="off"))))
   return {"item alerts fs <-10 or off> | wish on/off | upgrade on/off"};
  SQL q(db,"INSERT OR REPLACE INTO gear_alerts VALUES(?,?,?)");
  q.bind(1,e.actor);q.bind(2,action);q.bind(3,args);q.step();
  return {"Loot alerts "+action+" "+args};
 }
 if(op=="weights"){
  if(!args.empty()){
   string group=word(args);
   if(group!="char"&&group!="class")return {"item weights char|class FS DR HP HR AVG | reset"};
   if(group=="class"&&e.profession.empty())return {"Current class unavailable"};
   string scope=group+"/"+lower(group=="char"?e.actor:e.profession);
   if(args=="reset"){
    SQL q(db,"DELETE FROM gear_weights WHERE scope=?");q.bind(1,scope);q.step();
   }else{
    istringstream in(args);double v[5];string extra;
    for(double &x:v)if(!(in>>x)||!(x>=0&&x<=100000))return {"Expected five nonnegative weights: FS DR HP HR AVG"};
    if(in>>extra)return {"Expected five weights"};
    SQL q(db,"INSERT OR REPLACE INTO gear_weights VALUES(?,?,?,?,?,?)");
    q.bind(1,scope);for(int i=0;i<5;i++)sqlite3_bind_double(q.s,i+2,v[i]);q.step();
   }
  }
  auto w=weights(db,e);
  return {w.scope+" | FS "+decimal(w.fs)+" DR "+decimal(w.dr)+" HP "+decimal(w.hp)+" HR "+decimal(w.hr)+" AVG "+decimal(w.avg)};
 }
 if(op=="upgrades"){
  auto gear=worn_gear(db,e);
  if(gear.empty())return {"No identifiable worn gear. View eq to refresh"};
  auto w=weights(db,e);
  SQL q(db,"SELECT DISTINCT name FROM possessions WHERE actor=? AND kind='inventory' AND instr(lower(name),lower(?))");
  q.bind(1,e.actor);q.bind(2,args);
  vector<pair<double,string>> ranked;
  while(q.step()){
   Gear g,old;
   if(gear_lookup(db,q.str(),false,g)!=1||!restriction(e,g).empty()||!baseline(gear,g,w,old))continue;
   double d=w.score(g)-w.score(old);
   if(d>0)ranked.emplace_back(d,to_string(g.v)+" "+g.name+" vs "+to_string(old.v)+" | "+delta(d));
  }
  sort(ranked.rbegin(),ranked.rend());
  for(auto &row:ranked){out.push_back(row.second);if(out.size()==15)break;}
  if(out.empty())return {"No eligible improvements found in saved inventory. View inventory to refresh"};
  return out;
 }
 if(op=="compare"){
  string a=word(args);Gear g,old;
  if(a.empty()||(!args.empty()&&!integer_arg(args))||!integer_arg(a))return {"item compare <candidate vnum> [baseline vnum]"};
  if(gear_lookup(db,a,true,g)!=1)return {"Unknown candidate vnum"};
  auto w=weights(db,e);
  if(args.empty()){
   if(!baseline(worn_gear(db,e),g,w,old))return {"No comparable gear in last equipment snapshot. View eq or specify both VNUMs"};
  }else if(gear_lookup(db,args,true,old)!=1)return {"Unknown baseline vnum"};
  string why=restriction(e,g);
  if(!compatible(g,old))why="no shared wear slot";
  double diff=w.score(g)-w.score(old);
  return {"Candidate "+a+" "+g.name,"Baseline "+to_string(old.v)+" "+old.name,
    "FS "+delta(g.fs-old.fs)+" DR "+delta(g.dr-old.dr)+" HP "+delta(g.hp-old.hp),
    "HR "+delta(g.hr-old.hr)+" AVG "+delta(g.avg-old.avg)+" | Rmt "+to_string(g.rmt),
    "Score "+decimal(w.score(g))+" vs "+decimal(w.score(old))+" ("+delta(diff)+")",
    !why.empty()?why:diff>0?"Potential upgrade":"No score improvement"};
 }
 bool across=op=="owned";
 if(across&&args.empty())return {"item owned <name fragment>"};
 string sql="SELECT actor,kind,slot,qty,name,datetime(at/1000,'unixepoch','localtime') FROM possessions WHERE ";
 sql+=across?"instr(lower(name),lower(?))":"actor=? AND kind=? AND instr(lower(name),lower(?))";
 SQL q(db,(sql+" ORDER BY actor,kind,rowid LIMIT 101").c_str());
 if(across)q.bind(1,args);
 else{q.bind(1,e.actor);q.bind(2,op);q.bind(3,args);}
 while(q.step()){
  if(out.size()==100){out.push_back("Narrow the name fragment");break;}
  out.push_back(q.str()+" "+(q.str(2).empty()?q.str(1):q.str(2))+" x"+q.str(3)+" "+q.str(4)+" | "+q.str(5));
 }
 if(out.empty())return {"No matching snapshot rows. View inventory or eq to refresh"};
 return out;
}

static string loot_alert(sqlite3 *db,const Event &e){
 SQL prefs(db,"SELECT filter,value FROM gear_alerts WHERE actor=?");
 prefs.bind(1,e.actor);
 bool wish=true,upgrade=false;
 string fs="off";
 while(prefs.step()){
  if(prefs.str()=="wish")wish=prefs.str(1)=="on";
  if(prefs.str()=="upgrade")upgrade=prefs.str(1)=="on";
  if(prefs.str()=="fs")fs=prefs.str(1);
 }
 string name=gear_name(e.item),reasons;
 vector<string> ids;
 if(wish){
  SQL q(db,"SELECT target FROM wishes WHERE actor=?");
  q.bind(1,e.actor);
  while(q.step()){
   if(integer_arg(q.str()))ids.push_back(q.str());
   else if(lower(name).find(lower(q.str()))!=string::npos)reasons=" WISH";
  }
 }
 if(ids.empty()&&reasons.empty()&&fs=="off"&&!upgrade)return "";
 Gear g;
 int matches=gear_lookup(db,name,false,g);
 if(matches==1){
  for(auto &id:ids)if(atoll(id.c_str())==g.v)reasons=" WISH";
  if(fs!="off"&&g.hasFS&&g.fs<=atoll(fs.c_str()))reasons+=" FS";
  if(upgrade&&restriction(e,g).empty()&&!g.slots.empty()){
   Gear old;auto w=weights(db,e);
   if(baseline(worn_gear(db,e),g,w,old)&&w.score(g)>w.score(old))
    reasons+=" POSSIBLE UPGRADE "+delta(w.score(g)-w.score(old))+" vs "+to_string(old.v);
  }
 }else if(matches==2){
  for(auto &id:ids){
   Gear candidate;
   if(gear_lookup(db,id,true,candidate)==1&&lower(candidate.name)==lower(name)){reasons=" POSSIBLE WISH";break;}
  }
 }
 if(reasons.empty())return "";
 string stats=matches==1?" #"+to_string(g.v)+" FS "+(g.hasFS?decimal(g.fs):"-")+" DR "+decimal(g.dr)+" HP "+decimal(g.hp):
  matches?" ambiguous name":" unknown item";
 return "[LOOT"+reasons+"] "+name+stats+" | "+e.name+" ["+to_string(e.room)+"] | "+e.looter;
}
