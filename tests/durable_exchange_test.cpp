#include "durable_exchange.hpp"
#include <sys/wait.h>
#include <string_view>
using namespace trading;
namespace {
void require(bool v,std::string_view m){if(!v)throw std::runtime_error(std::string(m));}
template<class F>void rejects(F action){bool bad=false;try{action();}catch(const std::exception&){bad=true;}require(bad,"expected rejection");}
struct Temp {
 std::filesystem::path path;
 Temp(){char p[]="/tmp/durable-exchange-XXXXXX";require(::mkdtemp(p),"mkdtemp");path=p;}
 ~Temp(){std::error_code ec;std::filesystem::remove_all(path,ec);}
};
const VenueGenesis genesis{
 {1,2},
 {{{1,7},{1,1,exchange::SelfTradePolicy::allow},{}},{{2,7},{1,1,exchange::SelfTradePolicy::allow},{}}},
 {{{1,7},{101,99,4,900,exchange::Side::buy}},
  {{1,7},{102,98,6,900,exchange::Side::buy}},
  {{2,7},{103,105,10,900,exchange::Side::sell}}}
};
const std::map<InstrumentId,Value> positions{{7,14}};
constexpr ExecutionOrder sell{2001,1,7,ExecutionSide::sell,98,10};
constexpr ExecutionOrder buy{2002,2,7,ExecutionSide::buy,105,10};
constexpr ExecutionOrder rejected{2003,1,7,ExecutionSide::sell,98,1};
void crash_after_sync(JournalStage stage){if(stage==JournalStage::synced)::_exit(42);}
template<class F>void crash(F action){
 const auto child=::fork();require(child>=0,"fork");
 if(child==0){try{action();}catch(...){::_exit(43);}::_exit(44);}
 int status=0;require(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==42,"crash hook not reached");
}
void simultaneous_restart(){
 Temp tmp;auto venue_path=tmp.path/"venue",intent_path=tmp.path/"intent",feedback_path=tmp.path/"feedback";
 {DurableVenue venue(venue_path,&genesis);DurableClient client(intent_path,feedback_path,&positions);}
 // Intent is persisted before the simulated client can send.
 crash([&]{DurableClient client(intent_path,feedback_path);client.record_intent(sell,crash_after_sync);});
 // Venue dies after its command is durable, before matching or sending.
 crash([&]{DurableVenue venue(venue_path);venue.submit(sell,false,crash_after_sync);});
 std::vector<ExecutionNotice> original;
 {
  DurableVenue venue(venue_path);DurableClient client(intent_path,feedback_path);
  require(client.orders().size()==1&&client.tracker().position(7)==14,"intent restart");
  auto response=venue.submit(sell);
  require(response.replayed&&response.response.accepted&&response.response.notices.size()==3&&venue.command_count()==1,
          "unsealed command replay");
  original=response.response.notices;
  require(original[1].quantity==4&&original[2].quantity==6&&!venue.quote({1,7})->bid,"restored venue match");
 }
 // Both processes disappear after client persisted the first partial fill.
 crash([&]{
  DurableVenue venue(venue_path);DurableClient client(intent_path,feedback_path);
  auto response=venue.submit(sell);require(response.response.notices==original,"stable response after restart");
  client.receive(original[0],100);client.receive(original[1],110,crash_after_sync);
 });
 {
  DurableVenue venue(venue_path);DurableClient client(intent_path,feedback_path);
  require(client.tracker().position(7)==10&&client.accepted()==2,"partial position restart");
  client.reconcile(venue,200);
  require(client.tracker().position(7)==4&&client.accepted()==3&&venue.command_count()==1,"missing fill recovery");
  require(!client.record_intent(sell),"duplicate intent appended");
  auto conflict=sell;conflict.quantity=9;
  rejects([&]{client.record_intent(conflict);});rejects([&]{venue.submit(conflict);});
  require(client.healthy()&&venue.healthy(),"conflict poisoned valid cache");
  client.record_intent(buy);
 }
 // Venue response was sealed but never transmitted.
 crash([&]{DurableVenue venue(venue_path);venue.submit(buy,false,journal_noop,crash_after_sync);});
 {
  DurableVenue venue(venue_path);DurableClient client(intent_path,feedback_path);
  require(venue.command_count()==2&&client.tracker().position(7)==4,"second venue restart");
  client.reconcile(venue,300);
  require(client.tracker().position(7)==14&&client.accepted()==5&&venue.command_count()==2,"two venue reconciliation");
  client.record_intent(rejected);
  auto r=venue.submit(rejected,true);
  require(!r.response.accepted,"forced rejection");
 }
 {
  DurableVenue venue(venue_path);DurableClient client(intent_path,feedback_path);
  client.reconcile(venue,400);
  require(client.tracker().position(7)==14&&client.accepted()==6&&venue.command_count()==3,"rejected replay changed state");
  require(!venue.quote({1,7})->bid&&!venue.quote({2,7})->ask,"liquidity resurrected");
  require(venue.submit(sell).response.notices==original,"response IDs changed");
  require(load_feedback_journal(feedback_path).size()==6,"duplicate persisted");
 }
 // Explicit repair of a short feedback tail and retry of cached response.
 const auto feedback_size=std::filesystem::file_size(feedback_path);
 std::filesystem::resize_file(feedback_path,feedback_size-10);
 rejects([&]{DurableClient client(intent_path,feedback_path);});
 {
  DurableVenue venue(venue_path);
  DurableClient client(intent_path,feedback_path,nullptr,JournalTailPolicy::truncate_partial);
  require(client.accepted()==5,"feedback tail retained incomplete record");
  client.reconcile(venue,500);
  require(client.accepted()==6&&client.tracker().position(7)==14&&venue.command_count()==3,"feedback tail reconciliation");
 }
}
void integrity(){
 Temp tmp;auto path=tmp.path/"venue";std::uintmax_t size{};
 {DurableVenue venue(path,&genesis);venue.submit(sell);size=std::filesystem::file_size(path);}
 // Repair every possible short final response; strict mode leaves bytes intact.
 const auto pristine=tmp.path/"pristine";
 std::filesystem::copy_file(path,pristine);
 for(std::size_t tail=1;tail<replay_frame_bytes;++tail){
  std::filesystem::copy_file(pristine,path,std::filesystem::copy_options::overwrite_existing);
  auto short_size=size-replay_frame_bytes+tail;
  std::filesystem::resize_file(path,short_size);
  rejects([&]{DurableVenue venue(path);});
  require(std::filesystem::file_size(path)==short_size,"strict tail changed file");
  DurableVenue venue(path,nullptr,JournalTailPolicy::truncate_partial);
  require(venue.submit(sell).replayed&&std::filesystem::file_size(path)==size,"short response repair");
 }
 const auto partial_command=tmp.path/"partial-command";
 std::filesystem::copy_file(pristine,partial_command);
 std::filesystem::resize_file(partial_command,size-2*replay_frame_bytes+11);
 {DurableVenue venue(partial_command,nullptr,JournalTailPolicy::truncate_partial);
  require(venue.command_count()==0&&venue.quote({1,7})->bid==exchange::PriceLevel{99,4},"partial command executed");
  require(!venue.submit(sell).replayed,"partial command retry");}
 // Complete checksummed response with incorrect digest must fail replay validation.
 auto seal=response_event(sell.client_order_id, CachedExecution{});
 const auto frames=size/replay_frame_bytes;
 auto bytes=encode_replay(seal,frames);
 {std::fstream file(path,std::ios::binary|std::ios::in|std::ios::out);
  file.seekp(static_cast<std::streamoff>(size-replay_frame_bytes));
  file.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));}
 rejects([&]{DurableVenue venue(path,nullptr,JournalTailPolicy::truncate_partial);});
 auto damaged=tmp.path/"damaged";
 {DurableVenue v(damaged,&genesis);v.submit(sell);}
 {std::fstream file(damaged,std::ios::binary|std::ios::in|std::ios::out);file.seekp(30);file.put(char(0xff));}
 rejects([&]{DurableVenue venue(damaged,nullptr,JournalTailPolicy::truncate_partial);});
 auto short_genesis=tmp.path/"genesis";
 {ReplayLog log(short_genesis);log.append({ReplayTag::venue,{1}});}
 rejects([&]{DurableVenue venue(short_genesis);});
 auto intent=tmp.path/"intent",feedback=tmp.path/"feedback";
 {DurableClient client(intent,feedback,&positions);client.record_intent(sell);}
 auto intent_size=std::filesystem::file_size(intent);
 std::filesystem::resize_file(intent,intent_size-1);
 rejects([&]{DurableClient client(intent,feedback);});
 {DurableClient client(intent,feedback,nullptr,JournalTailPolicy::truncate_partial);
  require(client.orders().empty()&&client.tracker().position(7)==14,"partial unsent intent recovery");
  client.record_intent(sell);}
 // Wrong log domain cannot be passed as the venue checkpoint.
 rejects([&]{DurableVenue venue(intent);});
}
void budget_and_fail_closed(){
 Temp tmp;auto venue_path=tmp.path/"venue";
 // 2 venues + 2 instruments + 3 seeds + seal = 8 frames.
 {DurableVenue venue(venue_path,&genesis,JournalTailPolicy::reject,9*replay_frame_bytes);
  rejects([&]{venue.submit(sell);});require(venue.command_count()==0&&venue.quote({1,7})->bid.has_value(),"budget mutated book");}
 {DurableVenue venue(venue_path,nullptr,JournalTailPolicy::reject,12*replay_frame_bytes);
  rejects([&]{venue.submit(sell,false,[](JournalStage s){if(s==JournalStage::synced)throw std::runtime_error("injected");});});
  require(!venue.healthy(),"ambiguous command did not fail closed");rejects([&]{venue.submit(buy);});}
 {DurableVenue venue(venue_path,nullptr,JournalTailPolicy::reject,12*replay_frame_bytes);
  require(venue.submit(sell).replayed&&!venue.quote({1,7})->bid,"ambiguous recovery");}
}
}
int main(){simultaneous_restart();integrity();budget_and_fail_closed();}
