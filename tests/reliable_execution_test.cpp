#include "reliable_execution.hpp"
#include <sys/wait.h>
#include <string_view>
using namespace trading;
namespace {
void require(bool value,std::string_view message) {
 if(!value) throw std::runtime_error(std::string(message));
}
template<class Fn> void fails(Fn fn) {
 bool rejected=false; try{fn();}catch(const std::exception&){rejected=true;}
 require(rejected,"expected rejection");
}
struct Directory {
 std::filesystem::path path;
 Directory(){char name[]="/tmp/reliable-test-XXXXXX";require(::mkdtemp(name)!=nullptr,"mkdtemp");path=name;}
 ~Directory(){std::error_code ec;std::filesystem::remove_all(path,ec);}
};
void seed(exchange::VenueRouter& router) {
 for(auto venue:{1u,2u}) {router.add_venue(venue);router.add_instrument({venue,7});}
 require(router.submit({1,7},{101,99,4,900,exchange::Side::buy}).accepted(),"seed");
 require(router.submit({1,7},{102,98,6,900,exchange::Side::buy}).accepted(),"seed");
 require(router.submit({2,7},{103,105,10,900,exchange::Side::sell}).accepted(),"seed");
}
constexpr ExecutionOrder sell{2001,1,7,ExecutionSide::sell,98,10};
constexpr ExecutionOrder buy{2002,2,7,ExecutionSide::buy,105,10};
ExecutionTracker baseline() {
 ExecutionTracker tracker;tracker.set_position(7,14);tracker.register_order(sell);tracker.register_order(buy);return tracker;
}
void recovery() {
 Directory tmp; auto path=tmp.path/"receiver.bin";
 exchange::VenueRouter router;seed(router);
 IdempotentVenueSession venue(router);
 auto first=venue.submit(sell);
 require(!first.replayed && first.response.accepted && first.response.notices.size()==3,"multi-fill response");
 const auto notices=first.response.notices;
 require(notices[1].price==99 && notices[1].quantity==4 && notices[2].price==98 &&
         notices[2].quantity==6 && notices[1].message_id!=notices[2].message_id,"unique fills");
 const auto after=router.quote({1,7});
 require(after && !after->bid,"venue did not match both makers");
 auto changed=sell;changed.quantity=9;
 fails([&]{venue.submit(changed);});
 changed=sell;changed.venue=2;fails([&]{venue.submit(changed);});
 require(venue.command_count()==1 && router.quote({1,7})==after,"conflict mutated venue");
 // Actual child process exits after syncing first fill, before publishing
 // the in-memory state. The parent venue stays alive and can replay notices.
 const auto child=::fork();require(child>=0,"fork failed");
 if(child==0){
  try{
   DurableExecutionReceiver receiver(path,baseline());
   receiver.receive(notices[0],100);
   receiver.receive(notices[1],110,[](JournalStage stage){if(stage==JournalStage::synced)::_exit(42);});
  }catch(...){::_exit(43);}
  ::_exit(44);
 }
 int status=0;require(::waitpid(child,&status,0)==child && WIFEXITED(status) && WEXITSTATUS(status)==42,"crash hook not reached");
 {
  DurableExecutionReceiver receiver(path,baseline());
  require(receiver.tracker().position(7)==10 && receiver.next_sequence()==3,"restart prefix");
  const auto replay=venue.submit(sell,true);
  require(replay.replayed && replay.response.notices==notices && router.quote({1,7})==after,"retry mutated book");
  require(!receiver.receive(notices[0],200) && !receiver.receive(notices[1],201) &&
          receiver.receive(notices[2],202),"duplicate handling");
  require(receiver.tracker().position(7)==4 && receiver.tracker().fills().size()==2 &&
          receiver.tracker().remaining(sell.client_order_id)==0,"position after multi-fill replay");
  require(load_feedback_journal(path).size()==3 && receiver.duplicates()==2,"journal duplicate");
  const auto second=venue.submit(buy);
  require(second.response.notices.size()==2 && second.response.accepted,"buy response");
  for(auto& n:second.response.notices)receiver.receive(n,300);
  require(receiver.tracker().position(7)==14 && receiver.next_sequence()==6,"cross-venue position");
 }
 {
  DurableExecutionReceiver receiver(path,baseline());
  require(receiver.tracker().position(7)==14 && receiver.tracker().fills().size()==3 &&
          receiver.tracker().fills()[0].received_ns==110 && receiver.accepted()==5,"full restart");
  auto conflict=notices[1];conflict.quantity=5;
  fails([&]{receiver.receive(conflict,400);});
  require(!receiver.healthy() && receiver.next_sequence()==6 && receiver.tracker().position(7)==14,"conflicting feedback mutated");
  fails([&]{receiver.receive(notices[0],401);});
 }
 require(load_feedback_journal(path).size()==5,"conflict journal pollution");
 fails([&]{ExecutionTracker wrong;DurableExecutionReceiver receiver(path,wrong);});
 // Corruption must prevent recovery, not silently drop a completed record.
 {std::fstream file(path,std::ios::binary|std::ios::in|std::ios::out);file.seekp(15);file.put(char(0xff));}
 fails([&]{DurableExecutionReceiver receiver(path,baseline());});
}
void failure_paths() {
 Directory tmp;exchange::VenueRouter router;seed(router);IdempotentVenueSession venue(router);
 auto rejected=venue.submit(sell,true);
 require(!rejected.response.accepted && rejected.response.notices.size()==1,"reject outcome");
 auto repeated=venue.submit(sell,false);
 require(repeated.replayed && repeated.response.notices==rejected.response.notices &&
         router.quote({1,7})->bid==exchange::PriceLevel{99,4},"rejected retry executed");
 auto bad=buy;bad.client_order_id=std::uint64_t(std::numeric_limits<exchange::I>::max())+1;
 fails([&]{venue.submit(bad);});
 auto notices=venue.submit(buy).response.notices;
 {
  DurableExecutionReceiver receiver(tmp.path/"out-of-order",baseline());
  fails([&]{receiver.receive(notices[1],1);});
  require(!receiver.healthy() && receiver.next_sequence()==1 && receiver.tracker().position(7)==14,"fill before ack");
 }
 {
  DurableExecutionReceiver receiver(tmp.path/"invalid-price",baseline());
  receiver.receive(notices[0],1);
  auto bad_fill=notices[1];bad_fill.price=106;
  fails([&]{receiver.receive(bad_fill,2);});
  require(!receiver.healthy() && receiver.next_sequence()==2 && receiver.tracker().position(7)==14,"limit violation");
 }
 {
  DurableExecutionReceiver receiver(tmp.path/"budget",baseline(),54);
  receiver.receive(notices[0],1);
  fails([&]{receiver.receive(notices[1],2);});
  require(!receiver.healthy() && receiver.next_sequence()==2 && receiver.tracker().position(7)==14,"budget failure");
 }
 {
  DurableExecutionReceiver receiver(tmp.path/"ambiguous",baseline());
  receiver.receive(notices[0],1);
  fails([&]{receiver.receive(notices[1],2,[](JournalStage stage){
   if(stage==JournalStage::synced)throw std::runtime_error("injected after sync");
  });});
  require(!receiver.healthy() && receiver.tracker().position(7)==14,"ambiguous published");
 }
 {
  DurableExecutionReceiver receiver(tmp.path/"ambiguous",baseline());
  require(receiver.tracker().position(7)==24 && !receiver.receive(notices[1],3),"ambiguous committed recovery");
 }
}
}
int main(){recovery();failure_paths();}
