#include "durable_exchange.hpp"
#include <sys/wait.h>
#include <string_view>
using namespace trading;
namespace {
void require(bool v,std::string_view m){if(!v)throw std::runtime_error(std::string(m));}
template<class F>void rejects(F f){bool bad=false;try{f();}catch(const std::exception&){bad=true;}require(bad,"expected rejection");}
struct Temp{std::filesystem::path path;Temp(){char p[]="/tmp/venue-checkpoint-XXXXXX";require(::mkdtemp(p),"mkdtemp");path=p;}~Temp(){std::error_code ec;std::filesystem::remove_all(path,ec);}};
const VenueGenesis genesis{{1,2,3},
 {{{1,7},{1,1,exchange::SelfTradePolicy::allow},{}},{{2,7},{},{}}},
 {{{1,7},{101,99,4,900,exchange::Side::buy}},{{1,7},{102,99,6,900,exchange::Side::buy}},
  {{1,7},{103,98,20,900,exchange::Side::buy}},{{2,7},{104,105,20,900,exchange::Side::sell}}}};
void book_snapshot(){
 exchange::Book original({1,1,exchange::SelfTradePolicy::allow});
 original.submit_order({1,100,2,1,exchange::Side::buy});
 original.submit_order({2,100,2,2,exchange::Side::buy});
 original.amend_order(1,100,3); // ID 1 moves behind ID 2.
 original.submit_order({3,99,1,3,exchange::Side::buy});original.cancel(3);
 auto snapshot=original.snapshot();exchange::Book restored({1,1,exchange::SelfTradePolicy::allow});
 restored.restore(snapshot);
 auto result=restored.submit_order({4,100,4,4,exchange::Side::sell});
 require(result.fills.size()==2&&result.fills[0].maker==2&&result.fills[1].maker==1,"snapshot lost FIFO");
 rejects([&]{restored.submit_order({3,99,1,3,exchange::Side::buy});});
 auto invalid=snapshot;invalid.fifo[0].id=987;
 exchange::Book clean({1,1,exchange::SelfTradePolicy::allow});
 rejects([&]{clean.restore(invalid);});require(clean.size()==0&&clean.sequence()==0,"failed restore mutated book");
 clean.restore(snapshot);require(clean.sequence()==snapshot.sequence,"restored sequence");
}
void snapshot_and_tail(){
 Temp tmp;auto path=tmp.path/"venue";
 std::vector<ExecutionOrder> commands;
 std::vector<std::vector<ExecutionNotice>> responses;
 std::optional<exchange::RoutedQuote> before,other;
 {
  DurableVenue venue(path,&genesis);
  for(std::uint64_t i=0;i<128;++i){
   ExecutionOrder order{2000+i,1,7,ExecutionSide::sell,98, i==0?10:1};
   // The first order spans two equal-price makers; the remainder mix
   // resting-liquidity consumption, rejected commands and empty IOC.
   auto r=venue.submit(order,i%7==6);commands.push_back(order);responses.push_back(r.response.notices);
  }
  before=venue.quote({1,7});other=venue.quote({2,7});
  const auto old=venue.log_bytes();venue.checkpoint();
  require(venue.log_bytes()<old,"snapshot did not compact test workload");
  for(std::size_t i=0;i<commands.size();++i)
   require(venue.submit(commands[i]).replayed&&venue.submit(commands[i]).response.notices==responses[i],"live checkpoint retry");
 }
 {
  DurableVenue venue(path);
  require(venue.replayed_commands()==0&&venue.command_count()==128&&venue.quote({1,7})==before&&venue.quote({2,7})==other,"checkpoint restore");
  for(std::size_t i=0;i<commands.size();++i)
   require(venue.submit(commands[i]).replayed&&venue.submit(commands[i]).response.notices==responses[i],"cached response changed");
  auto bad=commands[0];bad.price++;rejects([&]{venue.submit(bad);});
  // ID of a consumed historical seed cannot be resubmitted as a new command.
  auto stale=venue.submit({101,1,7,ExecutionSide::sell,98,1});
  require(!stale.response.accepted,"checkpoint lost historical seed ID");
  ExecutionOrder tail{4000,2,7,ExecutionSide::buy,105,5};
  auto r=venue.submit(tail);
  require(r.response.notices.size()==2&&r.response.notices[0].message_id==stale.response.notices[0].message_id+1,"next notice identity");
  commands.push_back(tail);responses.push_back(r.response.notices);
 }
 {
  DurableVenue venue(path);require(venue.replayed_commands()==2&&venue.command_count()==130,"tail replay count");
  require(venue.submit(commands.back()).response.notices==responses.back(),"tail response mismatch");
  venue.checkpoint();
 }
 {DurableVenue venue(path);require(venue.replayed_commands()==0&&venue.command_count()==130&&venue.submit(commands.back()).response.notices==responses.back(),"repeated checkpoint");}
}
void crash_boundaries(){
 Temp tmp;
 for(auto stage:{JournalStage::written,JournalStage::synced,JournalStage::renamed}){
  const auto path=tmp.path/("venue"+std::to_string(static_cast<int>(stage)));
  constexpr ExecutionOrder order{2000,1,7,ExecutionSide::sell,98,10};
  std::vector<ExecutionNotice> notices;std::optional<exchange::RoutedQuote> quote;
  {DurableVenue venue(path,&genesis);notices=venue.submit(order).response.notices;quote=venue.quote({1,7});}
  auto child=::fork();require(child>=0,"fork");
  if(child==0){
   try{
    DurableVenue venue(path);
    if(stage==JournalStage::written)venue.checkpoint([](JournalStage s){if(s==JournalStage::written)::_exit(42);});
    if(stage==JournalStage::synced)venue.checkpoint([](JournalStage s){if(s==JournalStage::synced)::_exit(42);});
    if(stage==JournalStage::renamed)venue.checkpoint([](JournalStage s){if(s==JournalStage::renamed)::_exit(42);});
   }catch(...){::_exit(43);}::_exit(44);
  }
  int status=0;require(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==42,"crash stage");
  DurableVenue venue(path);
  require(venue.quote({1,7})==quote&&venue.command_count()==1&&venue.submit(order).response.notices==notices,"crash lost committed state");
  require(venue.replayed_commands()==(stage==JournalStage::renamed?0u:1u),"wrong checkpoint generation");
 }
}
void corruption(){
 Temp tmp;auto path=tmp.path/"venue";
 {DurableVenue venue(path,&genesis);venue.submit({2000,1,7,ExecutionSide::sell,98,10});venue.checkpoint();}
 // Missing or malformed checkpoint seal must not be interpreted as a tail command.
 const auto size=std::filesystem::file_size(path);
 std::filesystem::resize_file(path,size-replay_frame_bytes);
 rejects([&]{DurableVenue venue(path,nullptr,JournalTailPolicy::truncate_partial);});
 const auto other=tmp.path/"other";
 {DurableVenue venue(other,&genesis);venue.submit({2000,1,7,ExecutionSide::sell,98,10});venue.checkpoint();}
 {std::fstream f(other,std::ios::binary|std::ios::in|std::ios::out);f.seekp(30);f.put(char(0xff));}
 rejects([&]{DurableVenue venue(other);});
}
}
int main(){book_snapshot();snapshot_and_tail();crash_boundaries();corruption();}
