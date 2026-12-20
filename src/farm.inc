// Worker-side collection. Queries never touch session or map pointers.
namespace farm {
static string fmt(double v){
 char buf[64];snprintf(buf,sizeof buf,"%.2f",v);return buf;
}
struct Candidate{
 int room=0,steps=-1;
 double gain=0,yield=0,confidence=0,availability=.5,score=0;
 string text;
};
struct Plan{
 vector<Candidate> choices;
 bool overlay=false,bestGear=false;
 int preview=0;
};
static string select_items(Database &d,const Event &e,string term,bool planner){
 auto db=d.db;
 d.exec("CREATE TEMP TABLE IF NOT EXISTS farm_pick(id INTEGER PRIMARY KEY,qty INTEGER,name TEXT,gain REAL); DELETE FROM farm_pick");
 string key=lower(term);
 bool wish=planner&&key=="wish",up=planner&&(key=="upgrades"||key=="best");
 bool filter=planner&&term.find_first_of("~=<>!")!=string::npos;
 bool numeric=integer_arg(term);
 vector<string> watched;
 if(wish){
  SQL q(db,"SELECT target FROM wishes WHERE actor=?");q.bind(1,e.actor);
  while(q.step())watched.push_back(lower(q.str()));
  if(watched.empty())return "Empty wishlist";
 }
 vector<Gear> gear;
 Weights w;
 if(up){
  gear=worn_gear(db,e);w=weights(db,e);
  if(gear.empty())return "View eq first to save identifiable equipment";
 }
 if(filter){
  auto err=item_search(db,term,true);
  if(!err.empty())return err.front();
 }
 if(numeric){
  Gear g;
  if(gear_lookup(db,term,true,g)!=1)return "Unknown item VNUM";
  if(gear_lookup(db,g.name,false,g)!=1)return "Ambiguous name. Use the name for combined observations";
  key=lower(g.name);
 }
 SQL items(db,"SELECT id,name FROM items");
 SQL add(db,"INSERT INTO farm_pick VALUES(?,?,?,?)");
 while(items.step()){
  string name=items.str(1);int qty=1,n=0,count=0;
  if(sscanf(name.c_str(),"(%d) %n",&count,&n)==1&&n>0&&count>0&&count<1000000){
   qty=count;name=trim(name.substr(n));
  }
  name=gear_name(name);auto text=lower(name);
  if(!wish&&!up&&!filter&&(numeric?text!=key:text.find(key)==string::npos))continue;
  double gain=0;
  if(wish||up||filter){
   Gear g;bool unique=gear_lookup(db,name,false,g)==1;
   if(wish){
    bool match=false;
    for(auto &target:watched)
     if(integer_arg(target)?unique&&g.v==atoll(target.c_str()):text.find(target)!=string::npos){match=true;break;}
    if(!match)continue;
   }else{
    if(!unique||!restriction(e,g).empty())continue;
    if(filter&&!d.run("SELECT 1 FROM farm_filter WHERE v=?",g.v))continue;
    if(up){
     Gear old;if(!baseline(gear,g,w,old))continue;
     gain=w.score(g)-w.score(old);if(gain<=0)continue;
    }
   }
  }
  add.bind(1,items.num());add.bind(2,qty);add.bind(3,name);
  sqlite3_bind_double(add.s,4,gain);add.step();
 }
 return d.run("SELECT count(*) FROM farm_pick")?"":"No matching locally observed items";
}

static vector<string> rates(Database &d,const Event &e,string term,bool zone,Plan &plan){
 bool here=false,qty=false;int minimum=zone?50:1,page=1;
 for(;;){
  auto pos=term.rfind(' ');if(pos==string::npos)break;
  auto opt=lower(term.substr(pos+1));
  if(opt=="here")here=true;
  else if(opt=="map"&&zone)plan.overlay=true;
  else if(opt=="sort=qty"||opt=="sort=rate")qty=opt=="sort=qty";
  else if(opt.rfind("min=",0)==0||opt.rfind("page=",0)==0){
   auto value=opt.substr(opt.find('=')+1);
   if(!integer_arg(value)||value.size()>7||atoi(value.c_str())<1)return {"Use a positive minimum or page"};
   if(opt[0]=='p')page=atoi(value.c_str());else minimum=atoi(value.c_str());
  }else break;
  term=trim(term.substr(0,pos));
 }
 if(term.empty())return {"item zone <name or vnum> [here] [min=50] [sort=qty] [page=1] [map] | item rate <name>"};
 if(here&&e.zone.empty())return {"Current zone unavailable"};
 auto error=select_items(d,e,term,false);
 if(!error.empty())return {error};
 // Aggregate kills separately. A kill with zero loot counts once, as does a
 // kill with many loot rows. Never join witnesses into either denominator.
 string group=zone?"m.zone":"m.id";
 string sql="WITH totals AS (SELECT "+group+" k,m.zone,"+(zone?"''":"m.name")+
  " mob,count(*) kills FROM kills x JOIN mobs m ON m.id=x.mob GROUP BY "+group+
  "), drops AS (SELECT "+group+" k,sum(p.qty) qty,count(DISTINCT l.death) hits,"
  "sum(CASE WHEN l.death IS NULL THEN p.qty ELSE 0 END) loose FROM farm_pick p JOIN loot l ON l.item=p.id "
  "JOIN mobs m ON m.id=l.mob GROUP BY "+group+
  ") SELECT zone,mob,kills,coalesce(qty,0),coalesce(hits,0),coalesce(loose,0),count(*) OVER() "
  "FROM totals LEFT JOIN drops USING(k) WHERE kills>=? AND (?='' OR zone=? COLLATE NOCASE) ";
 if(!zone)sql+="AND qty>0 ";
 sql+="ORDER BY "+string(qty?"coalesce(qty,0)":zone?"1.0*coalesce(qty,0)/kills":"1.0*hits/kills")+
  " DESC,kills DESC,zone,mob LIMIT 20 OFFSET ?";
 SQL q(d.db,sql.c_str());q.bind(1,minimum);q.bind(2,here?e.zone:"");q.bind(3,here?e.zone:"");q.bind(4,(page-1)*20);
 vector<string> rows;
 while(q.step()){
  if(rows.empty())rows.push_back(string(zone?"Zone | kills | drops | per 100 | kills/drop | unlinked":"Mob / zone | hits/kills | hit rate | drops | kills/drop | unlinked")+" | page "+to_string(page)+"/"+to_string((q.num(6)+19)/20));
  double k=q.num(2),a=q.num(3);
  string row=zone?q.str()+" | "+q.str(2)+" | "+q.str(3)+" | "+fmt(100*a/k):
    q.str(1)+" / "+q.str()+" | "+q.str(4)+"/"+q.str(2)+" | "+fmt(100*q.num(4)/k)+"% | "+q.str(3);
  rows.push_back(clean(row+" | "+(a?fmt(k/a):"-")+" | "+q.str(5)+(k<50?" | low sample":"")));
 }
 if(rows.empty())return {"No qualifying rows on this page. Minimum kills "+to_string(minimum)};
 if(plan.overlay){
  SQL dots(d.db,R"SQL(WITH zones AS (SELECT zone FROM kills k JOIN mobs m ON m.id=k.mob GROUP BY zone HAVING count(*)>=?)
   SELECT l.room,m.zone,sum(p.qty) FROM loot l JOIN farm_pick p ON p.id=l.item JOIN mobs m ON m.id=l.mob
   JOIN zones z ON z.zone=m.zone WHERE l.room>0 AND (?='' OR m.zone=?) GROUP BY l.room,m.zone ORDER BY sum(p.qty) DESC LIMIT 256)SQL");
  dots.bind(1,minimum);dots.bind(2,here?e.zone:"");dots.bind(3,here?e.zone:"");
  while(dots.step()){
   Candidate c;c.room=dots.num();c.text="Drops "+dots.str(2)+" / "+clean(dots.str(1));plan.choices.push_back(c);
  }
 }
 return rows;
}

static vector<string> collect(Database &d,const Event &e,string term,Plan &plan){
 if(term.rfind("preview ",0)==0){
  string rank=trim(term.substr(8));
  if(!integer_arg(rank)||rank.size()>2||atoi(rank.c_str())<1)return {"Use item farm preview <rank>"};
  plan.preview=atoi(rank.c_str());return {};
 }
 if(term.rfind("map ",0)==0){plan.overlay=true;term=trim(term.substr(4));}
 if(term.empty()||term=="help"||term=="preview"||term=="map")
  return {"item farm <name, vnum, filters, wish, upgrades or best> | item farm map <target> | item farm preview <rank>",
          "item farm zones <item> | route [1-6] | start | stop | sessions | daily | leaders | item streak <item> | item dry | item wish history"};
 plan.bestGear=lower(term)=="best";
 auto error=select_items(d,e,term,true);
 if(!error.empty())return {error};
 // Link to the kill room, not a corpse's possible later loot location.
 SQL q(d.db,R"SQL(WITH drops AS (
  SELECT k.mob,k.room,p.name,max(p.gain) gain,count(DISTINCT k.id) hits,sum(p.qty) qty
  FROM farm_pick p JOIN loot l ON l.item=p.id JOIN kills k ON k.id=l.death AND k.mob=l.mob
  WHERE k.room>0 GROUP BY k.mob,k.room,p.name COLLATE NOCASE),
 totals AS (SELECT k.mob,k.room,count(*) n,max(k.at) last FROM kills k GROUP BY k.mob,k.room)
 SELECT d.mob,d.room,d.name,d.gain,d.hits,d.qty,m.name,m.zone,t.n,t.last,
  (SELECT max(at) FROM sightings s WHERE s.mob=d.mob AND s.room=d.room AND s.kind IN ('here','combat') AND s.at>t.last),
  (SELECT group_concat(DISTINCT w.actor) FROM kills k JOIN witnesses w ON w.death=k.id
    WHERE k.room=d.room AND k.at>=? AND w.participant AND w.actor<>? COLLATE NOCASE)
 FROM drops d JOIN totals t USING(mob,room) JOIN mobs m ON m.id=d.mob
 ORDER BY d.gain DESC,1.0*d.hits/(t.n+5) DESC,d.hits DESC,d.room,d.name LIMIT 257)SQL");
 q.bind(1,e.at-120000);q.bind(2,e.actor);
 map<i64,respawn::Estimate> zone;
 while(q.step()){
  if(plan.choices.size()==256)break;
  Candidate c;c.room=q.num(1);
  double k=q.num(8),hits=q.num(4),gain=sqlite3_column_double(q.s,3);
  // Five extra misses in the ranking only temper one-off lucky drops.
  c.gain=gain;c.yield=hits/(k+5);c.confidence=min(1.,k/50);
  string state="unknown";
  if(q.num(10)>0){
   if(e.at-q.num(10)<=120000){state="recently seen";c.availability=1;}
   else state="stale sighting";
  }else if(e.at-q.num(9)<=respawn::day){
   auto r=respawn::intervals(d.db,q.num(),c.room,e.at);
   if(!r.period){
    if(!zone.count(q.num()))zone[q.num()]=respawn::intervals(d.db,q.num(),0,e.at);
    r=zone[q.num()];
   }
   auto left=q.num(9)+r.period-e.at;
   if(r.period&&left>0){state="est. "+respawn::duration(left);c.availability=0;}
   else if(r.period&&-left<=r.period){state="est. ready";c.availability=.9;}
  }
  c.text=q.str(6)+" / "+q.str(7)+" | "+q.str(2)+" | "+q.str(4)+"/"+q.str(8)+" hits "+fmt(100*hits/k)+"% | "+q.str(5)+" drops | "+state;
  if(gain>0)c.text+=" | gear +"+fmt(gain);
  if(!q.str(11).empty())c.text+=" | recent fighters "+q.str(11);
  plan.choices.push_back(std::move(c));
 }
 if(plan.choices.empty())return {"No linked kill locations. Try item drops or mob item for observed loot"};
 return {};
}
// One weighted traversal on the mapper thread for all candidate rooms.
// Use the same edge exclusions and costs as the existing safe preview.
static void rank(session *s,Plan &plan,vector<int> &rooms,vector<string> &rows){
 rooms.clear();
 if(plan.choices.empty())return;
 int from=farm_origin(s);
 using Node=pair<double,int>;
 priority_queue<Node,vector<Node>,greater<Node>> todo;
 unordered_map<int,pair<double,int>> best;
 unordered_map<int,int> steps;
 set<int> pending;
 for(auto &c:plan.choices)pending.insert(c.room);
 if(from>0){best[from]={0,0};todo.push({0,from});}
 while(!todo.empty()&&!pending.empty()){
  auto [cost,id]=todo.top();todo.pop();
  if(cost!=best[id].first)continue;
  int hops=best[id].second;
  if(pending.erase(id)&&!(db_marker(s,id)&2))steps[id]=hops;
  int next;double w;void *edge=nullptr;
  while((edge=route_edge(s,id,edge,&next,&w))){
   double d=cost+w;
   if(!best.count(next)||best[next].first>d){
    best[next]={d,hops+1};todo.push({d,next});
   }
  }
 }
 double maxGain=0;
 for(auto &c:plan.choices)maxGain=max(maxGain,c.gain);
 for(auto &c:plan.choices){
  if(steps.count(c.room))c.steps=steps[c.room];
  double proximity=c.steps<0?0:10./(10+c.steps);
  c.score=40*c.yield+25*proximity+20*c.availability+15*c.confidence;
  if(plan.bestGear&&maxGain>0)c.score=c.score*.5+50*c.gain/maxGain;
 }
 stable_sort(plan.choices.begin(),plan.choices.end(),[](auto &a,auto &b){
  if((a.steps<0)!=(b.steps<0))return a.steps>=0;
  return a.score>b.score;
 });
 rows.push_back("Rank | room | route | score | mob / zone | item | linked kills | availability");
 for(auto &c:plan.choices){
  if(rooms.size()==15)break;
  string route=c.steps>=0?to_string(c.steps)+" steps":from<=0?"no map":(db_marker(s,c.room)&2)?"danger":"no safe route";
  rooms.push_back(c.room);
  auto party=party_label(s,c.room);
  rows.push_back(clean(to_string(rooms.size())+". ["+to_string(c.room)+"] "+route+" | "+fmt(c.score)+" | "+c.text+(party?" | party "+string(party):"")));
 }
 if(plan.choices.size()>15)rows.push_back("Top 15 from "+to_string(plan.choices.size())+" candidates (limit 256). Narrow the search for more detail");
}
}
