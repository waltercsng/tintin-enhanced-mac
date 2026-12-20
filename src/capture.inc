// Collect only complete, bounded displays. No requests or timers send game input.
static void capture(session *s,Client &c,const string &line,bool prompt){
 auto &b=c.capture;
 if(line=="You are using:"||line=="You are carrying:"){
  b=context(s,c);b.kind=line=="You are using:"?"gear":"inventory";return;
 }
 if(b.kind.empty())return;
 if(now()-b.at>5000||line.size()>500||b.snapshot.size()>1000){b=Event{};return;}
 bool done=false;
 if(b.kind=="gear"){
  int worn=-1,slots=-1;
  if(sscanf(line.c_str(),"You are wearing [%d] out of [%d] possible eq slots.",&worn,&slots)==2||
     sscanf(line.c_str(),"You have absorbed [%d] out of [%d] possible eq slots.",&worn,&slots)==2){
   if(worn<0||slots<worn||size_t(worn)!=b.snapshot.size()){b=Event{};return;}
   done=true;
  }else if(!line.empty()&&line.front()=='<'&&line.find('>')!=string::npos){
   auto end=line.find('>');
   string name=gear_name(trim(line.substr(end+1)));
   if(!name.empty())b.snapshot.push_back({clean(line.substr(1,end-1)),name,1});
  }else if(prompt)b=Event{};
 }else{
  if(line=="Nothing."){b.snapshot.clear();done=true;}
  else if((!line.empty()&&line.front()=='<'&&line.back()=='>'&&(line.find(':')!=string::npos||line.find("H ")!=string::npos))){
   if(b.snapshot.empty()){b=Event{};return;}
   done=true;
  }else if(prompt&&!line.empty()){b=Event{};return;}
  else if(!line.empty()&&line.find("toss-up")==string::npos){
   // Treat interleaved chat, combat and other prose as an interrupted display.
   if(line.rfind("[AUTOLOOT]",0)==0||line.front()=='<'||
      line.find(" tells ")!=string::npos||line.find(" says")!=string::npos||
      line.find(" group-say")!=string::npos||line.find(" gossips")!=string::npos||
      line.rfind("You ",0)==0||line.find(": ")!=string::npos||
      line.back()=='!'||line.back()=='.'||line.back()=='?'){
    b=Event{};return;
   }
   string name=line;
   int qty=1,used=0;
   if(sscanf(name.c_str(),"(%d) %n",&qty,&used)==1&&used>0&&qty>0)name=trim(name.substr(used));
   else qty=1;
   for(string prefix:{"↑ ","↓ ","↔ ","! ","x "})if(name.rfind(prefix,0)==0)name=trim(name.substr(prefix.size()));
   name=gear_name(name);
   if(!name.empty())b.snapshot.push_back({"",name,qty});
  }
 }
 if(done){
  if(b.actor==context(s,c).actor&&!worker().submit(std::move(b)))c.overflow=true;
  b=Event{};
 }
}
