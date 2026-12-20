// Phase 9C: derive reports from deduplicated kills, not client line counts.
namespace farm {
constexpr i64 idle=10*respawn::minute;
struct Totals{
 i64 kills=0,qty=0,success=0,dry=0,longest=0,lastDrop=0,previous=0,active=0,intervals=0;
 void record(i64 at,i64 units,i64 dropped){
  if(previous&&at-previous<=idle){active+=at-previous;intervals++;}
  previous=at;kills++;qty+=units;
  if(units){success++;dry=0;lastDrop=max(lastDrop,dropped);}
  else{dry++;longest=max(longest,dry);}
 }
 string pace()const{
  if(active<300000||!intervals)return "pace pending";
  return fmt(intervals*3600000./active)+" kills/h | "+fmt(qty*3600000./active)+" drops/h";
 }
 string effort()const{
  if(!qty)return "no linked drops";
  string text=fmt(double(kills)/qty)+" kills/drop";
  if(active>=300000&&kills>=50&&success>=3){
   double expected=double(kills)/success*active/intervals;
   text+=" | est. "+respawn::duration(i64(expected))+" per kill with loot";
  }else text+=" | ETA pending";
  return text;
 }
};
static void units(sqlite3_context *ctx,int,sqlite3_value **v){
 auto name=(const char*)sqlite3_value_text(v[0]);
 int count=0,n=0;
 if(!name||sscanf(name,"(%d) %n",&count,&n)!=1||n<=0||count<1||count>=1000000)count=1;
 sqlite3_result_int(ctx,count);
}
static string period(i64 a,i64 b){
 return respawn::stamp(a)+" / "+respawn::duration(max(0LL,b-a));
}
// Manual windows are half open. A kill can belong to only one run for a character.
static vector<string> sessions(Database &d,const Event &e,string cmd){
 string op=word(cmd);
 if(op=="start"){
  if(cmd.size()>70)return {"Use a shorter session label"};
  d.run("INSERT OR IGNORE INTO farm_runs(actor,start,label) VALUES(?,?,?)",e.actor,e.at,clean(cmd));
  return {sqlite3_changes(d.db)?"Manual farming session started":"A manual session is already running"};
 }
 if(op=="stop"){
  d.run("UPDATE farm_runs SET finish=max(start,?) WHERE actor=? AND finish IS NULL",e.at,e.actor);
  if(!sqlite3_changes(d.db))return {"No active manual session. Automatic tracking continues"};
  op="status";
 }
 if(op=="help")return {"mob farm start [label] | stop | status | sessions | daily | leaders","mob efficiency <mob> | mob rare add <mob> | item dry <kills> <item> | item streak <item>"};
 if(op.empty())op="status";
 bool leaders=op=="leaders",daily=op=="daily";
 if(!daily&&!leaders&&op!="sessions"&&op!="status")return {"Use mob farm help"};
 string sql=R"SQL(WITH participants AS (
  SELECT DISTINCT w.actor,k.at,k.id FROM witnesses w JOIN kills k ON k.id=w.death
  WHERE w.participant=1 AND (?1 OR w.actor=?2) AND k.at BETWEEN ?3 AND ?4)
 SELECT p.actor,p.at,p.id,coalesce(r.id,0),
 (SELECT sum(farm_units(i.name)) FROM loot l JOIN items i ON i.id=l.item WHERE l.death=p.id AND l.looter=p.actor COLLATE NOCASE)
 FROM participants p LEFT JOIN farm_runs r ON r.actor=p.actor AND p.at>=r.start AND (r.finish IS NULL OR p.at<r.finish)
 ORDER BY p.actor COLLATE NOCASE,p.at,p.id)SQL";
 auto since=daily?d.run("SELECT strftime('%s','now','localtime','start of day','utc')*1000"):0;
 SQL q(d.db,sql.c_str());q.bind(1,leaders);q.bind(2,e.actor);q.bind(3,since);q.bind(4,e.at);
 struct Run{ i64 start=0,end=0;string title;Totals totals; };
 map<i64,Run> manual;
 if(!leaders&&!daily){
  SQL r(d.db,"SELECT id,start,finish,label FROM farm_runs WHERE actor=? ORDER BY start DESC LIMIT 20");
  r.bind(1,e.actor);
  while(r.step()){
   auto &a=manual[r.num()];a.start=r.num(1);a.end=r.num(2)?r.num(2):e.at;
   a.title=string(r.num(2)?"Manual ended ":"Manual active ")+clean(r.str(3));
  }
 }
 map<string,Totals> players;
 deque<Run> autos;
 bool split=true;
 while(q.step()){
  i64 at=q.num(1),run=q.num(3),qty=q.num(4);
  if(leaders||daily){players[q.str()].record(at,qty,at);continue;}
  if(run){
   if(manual.count(run))manual[run].totals.record(at,qty,at);
   split=true;continue;
  }
  // Even a zero-kill manual run interrupts an automatic one.
  if(!split&&!autos.empty())for(auto &m:manual)
   if(m.second.start>autos.back().end&&m.second.start<=at){split=true;break;}
  if(split||autos.empty()||at-autos.back().end>idle){
   if(autos.size()>=20)autos.pop_front();
   autos.emplace_back();autos.back().start=at;split=false;
  }
  auto &a=autos.back();a.end=at;a.totals.record(at,qty,at);
  a.title=e.at-at<=idle?"Auto recent":"Auto ended";
 }
 vector<string> out;
 auto summary=[](const Totals &t){return to_string(t.kills)+(t.kills==1?" kill | ":" kills | ")+to_string(t.qty)+(t.qty==1?" personal drop | ":" personal drops | ")+t.pace();};
 if(daily||leaders){
  vector<pair<double,string>> ranking;
  for(auto &p:players){
   auto &t=p.second;
   ranking.emplace_back(t.active>=300000?double(t.intervals)/t.active:0,p.first+" | "+summary(t));
  }
  sort(ranking.rbegin(),ranking.rend());
  out.push_back(daily?"Today / local time":"All-time participation / kills per active hour");
  for(auto &r:ranking)if(out.size()<=20)out.push_back(r.second);
  if(ranking.empty())out.push_back("No confirmed participation");
  return out;
 }
 for(auto &a:autos)for(auto &m:manual)if(m.second.start>a.end)a.title="Auto ended";
 for(auto &m:manual)autos.push_back(m.second);
 sort(autos.begin(),autos.end(),[](auto &a,auto &b){return a.start>b.start;});
 for(auto &a:autos){
  out.push_back(a.title+" | "+period(a.start,a.end)+" | "+summary(a.totals));
  if(out.size()==20||op=="status")break;
 }
 if(out.empty())out.push_back("No confirmed runs. Automatic tracking enabled");
 return out;
}
static vector<string> efficiency(Database &d,const Event &e,string name){
 SQL q(d.db,R"SQL(SELECT k.at,coalesce((SELECT sum(farm_units(i.name)) FROM loot l JOIN items i ON l.item=i.id
 WHERE l.death=k.id),0), (SELECT max(at) FROM loot WHERE death=k.id) FROM kills k
 JOIN mobs m ON m.id=k.mob WHERE instr(lower(m.name),lower(?)) AND k.at<=? ORDER BY k.at,k.id)SQL");
 q.bind(1,name);q.bind(2,e.at);
 Totals t;while(q.step())t.record(q.num(),q.num(1),q.num(2));
 if(!t.kills)return {"No matching kills"};
 return {"Shared | "+to_string(t.kills)+" kills | "+to_string(t.qty)+" linked copies | "+to_string(t.success)+" kills with loot",
 t.pace(),t.effort(),t.lastDrop?"Last linked drop "+respawn::stamp(t.lastDrop):"No linked drops"};
}
static vector<string> streak(Database &d,const Event &e,string term,bool zones){
 if(term.empty())return {"Specify an item name or VNUM"};
 auto err=select_items(d,e,term,false);if(!err.empty())return {err};
 // For zone estimates include all kills, even of mobs with no observed loot.
 string sql=R"SQL(WITH hits AS (SELECT l.death id,sum(p.qty) amount,max(l.at) last FROM loot l
 JOIN farm_pick p ON p.id=l.item WHERE l.death IS NOT NULL GROUP BY l.death)
 SELECT m.zone,m.name,k.at,h.amount,h.last FROM kills k JOIN mobs m ON m.id=k.mob
 LEFT JOIN hits h ON h.id=k.id WHERE k.at<=? ORDER BY k.at,k.id)SQL";
 SQL q(d.db,sql.c_str());q.bind(1,e.at);
 map<string,Totals> groups;
 while(q.step()){
  auto key=zones?q.str():q.str(1)+" / "+q.str();
  groups[key].record(q.num(2),q.num(3),q.num(4));
 }
 vector<pair<double,string>> scores;
 for(auto &entry:groups){
  auto &t=entry.second;if(!t.qty||(zones&&t.kills<50))continue;
  string line=clean(entry.first)+" | "+to_string(t.kills)+" kills | "+to_string(t.qty)+" copies | "+t.effort();
  if(zones)line+=" | "+t.pace();
  else line+=" | dry "+to_string(t.dry)+" | longest "+to_string(t.longest)+" | last "+respawn::stamp(t.lastDrop);
  double rate=double(t.qty)/t.kills;
  double score=zones&&t.active>=300000&&t.success>=3?1+double(t.success)*t.intervals/t.active/t.kills:rate/(1+rate);
  scores.emplace_back(score,line);
 }
 sort(scores.rbegin(),scores.rend());
 vector<string> out;
 for(auto &r:scores)if(out.size()<15)out.push_back(r.second);
 if(out.empty())out.push_back(zones?"No zone with 50 kills and linked loot":"No linked sources");
 return out;
}
static vector<string> completion(Database &d,const Event &e){
 SQL q(d.db,"SELECT target FROM wishes WHERE actor=? ORDER BY target LIMIT 25");q.bind(1,e.actor);
 vector<string> out;
 while(q.step()){
  string target=q.str();
  string err=select_items(d,e,target,false);
  if(!err.empty()){out.push_back(target+" | "+(err=="No matching locally observed items"?"pending":err));continue;}
  SQL hits(d.db,"SELECT sum(p.qty),min(l.at),max(l.at) FROM loot l JOIN farm_pick p ON p.id=l.item WHERE l.looter=? COLLATE NOCASE");
  hits.bind(1,e.actor);hits.step();
  out.push_back(target+(hits.num()?" | acquired x"+hits.str()+" | first "+respawn::stamp(hits.num(1))+" | last "+respawn::stamp(hits.num(2)):" | pending"));
 }
 if(out.empty())out.push_back("Empty wishlist");
 return out;
}
static vector<string> watch(Database &d,const Event &e,string kind,string term){
 string action=word(term);
 if(action.empty()||action=="list"){
  SQL q(d.db,"SELECT target,threshold FROM farm_watch WHERE actor=? AND kind=? ORDER BY target LIMIT 25");
  q.bind(1,e.actor);q.bind(2,kind);vector<string> out;
  while(q.step())out.push_back(q.str()+" | "+(kind=="dry"?q.str(1)+" kills":"rare sighting"));
  if(out.empty())out.push_back(kind=="dry"?"item dry <kills> <item> | item dry del <item>":"mob rare add <mob> | mob rare del <mob>");
  return out;
 }
 if(term.empty()||term.size()>100)return {"Provide a name fragment or item VNUM"};
 if(action=="del"){
  d.run("DELETE FROM farm_watch WHERE actor=? AND kind=? AND target=?",e.actor,kind,term);
  return {"Watch removed if present"};
 }
 int n=0;
 if(kind=="dry"){
  if(!integer_arg(action)||action.size()>6||(n=atoi(action.c_str()))<1)return {"item dry <positive kills> <item>"};
 }else if(action!="add")return {"mob rare add <mob>"};
 d.run("INSERT OR REPLACE INTO farm_watch VALUES(?,?,?,?,?,0)",e.actor,kind,term,n,e.at);
 return {"Watching "+kind+" / "+clean(term)};
}
// No new game input. Poll alongside respawn notifications. Wait for loot linkage.
static vector<string> notifications(Database &d,const Event &e){
 struct Watch{string kind,key; i64 threshold,added,sent;};
 vector<Watch> watches;
 {
  SQL q(d.db,"SELECT kind,target,threshold,added,sent FROM farm_watch WHERE actor=?");
  q.bind(1,e.actor);
  while(q.step())watches.push_back({q.str(),q.str(1),q.num(2),q.num(3),q.num(4)});
 }
 vector<string> out;
 for(auto &w:watches){
  i64 event=0;string msg;
  if(w.kind=="rare"){
   if(w.sent&&e.at-w.sent<30*respawn::minute)continue;
   SQL q(d.db,R"SQL(SELECT m.name,m.zone,s.room,s.at FROM sightings s JOIN mobs m ON s.mob=m.id
    WHERE s.at>? AND s.at<=? AND s.kind IN ('here','combat') AND s.room>0
    AND instr(lower(m.name),lower(?)) ORDER BY s.at DESC LIMIT 1)SQL");
   q.bind(1,max(w.added,e.at-60000));q.bind(2,e.at);q.bind(3,w.key);
   if(q.step()){
    event=q.num(3);
    msg="[Rare sighting] "+clean(q.str())+" ["+q.str(2)+"] "+clean(q.str(1))+" | "+respawn::stamp(event);
   }
  }else{
   // Skip expensive item resolution in quiet periods.
   if(!d.run("SELECT EXISTS(SELECT 1 FROM kills WHERE at>? AND at<=?)",max(w.added,e.at-90000),e.at-6000))continue;
   if(!select_items(d,e,w.key,false).empty())continue;
   SQL q(d.db,R"SQL(WITH hits AS (
     SELECT DISTINCT k.mob,k.id,k.at FROM kills k JOIN loot l ON k.id=l.death JOIN farm_pick p ON p.id=l.item
   ), attempts AS (
     SELECT k.id,k.at,h.id hit FROM kills k LEFT JOIN hits h ON h.id=k.id
     WHERE k.mob IN (SELECT mob FROM hits) AND k.at<=? AND EXISTS
      (SELECT 1 FROM witnesses w WHERE w.death=k.id AND w.actor=? AND w.participant=1)
     ORDER BY k.at DESC,k.id DESC LIMIT ?
   ) SELECT count(*),count(hit),min(at),max(at) FROM attempts)SQL");
   q.bind(1,e.at-6000);q.bind(2,e.actor);q.bind(3,w.threshold);q.step();
   if(q.num()==w.threshold&&!q.num(1)&&q.num(3)>max(w.added,e.at-90000)&&q.num(2)>w.sent){
    if(w.sent&&!d.run("SELECT EXISTS(SELECT 1 FROM farm_pick p JOIN loot l ON l.item=p.id JOIN kills k ON k.id=l.death JOIN witnesses w ON w.death=k.id WHERE w.actor=? AND w.participant=1 AND k.at>?)",e.actor,w.sent))continue;
    event=q.num(3);
    msg="[Dry streak] "+clean(w.key)+" | "+to_string(w.threshold)+" participating kills without a linked drop";
   }
  }
  if(event){
   d.run("UPDATE farm_watch SET sent=? WHERE actor=? AND kind=? AND target=? AND added=? AND sent=?",event,e.actor,w.kind,w.key,w.added,w.sent);
   if(sqlite3_changes(d.db))out.push_back(msg);
  }
 }
 return out;
}

