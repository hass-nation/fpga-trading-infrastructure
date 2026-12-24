#include "durable_exchange.hpp"
#include <sys/wait.h>
using namespace trading;
namespace {
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
template<class F>void rejects(F f){bool bad=false;try{f();}catch(const std::exception&){bad=true;}require(bad,"expected rejection");}
struct Temp{std::filesystem::path path;Temp(){char p[]="/tmp/client-checkpoint-XXXXXX";require(::mkdtemp(p),"mkdtemp");path=p;}~Temp(){std::error_code ec;std::filesystem::remove_all(path,ec);}};
const std::map<InstrumentId,Value> positions{{7,10}};
const VenueGenesis genesis{{1},{{{1,7},{},{}}},{{{1,7},{1,100,200,900,exchange::Side::buy}}}};
ExecutionOrder order(std::size_t i){return {1000+i,1,7,ExecutionSide::sell,100,2};}
void populate(DurableClient& c,DurableVenue& v){
 for(std::size_t i=0;i<20;++i){
  require(c.record_intent(order(i)),"new intent");
  auto r=v.submit(order(i),i%5==0);
  for(const auto& n:r.response.notices)c.receive(n,100+i);
 }
 // Persist a partial response and an intent never submitted.
 c.record_intent(order(20));auto r=v.submit(order(20));c.receive(r.response.notices.front(),200);
 c.record_intent(order(21));
}
void restart(){
 Temp tmp;auto ip=tmp.path/"intents",fp=tmp.path/"feedback",vp=tmp.path/"venue";
 std::vector<SequencedFeedback> before;
 {
  DurableClient c(ip,fp,&positions);DurableVenue v(vp,&genesis);populate(c,v);
  before=load_feedback_journal(fp);auto size=c.feedback_bytes();
  require(c.checkpoint()&&c.feedback_bytes()<size&&c.checkpointed_feedback()==before.size(),"compaction");
  require(load_feedback_journal(fp)==before&&!c.checkpoint(),"exact checkpoint");
 }
 {
  DurableClient c(ip,fp);DurableVenue v(vp);
  require(c.orders().size()==22&&c.accepted()==before.size()&&c.tracker().position(7)==-22,"restart state");
  require(c.tracker().remaining(order(20).client_order_id)==2,"pending fill missing");
  c.reconcile(v,500);
  require(c.tracker().position(7)==-26&&v.command_count()==22,"reconcile");
  require(c.duplicates()==before.size(),"dedup count");
  auto after=load_feedback_journal(fp);
  require(after.size()==before.size()+3&&std::equal(before.begin(),before.end(),after.begin()),"tail feedback");
  require(c.checkpoint()&&load_feedback_journal(fp)==after,"repeat checkpoint");
 }
 {
  DurableClient c(ip,fp);DurableVenue v(vp);c.reconcile(v,600);
  require(c.tracker().position(7)==-26&&c.duplicates()==c.accepted(),"repeated reconciliation");
  require(c.tracker().fills().front().received_ns==101,"original feedback time");
  auto n=v.submit(order(1)).response.notices.front();n.accepted=!n.accepted;
  rejects([&]{c.receive(n,700);});require(!c.healthy(),"conflicting identity");
 }
}
void crash(){
 Temp tmp;
 for(auto stage:{JournalStage::written,JournalStage::synced,JournalStage::renamed}){
  auto base=tmp.path/std::to_string(static_cast<int>(stage));std::filesystem::create_directory(base);
  auto ip=base/"intents",fp=base/"feedback",vp=base/"venue";
  std::vector<SequencedFeedback> before;
  {DurableClient c(ip,fp,&positions);DurableVenue v(vp,&genesis);populate(c,v);before=load_feedback_journal(fp);}
  auto child=::fork();require(child>=0,"fork");
  if(child==0){
   try{DurableClient c(ip,fp);
    if(stage==JournalStage::written)c.checkpoint([](JournalStage s){if(s==JournalStage::written)::_exit(42);});
    if(stage==JournalStage::synced)c.checkpoint([](JournalStage s){if(s==JournalStage::synced)::_exit(42);});
    if(stage==JournalStage::renamed)c.checkpoint([](JournalStage s){if(s==JournalStage::renamed)::_exit(42);});
   }catch(...){::_exit(43);}::_exit(44);
  }
  int status=0;require(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==42,"crash boundary");
  DurableClient c(ip,fp);DurableVenue v(vp);
  require(load_feedback_journal(fp)==before,"crash changed feedback");
  require(c.checkpointed_feedback()==(stage==JournalStage::renamed?before.size():0),"generation");
  c.reconcile(v,500);require(c.tracker().position(7)==-26,"crash reconciliation");
 }
}
void integrity(){
 Temp tmp;auto ip=tmp.path/"intents",fp=tmp.path/"feedback",vp=tmp.path/"venue";
 {
  DurableClient c(ip,fp,&positions);DurableVenue v(vp,&genesis);populate(c,v);c.checkpoint();
  c.reconcile(v,500);
 }
 const auto pristine=read_feedback_bytes(fp);
 const auto prefix=feedback_checkpoint_header+37*packed_feedback_size;
 require(pristine.size()==prefix+3*54,"fixture size");
 for(std::size_t n=1;n<54;++n){
  std::ofstream out(fp,std::ios::binary|std::ios::trunc);
  out.write(reinterpret_cast<const char*>(pristine.data()),prefix+2*54+n);out.close();
  rejects([&]{DurableClient c(ip,fp);});
  DurableClient c(ip,fp,nullptr,JournalTailPolicy::truncate_partial);
  require(c.accepted()==39,"partial suffix repair");
 }
 for(auto n:{std::size_t{1},std::size_t{23},prefix-1}){
  std::ofstream out(fp,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(pristine.data()),n);out.close();
  rejects([&]{DurableClient c(ip,fp,nullptr,JournalTailPolicy::truncate_partial);});
 }
 for(auto n:{std::size_t{9},std::size_t{25},prefix+10}){
  auto corrupt=pristine;corrupt[n]^=0x80;
  std::ofstream out(fp,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(corrupt.data()),corrupt.size());out.close();
  rejects([&]{DurableClient c(ip,fp,nullptr,JournalTailPolicy::truncate_partial);});
 }
}
}
int main(){restart();crash();integrity();}
