// Passive estimates. Times are milliseconds. Only the observer worker uses SQLite.
namespace respawn {
constexpr i64 minute=60000, day=1440*minute;
struct Estimate {
 i64 period=0,median=0,spread=0;
 size_t used=0,total=0;
 string confidence="insufficient";
};
static i64 middle(vector<i64> values){
 sort(values.begin(),values.end());
 return (values[(values.size()-1)/2]+values[values.size()/2])/2;
}
// Inputs are newest first. Reject large departures using median absolute
// deviation before emphasizing the last five retained observations.
static Estimate fit(const vector<i64> &values){
 Estimate r;r.total=values.size();
 if(values.empty())return r;
 i64 center=middle(values);
 vector<i64> deviations,keep;
 for(auto v:values)deviations.push_back(abs(v-center));
 i64 limit=max({5000LL,center/4,3*middle(deviations)});
 for(auto v:values)if(abs(v-center)<=limit)keep.push_back(v);
 r.used=keep.size();
 if(r.used<5)return r;
 r.median=middle(keep);
 deviations.clear();
 for(auto v:keep)deviations.push_back(abs(v-r.median));
 r.spread=middle(deviations);
 keep.resize(5);
 r.period=(2*r.median+middle(keep))/3;
 r.confidence=r.used>=15&&r.spread<=r.median/10&&r.used*5>=r.total*4?"high":
              r.used>=8&&r.spread<=r.median/5&&r.used*3>=r.total*2?"medium":"low";
 return r;
}
static string duration(i64 ms){
 auto sec=max(0LL,(ms+999)/1000);
 return (sec>=3600?to_string(sec/3600)+"h ":"")+to_string(sec/60%60)+"m "+to_string(sec%60)+"s";
}
static string stamp(i64 ms){
 time_t ts=ms/1000;struct tm local{};char text[32]={};
 localtime_r(&ts,&local);strftime(text,sizeof text,"%m-%d %H:%M:%S",&local);
 return text;
}
static string stats(const Estimate &r){
 string samples=to_string(r.used)+"/"+to_string(r.total)+" retained";
 if(!r.period)return samples+" | need 5 samples";
 return duration(r.period)+" | "+samples+" | "+r.confidence+" confidence";
}
static Estimate intervals(sqlite3 *db,i64 mob,int room,i64 at){
 string sql="SELECT seen-killed FROM respawn_evidence WHERE mob=? AND killed>=? AND seen<=? ";
 if(room)sql+="AND room=? ";
 SQL q(db,(sql+"ORDER BY killed DESC LIMIT 41").c_str());
 q.bind(1,mob);q.bind(2,at-90*day);q.bind(3,at);if(room)q.bind(4,room);
 vector<i64> values;
 while(q.step())values.push_back(q.num());
 return fit(values);
}
static vector<string> resets(sqlite3 *db,const string &zone,i64 at){
 if(zone.empty())return {"Use mob reset <area name>"};
 SQL q(db,R"SQL(SELECT e.mob,e.room,e.killed,e.seen FROM mobs m JOIN respawn_evidence e ON m.id=e.mob
 WHERE m.zone=? AND e.killed>=? AND e.seen<=? ORDER BY e.seen DESC LIMIT 4096)SQL");
 q.bind(1,zone);q.bind(2,at-90*day);q.bind(3,at);
 vector<i64> waves,values;
 set<i64> mobs,rooms;
 i64 start=0,first=0,last=0;
 auto finish=[&]{
  // Avoid interpreting one simultaneous group kill as a zone-wide reset.
  if(mobs.size()>=3&&rooms.size()>=2&&last-first>=minute)waves.push_back(start);
 };
 while(q.step()){
  if(!start||start-q.num(3)>45000){
   finish();mobs.clear();rooms.clear();start=q.num(3);first=last=q.num(2);
  }
  first=min(first,q.num(2));last=max(last,q.num(2));
  mobs.insert(q.num());rooms.insert(q.num(1));
 }
 finish();
 for(size_t i=1;i<waves.size()&&values.size()<41;i++){
  i64 gap=waves[i-1]-waves[i];
  if(gap>=minute&&gap<=6*60*minute)values.push_back(gap);
 }
 auto r=fit(values);
 vector<string> out={"Inferred resets / "+clean(zone)+" | "+to_string(waves.size())+" clusters",stats(r)};
 if(!waves.empty())out.push_back("Last cluster "+stamp(waves.front()));
 if(r.period){
  auto due=waves.front()+r.period;
  out.push_back(due>at?"Estimated reset in "+duration(due-at)+" | "+stamp(due):"Estimate expired. Awaiting another cluster");
 }
 return out;
}
struct Target {
 i64 mob,room,killed,seen;
 string name,zone;
};
static bool watched(sqlite3 *db,const string &actor){
 SQL q(db,"SELECT EXISTS(SELECT 1 FROM respawn_watch WHERE actor=?) OR EXISTS(SELECT 1 FROM wishes WHERE actor=?)");
 q.bind(1,actor);q.bind(2,actor);return q.step()&&q.num();
}
static vector<string> timers(sqlite3 *db,const Event &e,string op,string term){
 bool alerts=op=="notify",history=op=="history",list=op=="ready"||op=="soon";
 if(op=="reset"||op=="resets")return resets(db,term.empty()?e.zone:term,e.at);
 if(op=="track"||op=="watch"||op=="untrack"||op=="unwatch"){
  if(term.empty()){
   SQL q(db,"SELECT target FROM respawn_watch WHERE actor=? ORDER BY target LIMIT 25");
   q.bind(1,e.actor);vector<string> out={"Respawn watches / "+clean(e.actor)+" | wishlist sources automatic"};
   while(q.step())out.push_back(q.str());
   return out;
  }
  if(term.size()>120)return {"Use a shorter mob name"};
  bool add=op=="track"||op=="watch";
  SQL q(db,add?"INSERT OR IGNORE INTO respawn_watch VALUES(?,?)":"DELETE FROM respawn_watch WHERE actor=? AND target=?");
  q.bind(1,e.actor);q.bind(2,term);q.step();
  return {string(add?"Watching respawns: ":"Removed manual watch if present: ")+clean(term)};
 }
 if(alerts&&!watched(db,e.actor))return {};
 if(term=="help")return {"mob timer|history|ready|soon [name] | mob reset [zone] | mob track|untrack [name]"};
 // Resolve wishlist sources only from linked observations in the same room.
 string sql=R"SQL(SELECT k.mob,k.room,k.at,m.name,m.zone,
 (SELECT min(s.at) FROM sightings s WHERE s.mob=k.mob AND s.room=k.room
  AND s.kind IN ('here','combat') AND s.at>k.at AND s.at<=?1)
 FROM kills k JOIN mobs m ON m.id=k.mob WHERE k.room>0 AND k.at BETWEEN ?2 AND ?1
 AND instr(lower(m.name),lower(?3))
 AND k.id=(SELECT id FROM kills newer WHERE newer.mob=k.mob AND newer.room=k.room
 AND newer.at<=?1 ORDER BY newer.at DESC,newer.id DESC LIMIT 1)
 )SQL";
 if(alerts)sql+=R"SQL(AND (
 EXISTS(SELECT 1 FROM respawn_watch w WHERE w.actor=?4 AND instr(lower(m.name),lower(w.target)))
 OR (EXISTS(SELECT 1 FROM wishes WHERE actor=?4)
 AND EXISTS(SELECT 1 FROM loot l WHERE l.mob=k.mob AND l.room=k.room AND l.death IS NOT NULL
 AND l.item IN (SELECT i.id FROM items i JOIN wishes w ON w.actor=?4 WHERE
 CASE WHEN w.target NOT GLOB '*[^0-9]*' OR w.target='-1' THEN
 (SELECT count(*) FROM catalog c WHERE c.active AND c.name=i.name)=1 AND
 EXISTS(SELECT 1 FROM catalog c WHERE c.active AND c.name=i.name AND c.v=w.target)
 ELSE instr(lower(i.name),lower(w.target)) END)))) )SQL";
 sql+=" ORDER BY k.at DESC,k.id DESC";
 vector<Target> targets;
 {
  SQL q(db,sql.c_str());
  q.bind(1,e.at);q.bind(2,e.at-(alerts||list?day:90*day));q.bind(3,term);
  if(alerts)q.bind(4,e.actor);
  while(q.step()){
   if((alerts||list)&&q.num(5)&&e.at-q.num(5)>2*minute)continue;
   targets.push_back({q.num(),q.num(1),q.num(2),q.num(5),clean(q.str(3)),clean(q.str(4))});
   if(!alerts&&!list&&targets.size()>20)break;
  }
 }
 vector<pair<i64,string>> results;
 map<i64,Estimate> fallback;
 for(auto &t:targets){
  bool seen=t.seen>t.killed;
  if(alerts&&!seen&&e.at-t.killed>6*60*minute+2*minute)continue;
  Estimate r;
  if(!alerts||!seen)r=intervals(db,t.mob,t.room,e.at);
  bool pooled=false;
  if(!r.period&&(!alerts||!seen)){
   auto it=fallback.find(t.mob);
   if(it==fallback.end())it=fallback.emplace(t.mob,intervals(db,t.mob,0,e.at)).first;
   if(it->second.period){r=it->second;pooled=true;}
  }
  i64 due=t.killed+r.period,left=due-e.at;
  string label=t.name+" ["+to_string(t.room)+"] "+t.zone;
  string scope=pooled?"zone fallback":"room";
  string state=seen?"Seen "+stamp(t.seen):!r.period?"Unknown":
   left>0?"Estimated in "+duration(left)+" at "+stamp(due):
   -left<=r.period?"Estimated ready since "+stamp(due):"Stale estimate";
  if(alerts){
   if(!seen&&(!r.period||left>0||-left>min(r.period,2*minute)))continue;
   // A confirmed return may follow an earlier forecast, once per actor and kill.
   // Revalidate atomically if another client has just killed this target.
   SQL insert(db,R"SQL(INSERT OR IGNORE INTO respawn_sent SELECT ?1,?2,?3,?4,?5,?6
     WHERE NOT EXISTS(SELECT 1 FROM kills WHERE mob=?2 AND room=?3 AND at>?4)
     AND (?5 OR NOT EXISTS(SELECT 1 FROM sightings WHERE mob=?2 AND room=?3
        AND kind IN ('here','combat') AND at>?4)))SQL");
   insert.bind(1,e.actor);insert.bind(2,t.mob);insert.bind(3,t.room);insert.bind(4,t.killed);
   insert.bind(5,seen?1:0);insert.bind(6,e.at);insert.step();
   if(sqlite3_changes(db))results.emplace_back(0,"[Respawn] "+label+" | "+state+(seen?"":" | "+scope));
   continue;
  }
  if(op=="soon"&&(seen||!r.period||left<=0||left>5*minute))continue;
  if(op=="ready"&&(!seen&&(!r.period||left>0||-left>r.period)))continue;
  string row=label+" | "+state+" | "+scope+" "+stats(r);
  if(history||!list)row+=" | last kill "+stamp(t.killed);
  if(history&&r.period)row+=" | median "+duration(r.median)+" | median deviation "+duration(r.spread);
  results.emplace_back(list?(seen?-t.seen:due): -t.killed,row);
 }
 sort(results.begin(),results.end());
 vector<string> out;
 for(auto &pair:results){
  if(!alerts&&out.size()==20){out.push_back("Narrow the name fragment");break;}
  out.push_back(pair.second);
 }
 if(out.empty()&&!alerts)out.push_back("No matching respawn records");
 return out;
}
}
