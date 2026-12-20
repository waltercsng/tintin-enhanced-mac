// Doors are observations, separate from route topology and conflict history.
int door_get(session *s,int id,int dir){
 auto it=stores.find(s);
 if(it==stores.end()||it->second->temporary||dir<0||dir>=6)return 0;
 auto &m=*it->second;
 auto row=m.doors.find(id);
 return row==m.doors.end()?0:row->second[dir];
}
void door_save(session *s,int id,int dir,int state,int reverse){
 auto it=stores.find(s);
 if(it==stores.end()||dir<0||dir>=6||state<1||state>4)return;
 auto &m=*it->second;
 if(!m.db||m.temporary||id<=0||id>=m.size)return;
 if(door_get(s,id,dir)==state&&(!reverse||door_get(s,reverse,dir^1)==state))return;
 try{
  SQL put(m.db,"INSERT OR REPLACE INTO doors(room,dir,state) SELECT ?,?,? UNION ALL SELECT ?,?,? WHERE ?>0");
  put.bind(1,id);put.bind(2,dir);put.bind(3,state);
  put.bind(4,reverse);put.bind(5,dir^1);put.bind(6,state);put.bind(7,reverse);
  put.step();
  m.doors[id][dir]=state;
  if(reverse)m.doors[reverse][dir^1]=state;
  party_redraw(s);
 }catch(const exception &e){db_message(s,"Could not save door state.");}
}

const char *door_word(session *s,int id,int d,const char *word){
 auto it=stores.find(s);
 if(it==stores.end()||!it->second->db||it->second->temporary)return "";
 auto &m=*it->second;
 auto key=make_pair(id,d);
 auto found=m.doorWords.find(key);
 if(!word||!*word||strlen(word)>23||strspn(word,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")!=strlen(word))
  return found==m.doorWords.end()?"":found->second.c_str();
 if(found!=m.doorWords.end()&&found->second==word)return found->second.c_str();
 try{
  SQL q(m.db,"INSERT OR REPLACE INTO door_words VALUES(?,?,?)");
  q.bind(1,id);q.bind(2,d);q.bind(3,word);q.step();
  m.doorWords[key]=word;
 }catch(const exception &e){db_message(s,"Could not save door keyword.");}
 return word;
}
