// Launch only the installed sibling helper, with no shell or inherited game sockets.
static string launch_catalog(const string &path,bool manual){
 if(getenv("TT_CATALOG_OFFLINE"))return "Catalogue offline";
 char exe[PATH_MAX];uint32_t size=sizeof(exe);
 if(_NSGetExecutablePath(exe,&size))return "Cannot locate catalogue helper";
 string script=fs::canonical(exe).parent_path()/"catalog.py";
 if(access(script.c_str(),R_OK))return "Missing catalog.py";
 vector<string> args={"/usr/bin/python3","-I",script,fs::absolute(path).string(),manual?"manual":"daily"};
 vector<char*> argv;
 for(auto &a:args)argv.push_back(a.data());
 argv.push_back(nullptr);
 posix_spawnattr_t attr;
 if(posix_spawnattr_init(&attr))return "Cannot initialize catalogue sync";
 pid_t pid;
 char env[]="PATH=/usr/bin:/bin";char *envp[]={env,nullptr};
 int rc=posix_spawnattr_setflags(&attr,POSIX_SPAWN_CLOEXEC_DEFAULT|POSIX_SPAWN_SETPGROUP);
 if(!rc)rc=posix_spawn(&pid,argv[0],nullptr,&attr,argv.data(),envp);
 posix_spawnattr_destroy(&attr);
 if(rc)return "Cannot launch catalogue sync";
 thread([pid]{while(waitpid(pid,nullptr,0)<0&&errno==EINTR){}}).detach();
 return "Catalogue refresh requested. Check item status";
}

// Resolve aliases to Phase 4 field names. Field names and values are bound as data.
static string item_field(string key){
 static const map<string,string> aliases={
  {"fs","affects.FIGHTSPEED"},{"hr","affects.HITROLL"},{"dr","affects.DAMROLL"},
  {"hp","affects.MAXHIT"},{"mana","affects.MAXMANA"},{"move","affects.MAXMOVE"},
  {"remort","min_remorts"},{"rmt","min_remorts"},{"avg","damage_average"},
  {"type","item_type"},{"weapon","weapon_type"},{"name","short_description"},
  {"source","dropped"},{"value","retail_value"},{"ac","ac_apply"}
 };
 auto a=aliases.find(key);
 if(a!=aliases.end())return a->second;
 static const set<string> scalar={"vnum","min_remorts","weight","damage_average","ac_apply",
  "score","container_size","damage_dice_num","damage_dice_size","retail_value","area",
  "loads_zone","specproc","short","short_description","trigger","item_type","weapon_type",
  "knowledge","damage_dice","dropped"};
 if(scalar.count(key)||key.find("_str")!=string::npos)return key;
 auto dot=key.find('.');
 string group=dot==string::npos?"affects":key.substr(0,dot);
 string stat=dot==string::npos?key:key.substr(dot+1);
 for(char &ch:stat)ch=toupper((unsigned char)ch);
 return group+"."+stat;
}

// SQLite versions may quote the underscore in json_tree paths.
static string alternate_field(const string &field){
 if(field.rfind("extra_flags.",0)==0)return R"("extra_flags".)"+field.substr(12);
 return field;
}

static bool item_number(const string &s){
 size_t i=0,digits=0;
 if(!s.empty()&&(s[0]=='-'||s[0]=='+'))i++;
 bool point=false;
 for(;i<s.size();i++){
  if(s[i]=='.'&&!point){point=true;continue;}
  if(s[i]<'0'||s[i]>'9')return false;
  digits++;
 }
 return digits>0&&digits<=15;
}