// Find a minimum-cost open tour through the top distinct reachable rooms.
// Distances are directed. Never write a speedwalk path or send input.
static vector<string> tour(session *s,const vector<int> &ranked,int limit){
 int from=farm_origin(s);
 if(!from||ranked.empty())return {"Load the map and run item farm <target> first"};
 vector<int> ids={from},ranks={0};
 for(size_t j=0;j<ranked.size()&&int(ids.size())<=limit;j++){
  int id=ranked[j];
  if(find(ids.begin(),ids.end(),id)==ids.end()&&!(db_marker(s,id)&2)){
   ids.push_back(id);ranks.push_back(int(j)+1);
  }
 }
 const int n=ids.size();
 if(n<2)return {"No other eligible rooms in the current results"};
 vector<vector<double>> costs(n,vector<double>(n,-1));
 vector<vector<int>> hops(n,vector<int>(n));
 auto deadline=Clock::now()+chrono::milliseconds(100);
 for(int start=0;start<n;start++){
  if(start&&costs[0][start]<0)continue;
  using Node=pair<double,int>;
  priority_queue<Node,vector<Node>,greater<Node>> todo;
  unordered_map<int,pair<double,int>> best;
  todo.push({0,ids[start]});best[ids[start]]={0,0};
  int pending=n-1;
  while(!todo.empty()&&pending){
   if(Clock::now()>deadline)return {"Route planning time limit reached. Try fewer rooms"};
   auto [cost,id]=todo.top();todo.pop();
   if(cost!=best[id].first)continue;
   int steps=best[id].second;
   for(int j=1;j<n;j++)if(ids[j]==id){costs[start][j]=cost;hops[start][j]=steps;pending--;}
   int next;double w;void *edge=nullptr;
   while((edge=route_edge(s,id,edge,&next,&w))){
    double value=cost+w;
    if(!best.count(next)||best[next].first>value){
     best[next]={value,steps+1};todo.push({value,next});
    }
   }
  }
 }
 vector<int> order,route;
 for(int i=1;i<n;i++)order.push_back(i);
 double cheapest=0;
 do{
  int prev=0;double total=0;vector<int> path;
  for(int i:order){
   if(costs[prev][i]<0)break;
   total+=costs[prev][i];path.push_back(i);prev=i;
  }
  if(path.size()>route.size()||(path.size()==route.size()&&total<cheapest)){
   route=path;cheapest=total;
  }
 }while(next_permutation(order.begin(),order.end()));
 if(route.empty())return {"No safe route to selected rooms"};
 vector<string> out;int prev=0,total=0;
 for(int i:route){
  total+=hops[prev][i];
  out.push_back("Rank "+to_string(ranks[i])+" ["+to_string(ids[i])+"] | leg "+to_string(hops[prev][i])+" steps");
  prev=i;
 }
 out.insert(out.begin(),"Manual route | "+to_string(route.size())+"/"+to_string(n-1)+" stops | "+to_string(total)+" steps");
 out.push_back("Preview first stop: item farm preview "+to_string(ranks[route.front()]));
 return out;
}
}
