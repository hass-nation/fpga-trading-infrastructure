#include "durable_exchange.hpp"
#include <sys/wait.h>
#include <iostream>
using namespace trading;
namespace {
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
template<class F>void rejects(F f){bool bad=false;try{f();}catch(const std::exception&){bad=true;}require(bad,"expected rejection");}
struct Temp{std::filesystem::path path;Temp(){char p[]="/tmp/retention-XXXXXX";require(::mkdtemp(p),"mkdtemp");path=p;}~Temp(){std::error_code ec;std::filesystem::remove_all(path,ec);}};
const std::map<InstrumentId,Value> positions{{7,0}};
const VenueGenesis genesis{{1},{{{1,7},{},{}}},{{{1,7},{1,100,1000,900,exchange::Side::buy}}}};
ExecutionOrder order(std::uint64_t id){return {id,1,7,ExecutionSide::sell,100,1};}
void send(DurableClient& c,DurableVenue& v,std::uint64_t id,bool reject=false){
 c.record_intent(order(id));auto result=v.submit(order(id),reject);
 for(const auto& n:result.response.notices)c.receive(n,id);
}
void interleaved(){
 Temp tmp;auto ip=tmp.path/"intents",fp=tmp.path/"feedback",vp=tmp.path/"venue";
 std::vector<ExecutionNotice> retained,old;
 {
  DurableVenue v(vp,&genesis);DurableClient c(ip,fp,&positions);
  send(c,v,1003);send(c,v,1001);send(c,v,1004);send(c,v,1002,true);
  retained=v.submit(order(1004)).response.notices;old=v.submit(order(1001)).response.notices;
  c.record_intent(order(1005));
  rejects([&]{c.retire_through(v,1005);});
  require(v.command_count()==4&&c.retired_through()==0,"unresolved intent retirement");
  c.retire_through(v,1002);
  require(v.command_count()==2&&c.retired_through()==1002&&v.retired_through()==1002,"retirement");
  rejects([&]{v.submit(order(1001));});rejects([&]{c.record_intent(order(1000));});
  require(!c.receive(old.front(),9000),"retired duplicate");
  auto fabricated=old.front();fabricated.message_id=9999;
  rejects([&]{c.receive(fabricated,9000);});
  c.checkpoint();v.checkpoint();
 }
 {
  DurableVenue v(vp);DurableClient c(ip,fp);
  require(v.replayed_commands()==0&&v.command_count()==2&&v.retired_through()==1002,"checkpoint watermark");
  require(v.submit(order(1004)).response.notices==retained,"retained exact response");
  c.reconcile(v,8000);
  auto response=v.submit(order(1005)).response.notices;
  require(response.front().message_id==8&&c.tracker().position(7)==-4,"next message and position");
  c.retire_through(v,1005);require(v.command_count()==0,"all retired");
  v.checkpoint();
 }
 {
  DurableVenue v(vp);DurableClient c(ip,fp);c.reconcile(v,9000);
  send(c,v,1006);require(v.submit(order(1006)).response.notices.front().message_id==10,"empty cache next ID");
  require(c.tracker().position(7)==-5,"empty cache recovery");
  rejects([&]{v.submit(order(1004));});
 }
}
void crash(){
 Temp tmp;
 for(int boundary=0;boundary<4;++boundary){
  auto dir=tmp.path/std::to_string(boundary);std::filesystem::create_directory(dir);
  auto ip=dir/"intents",fp=dir/"feedback",vp=dir/"venue";
  {DurableClient c(ip,fp,&positions);DurableVenue v(vp,&genesis);send(c,v,1001);send(c,v,1002);}
  auto child=::fork();require(child>=0,"fork");
  if(child==0){
   try{DurableClient c(ip,fp);DurableVenue v(vp);
    auto written=[](JournalStage s){if(s==JournalStage::written)::_exit(42);};
    auto synced=[](JournalStage s){if(s==JournalStage::synced)::_exit(42);};
    c.retire_through(v,1001,boundary==0?written:boundary==1?synced:journal_noop,
                           boundary==2?written:boundary==3?synced:journal_noop);
   }catch(...){::_exit(43);}::_exit(44);
  }
  int status=0;require(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==42,"crash stage");
  DurableClient c(ip,fp);DurableVenue v(vp);
  require(c.retired_through()==1001,"client promise lost");
  c.reconcile(v,5000);require(v.retired_through()==1001&&v.command_count()==1&&c.tracker().position(7)==-2,"crash repair");
  rejects([&]{v.submit(order(1001));});
 }
}
void missing_feedback(){
 Temp tmp;auto ip=tmp.path/"intents",fp=tmp.path/"feedback",vp=tmp.path/"venue";
 {
  DurableClient c(ip,fp,&positions);DurableVenue v(vp,&genesis);
  c.record_intent(order(1001));auto r=v.submit(order(1001));c.receive(r.response.notices.front(),10);
  rejects([&]{c.retire_through(v,1001);});
  c.reconcile(v,20);c.retire_through(v,1001);
 }
 std::filesystem::resize_file(fp,54);
 rejects([&]{DurableClient c(ip,fp,nullptr,JournalTailPolicy::truncate_partial);});
}
void compaction(){
 Temp tmp;auto ip=tmp.path/"intents",fp=tmp.path/"feedback",vp=tmp.path/"venue";
 {DurableClient c(ip,fp,&positions);DurableVenue v(vp,&genesis);
  for(std::uint64_t i=1000;i<1128;++i)send(c,v,i);
  v.checkpoint();auto bytes=v.log_bytes();c.retire_through(v,1127);v.checkpoint();
  require(v.log_bytes()<bytes/4&&v.command_count()==0&&c.tracker().position(7)==-128,"retired cache compaction");
  std::cout<<"128-command checkpoint bytes: "<<bytes<<" -> "<<v.log_bytes()<<'\n';
 }
 {DurableClient c(ip,fp);DurableVenue v(vp);c.reconcile(v,4000);
  require(v.command_count()==0&&c.tracker().position(7)==-128,"retired restart");
  send(c,v,1128);require(v.submit(order(1128)).response.notices.front().message_id==257,"message continuity");}
}
}
int main(){interleaved();crash();missing_feedback();compaction();}