static vector<string> item_search(sqlite3 *db,string input,bool farm=false){
 const vector<string> help={
  "item find fs<=-10 slot=wield dr>=5 | item find ring sort=fs page=2",
  "Combine name fragments and field tests (= != < <= > >= ~). Use ~ for contains.",
  "type slot class flag ability skill area source weapon rmt avg weight hp mana hr dr fs",
  "item fields <fragment> | item info <vnum> | mob item <name> for observed drops"
 };
 if(input.empty()||input=="help")return help;
 if(input.size()>400)return {"Search too long"};
 vector<string> args,terms;
 auto param=[&](string value){args.push_back(value);return "?"+to_string(args.size());};
 string token;
 bool quoted=false;
 for(char c:input){
  if(c=='"')quoted=!quoted;
  else if(isspace((unsigned char)c)&&!quoted){
   if(!token.empty())terms.push_back(token);
   token.clear();
  }else token+=c;
 }
 if(quoted)return {"Close the double quote"};
 if(!token.empty())terms.push_back(token);
 if(terms.empty()||terms.size()>12)return {"Use 1 to 12 search terms"};
 string where="c.active=1",sort;
 int page=1;
 bool fs=false;
 static const map<string,string> groups={{"slot","worn"},{"class","classes"},{"flag","extra_flags"},
  {"ability","abilities"},{"skill","skills"}};
 for(auto &word:terms){
  auto pos=word.find_first_of("=!<>~");
  if(pos==string::npos){
   where+=" AND instr(lower(c.name),lower("+param(word)+"))";
   continue;
  }
  string key=lower(word.substr(0,pos)),op=word.substr(pos,1);
  if(pos+1<word.size()&&word[pos+1]=='=')op+="=";
  string val=word.substr(pos+op.size());
  if(key.empty()||val.empty()||op=="!"||op=="=="||op=="~=")return {"Invalid filter. Try item find help"};
  if(key=="page"&&op=="="){
   if(val.size()>5||val.find_first_not_of("0123456789")!=string::npos||stoi(val)<1)
    return {"Use page=1 or higher"};
   page=stoi(val);continue;
  }
  if(key=="sort"&&op=="="){sort=lower(val);continue;}
  auto group=groups.find(key);
  bool exclude=false;
  if(group!=groups.end()){
   if(op!="="&&op!="!=")return {"Use = or != for membership"};
   exclude=op=="!=";
   key=group->second+"."+lower(val);val="0";op="!=";
  }
  string field=item_field(key);
  fs|=field=="affects.FIGHTSPEED";
  SQL known(db,"SELECT 1 FROM attributes WHERE field IN (?,?) LIMIT 1");
  known.bind(1,field);known.bind(2,alternate_field(field));
  if(!known.step())return {"Unknown field or option "+clean(field)+". Try item fields"};
  string fields=param(field);
  fields+=","+param(alternate_field(field));
  string test;
  if(op=="~")test="instr(lower(value),lower("+param(val)+"))";
  else if(item_number(val)){
   test="typeof(value) IN ('integer','real') AND value"+op+"CAST("+param(val)+" AS REAL)";
  }else if(op=="="||op=="!=")test="value COLLATE NOCASE "+op+param(val);
  else return {"Expected a number for "+clean(key)};
  where+=string(" AND c.v ")+(exclude?"NOT IN":"IN")+
   " (SELECT v FROM attributes WHERE field IN ("+fields+") AND "+test+")";
 }
 if(farm){
  if(!sort.empty()||page!=1)return {"Farming ranks all eligible matches. Remove sort and page"};
  SQL create(db,"CREATE TEMP TABLE IF NOT EXISTS farm_filter(v INTEGER PRIMARY KEY)");create.step();
  SQL clear(db,"DELETE FROM farm_filter");clear.step();
  SQL match(db,("INSERT INTO farm_filter SELECT c.v FROM catalog c WHERE "+where).c_str());
  for(size_t i=0;i<args.size();i++)match.bind(i+1,args[i]);
  match.step();return {};
 }
 if(sort.empty())sort=fs?"fs":"vnum";
 bool desc=sort.front()=='-';
 if(desc)sort.erase(0,1);
 string order;
 if(sort=="name")order="c.name";
 else if(sort=="vnum")order="c.v";
 else{
  string field=item_field(sort);
  SQL known(db,"SELECT 1 FROM attributes WHERE field IN (?,?) LIMIT 1");
  known.bind(1,field);known.bind(2,alternate_field(field));
  if(!known.step())return {"Unknown sort field "+clean(sort)};
  string fields=param(field);
  fields+=","+param(alternate_field(field));
  order="(SELECT min(value) FROM attributes WHERE v=c.v AND field IN ("+fields+"))";
 }
 string sql="SELECT c.v,c.name,"+order+" AS ranked,count(*) OVER() FROM catalog c WHERE "+
  where+" ORDER BY ranked "+(desc?"DESC":"ASC")+" NULLS LAST,c.v LIMIT 10 OFFSET "+to_string((page-1)*10);
 SQL q(db,sql.c_str());
 for(size_t i=0;i<args.size();i++)q.bind(i+1,args[i]);
 SQL detail(db,"SELECT json_extract(raw,'$.item_type'),json_extract(raw,'$.worn_str'),json_extract(raw,'$.min_remorts'),json_extract(raw,'$.affects.FIGHTSPEED'),json_extract(raw,'$.affects_str') FROM catalog WHERE v=?");
 vector<string> rows;
 while(q.step()){
  if(rows.empty())rows.push_back(q.str(3)+" matches | page "+to_string(page)+"/"+to_string((q.num(3)+9)/10)+" | sorted by "+(desc?"-":"")+clean(sort));
  detail.bind(1,q.num());if(!detail.step())continue;
  string rank=sort=="vnum"||sort=="name"||sort=="fs"?"":" | "+sort+" "+(q.str(2).empty()?"-":q.str(2));
  rows.push_back(clean(q.str()+" "+q.str(1)+" | FS "+(detail.str(3).empty()?"-":detail.str(3))+rank+
   " | "+detail.str()+" "+detail.str(1)+" | Rmt "+detail.str(2)+" | "+detail.str(4)));
  sqlite3_reset(detail.s);
 }
 if(rows.empty())rows.push_back(page==1?"No matching items":"No results on this page");
 return rows;
}

static vector<string> catalog_query(sqlite3 *db,const Event &e,string term){
 auto pos=term.find(' ');
 auto op=lower(term.substr(0,pos));
 if(op=="wish"||op=="alerts"||op=="weights"||op=="gear"||op=="inventory"||op=="owned"||op=="upgrades"||op=="compare")
  return gear_command(db,e,op,pos==string::npos?"":trim(term.substr(pos+1)));
 if(op=="find"||op=="search"||op=="fields"){
  string text=pos==string::npos?"":trim(term.substr(pos+1));
  if(op!="fields"&&(text.empty()||text=="help"))return item_search(db,"");
  SQL ready(db,"SELECT success FROM catalog_sync");
  if(!ready.step()||!ready.num())return {"Catalogue unavailable. Check item status"};
  if(op!="fields")return item_search(db,text);
  SQL fields(db,"SELECT DISTINCT replace(field,char(34),'') FROM attributes WHERE instr(lower(field),lower(?)) ORDER BY field LIMIT 21");
  fields.bind(1,text);
  vector<string> rows;
  while(fields.step())rows.push_back(clean(fields.str()));
  if(rows.size()==21)rows.back()="More fields available. Narrow the fragment";
  if(rows.empty())rows.push_back("No matching fields");
  return rows;
 }
 if(op=="drops"){
  string key=pos==string::npos?"":trim(term.substr(pos+1));
  if(key.empty()||(key!="-1"&&key.find_first_not_of("0123456789")!=string::npos))
   return {"Use item drops <item vnum>"};
  SQL item(db,"SELECT name,(SELECT count(*) FROM catalog b WHERE b.active AND b.name=a.name) FROM catalog a WHERE active AND v=?");
  item.bind(1,key);
  if(!item.step())return {"Unknown item vnum. Check item status"};
  if(item.num(1)>1)return {"Ambiguous name. Local drops cannot identify this vnum. Try mob item "+clean(item.str())};
  SQL drops(db,R"SQL(SELECT m.name,m.zone,l.room,count(*),count(l.death)
    FROM items i JOIN loot l ON i.id=l.item JOIN mobs m ON l.mob=m.id
    WHERE i.name=? GROUP BY l.mob,l.room ORDER BY max(l.at) DESC LIMIT 15)SQL");
  drops.bind(1,item.str());
  vector<string> rows;
  while(drops.step())rows.push_back(clean(drops.str()+" | "+drops.str(1)+" | room "+drops.str(2)+" | drops "+drops.str(3)+" | linked "+drops.str(4)));
  if(rows.empty())rows.push_back("No locally observed drops");
  return rows;
 }
 if(op=="sync")return {launch_catalog(e.path,true)};
 if(op=="status"){
  SQL q(db,R"SQL(SELECT state,coalesce(datetime(nullif(success,0),'unixepoch','localtime'),'never'),
   changed,retired,(SELECT count(*) FROM catalog WHERE active) FROM catalog_sync)SQL");
  q.step();
  string state=q.str();
  if(state=="running"){
   SQL age(db,"SELECT strftime('%s','now')-attempt FROM catalog_sync");if(age.step()&&age.num()>=300)state="interrupted";
  }
  return {"Catalogue "+state+" | "+q.str(4)+" active | last success "+q.str(1)+" | "+q.str(2)+" changed | "+q.str(3)+" retired"};
 }
 vector<string> out;
 if(op=="unknown"||op=="ambiguous"){
  SQL ready(db,"SELECT success FROM catalog_sync");
  if(!ready.step()||!ready.num())return {"Catalogue unavailable. Check item status"};
  SQL q(db,"SELECT name,matches FROM catalog_matches WHERE (matches=0 AND ?=0) OR (matches>1 AND ?=1) ORDER BY id DESC LIMIT 15");
  q.bind(1,op=="ambiguous");q.bind(2,op=="ambiguous");
  while(q.step())out.push_back(clean(q.str())+" | "+q.str(1)+" catalogue matches");
 }else if(op=="info"&&pos!=string::npos){
  string key=trim(term.substr(pos+1));
  bool number=key=="-1"||(!key.empty()&&key.find_first_not_of("0123456789")==string::npos);
  SQL q(db,R"SQL(SELECT v,name,json_extract(raw,'$.item_type'),json_extract(raw,'$.affects.FIGHTSPEED'),
   json_extract(raw,'$.affects_str'),json_extract(raw,'$.dropped'),count(*) OVER()
   FROM catalog WHERE active AND ((? AND v=?) OR (? AND name=?)) ORDER BY v LIMIT 12)SQL");
  q.bind(1,number);q.bind(2,key);q.bind(3,!number);q.bind(4,key);
  while(q.step()){
   if(out.empty()&&q.num(6)>1)out.push_back("Ambiguous name | "+q.str(6)+" matches. Specify a vnum");
   string line=q.str()+" "+q.str(1);
   if(q.num(6)==1)line+=" | "+q.str(2)+" | FS "+(q.str(3).empty()?"-":q.str(3))+" | "+q.str(4)+" | web sources "+q.str(5);
   out.push_back(clean(line));
  }
 }else return {"item zone | rate | farm | wish | alerts | compare | upgrades | weights | gear | inventory | owned | find help | map | fields | drops <vnum> | status | sync | info <vnum or exact name> | unknown | ambiguous"};
 if(out.empty())out.push_back("No matches. Check item status");
 return out;
}
