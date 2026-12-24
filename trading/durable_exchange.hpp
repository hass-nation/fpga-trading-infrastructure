#pragma once
#include "reliable_execution.hpp"
#include "replay_log.hpp"

namespace trading {
struct InstrumentGenesis { exchange::Route route; exchange::InstrumentConfig config; exchange::RiskLimits risk; };
struct SeedOrder { exchange::Route route; exchange::Order order; };
struct VenueGenesis {
 std::vector<VenueId> venues;
 std::vector<InstrumentGenesis> instruments;
 std::vector<SeedOrder> seeds;
};
inline std::uint32_t replay_u32(std::uint64_t value){
 if(value>std::numeric_limits<std::uint32_t>::max())throw std::invalid_argument("replay ID out of range");
 return static_cast<std::uint32_t>(value);
}
inline void valid_command(const ExecutionOrder& order){
 if(!order.client_order_id||order.client_order_id>std::uint64_t(std::numeric_limits<Value>::max())||
    !order.venue||!order.instrument||order.price<=0||order.quantity<=0||
    (order.side!=ExecutionSide::buy&&order.side!=ExecutionSide::sell))
  throw std::invalid_argument("invalid durable command");
}
inline ReplayEvent command_event(ReplayTag tag,const ExecutionOrder& order,bool reject=false){
 valid_command(order);
 return {tag,{order.client_order_id,order.venue,order.instrument,static_cast<std::uint64_t>(order.side),
         replay_bits(order.price),replay_bits(order.quantity),reject?1ULL:0ULL,0}};
}
inline ExecutionOrder read_command(const ReplayEvent& e){
 const auto& f=e.fields;
 if(f[3]>1||f[6]>1||f[7]||(e.tag==ReplayTag::intent&&f[6]))
  throw std::invalid_argument("invalid command fields");
 ExecutionOrder order{f[0],replay_u32(f[1]),replay_u32(f[2]),static_cast<ExecutionSide>(f[3]),
                      replay_value(f[4]),replay_value(f[5])};
 valid_command(order);return order;
}
inline ReplayEvent response_event(std::uint64_t client,const CachedExecution& response){
 // Deterministic response fingerprint, not an authentication mechanism.
 // Explicitly fold each canonical field; never hash padding or addresses.
 std::uint64_t hash=14695981039346656037ULL;
 auto fold=[&](std::uint64_t x){for(int i=0;i<8;++i){hash^=x&255;hash*=1099511628211ULL;x>>=8;}};
 for(const auto& n:response.notices){
  fold(n.message_id);fold(static_cast<std::uint64_t>(n.kind));fold(n.client_order_id);
  fold(n.accepted);fold(replay_bits(n.price));fold(replay_bits(n.quantity));
 }
 return {ReplayTag::response,{client,response.accepted?1ULL:0ULL,response.notices.size(),hash,0,0,0,0}};
}
inline bool zero_fields(const ReplayEvent& e){return e.fields==std::array<std::uint64_t,8>{};}

// Owns the router so all mutations are represented in the log. Fixed
// initialization plus deterministic IOC commands are the only supported
// mutations. Recovery regenerates the original response and checks its seal.
class DurableVenue {
 ReplayLog log_;
 exchange::VenueRouter router_;
 IdempotentVenueSession session_{router_};
 std::map<std::uint64_t,ReplayEvent> commands_;
 bool healthy_{true};

 void genesis_event(const ReplayEvent& e){
  const auto& f=e.fields;
  switch(e.tag){
   case ReplayTag::venue:
    if(f[1]||f[2]||f[3]||f[4]||f[5]||f[6]||f[7])throw std::invalid_argument("invalid venue record");
    router_.add_venue(replay_u32(f[0]));break;
   case ReplayTag::instrument:
    if(f[4]>2||f[7])throw std::invalid_argument("invalid instrument record");
    router_.add_instrument({replay_u32(f[0]),replay_u32(f[1])},
       {replay_value(f[2]),replay_value(f[3]),static_cast<exchange::SelfTradePolicy>(f[4])},
       {replay_value(f[5]),replay_value(f[6])});break;
   case ReplayTag::seed:{
    if(f[6]>1||f[7])throw std::invalid_argument("invalid seed record");
    auto r=router_.submit({replay_u32(f[0]),replay_u32(f[1])},
        {replay_value(f[2]),replay_value(f[3]),replay_value(f[4]),replay_value(f[5]),static_cast<exchange::Side>(f[6])});
    if(!r.accepted()||r.state!=exchange::OrderState::accepted||!r.fills.empty())
     throw std::invalid_argument("genesis seed must rest without fills");
    break;
   }
   default:throw std::invalid_argument("unexpected venue genesis record");
  }
 }
 void initialize(const VenueGenesis& g){
  if(g.venues.empty()||g.instruments.empty())throw std::invalid_argument("empty venue checkpoint");
  std::vector<ReplayEvent> records;
  for(auto v:g.venues)records.push_back({ReplayTag::venue,{v}});
  for(const auto& i:g.instruments)records.push_back({ReplayTag::instrument,
    {i.route.venue,i.route.instrument,replay_bits(i.config.tick_size),replay_bits(i.config.lot_size),
     static_cast<std::uint64_t>(i.config.self_trade),replay_bits(i.risk.max_order_qty),replay_bits(i.risk.max_notional),0}});
  for(const auto& s:g.seeds){
   const auto& o=s.order;
   if(o.type!=exchange::OrderType::limit||o.tif!=exchange::TimeInForce::gtc)
    throw std::invalid_argument("seed must be resting limit GTC");
   records.push_back({ReplayTag::seed,{s.route.venue,s.route.instrument,replay_bits(o.id),replay_bits(o.price),
     replay_bits(o.qty),replay_bits(o.participant),static_cast<std::uint64_t>(o.side),0}});
  }
  if(!log_.can_append(records.size()+1))throw std::length_error("checkpoint exceeds budget");
  // Validate all genesis records before persisting any. No service is
  // exposed before a complete seal; incomplete genesis fails closed.
  for(const auto& e:records)genesis_event(e);
  for(const auto& e:records)log_.append(e);
  log_.append({ReplayTag::venue_seal,{}});
 }
 void recover(){
  const auto& records=log_.initial();
  std::size_t i=0;
  for(;i<records.size()&&records[i].tag!=ReplayTag::venue_seal;++i)genesis_event(records[i]);
  if(i==records.size()||!zero_fields(records[i]))throw std::invalid_argument("unsealed venue checkpoint");
  ++i;
  while(i<records.size()){
   auto command=records[i++];
   if(command.tag!=ReplayTag::command)throw std::invalid_argument("expected venue command");
   auto order=read_command(command);
   if(!commands_.emplace(order.client_order_id,command).second)throw std::invalid_argument("duplicate durable command");
   const auto outcome=session_.submit(order,command.fields[6]!=0);
   auto seal=response_event(order.client_order_id,outcome.response);
   if(i<records.size()){
    if(records[i++]!=seal)throw std::invalid_argument("replayed response mismatch");
   }else{
    // Command was synced but response not yet sealed. Deterministically
    // complete it before the service can return any responses.
    log_.append(seal);
   }
  }
 }
public:
 DurableVenue(const std::filesystem::path& path,const VenueGenesis* genesis=nullptr,
              JournalTailPolicy tail=JournalTailPolicy::reject,std::size_t budget=journal_default_max_bytes)
   :log_(path,tail,budget){
  if(log_.initial().empty()){
   if(!genesis||log_.discarded_tail_bytes())throw std::invalid_argument("venue checkpoint required");
   initialize(*genesis);
  }else{
   if(genesis)throw std::invalid_argument("do not replace existing venue checkpoint");
   recover();
  }
 }
 bool healthy()const{return healthy_&&session_.healthy();}
 std::size_t command_count()const{return commands_.size();}
 auto quote(exchange::Route route)const{return router_.quote(route);}
 CommandOutcome submit(const ExecutionOrder& order,bool reject=false,
              void(*command_hook)(JournalStage)=journal_noop,void(*response_hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("venue requires restart");
  auto event=command_event(ReplayTag::command,order,reject);
  auto prior=commands_.find(order.client_order_id);
  if(prior!=commands_.end()){
   // Rejection injection is bound to the first attempt, not to retries.
   event.fields[6]=prior->second.fields[6];
   if(event!=prior->second)throw std::invalid_argument("conflicting durable command");
   return session_.submit(order);
  }
  if(!log_.can_append(2))throw std::length_error("venue command and response exceed budget");
  try{
   commands_.emplace(order.client_order_id,event);
   log_.append(event,command_hook);
   auto result=session_.submit(order,reject);
   log_.append(response_event(order.client_order_id,result.response),response_hook);
   return result;
  }catch(...){healthy_=false;throw;}
 }
};

// Persist initial positions and immutable client intents independently of
// feedback. Intent is synced before registration/send. A caller can safely
// reconcile every logged intent against the restarted venue.
class DurableClient {
 ReplayLog intents_;
 std::map<std::uint64_t,ReplayEvent> orders_;
 std::vector<ExecutionOrder> ordered_;
 std::unique_ptr<DurableExecutionReceiver> receiver_;
 bool healthy_{true};

 void add_intent(const ReplayEvent& event,ExecutionTracker& tracker){
  auto order=read_command(event);
  if(!orders_.emplace(order.client_order_id,event).second)throw std::invalid_argument("duplicate client intent");
  tracker.register_order(order);ordered_.push_back(order);
 }
public:
 DurableClient(const std::filesystem::path& intent_path,const std::filesystem::path& feedback_path,
    const std::map<InstrumentId,Value>* initial=nullptr,JournalTailPolicy tail=JournalTailPolicy::reject,
    std::size_t budget=journal_default_max_bytes)
    :intents_(intent_path,tail,budget){
  ExecutionTracker tracker;
  if(intents_.initial().empty()){
   if(!initial||intents_.discarded_tail_bytes()||std::filesystem::exists(feedback_path))
    throw std::invalid_argument("client checkpoint required or feedback already exists");
   if(!intents_.can_append(initial->size()+1))throw std::length_error("client checkpoint exceeds budget");
   for(auto [instrument,position]:*initial)tracker.set_position(instrument,position);
   for(auto [instrument,position]:*initial)
    intents_.append({ReplayTag::position,{instrument,replay_bits(position)}});
   intents_.append({ReplayTag::client_seal,{}});
  }else{
   if(initial)throw std::invalid_argument("do not replace existing client checkpoint");
   bool sealed=false;std::unordered_set<InstrumentId> positions;
   for(const auto& event:intents_.initial()){
    if(!sealed){
     if(event.tag==ReplayTag::client_seal&&zero_fields(event)){sealed=true;continue;}
     if(event.tag!=ReplayTag::position||std::any_of(event.fields.begin()+2,event.fields.end(),
          [](auto x){return x!=0;}))throw std::invalid_argument("invalid client checkpoint");
     auto instrument=replay_u32(event.fields[0]);
     if(!positions.insert(instrument).second)throw std::invalid_argument("duplicate initial position");
     tracker.set_position(instrument,replay_value(event.fields[1]));
    }else{
     if(event.tag!=ReplayTag::intent)throw std::invalid_argument("unexpected client intent record");
     add_intent(event,tracker);
    }
   }
   if(!sealed)throw std::invalid_argument("unsealed client checkpoint");
  }
  receiver_=std::make_unique<DurableExecutionReceiver>(feedback_path,std::move(tracker),budget,tail);
 }
 bool healthy()const{return healthy_&&receiver_->healthy();}
 const auto& orders()const{return ordered_;}
 const ExecutionTracker& tracker()const{return receiver_->tracker();}
 std::size_t accepted()const{return receiver_->accepted();}
 std::size_t duplicates()const{return receiver_->duplicates();}
 bool record_intent(const ExecutionOrder& order,void(*hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("client requires restart");
  auto event=command_event(ReplayTag::intent,order);
  auto existing=orders_.find(order.client_order_id);
  if(existing!=orders_.end()){
   if(existing->second!=event)throw std::invalid_argument("conflicting client intent");
   return false;
  }
  try{
   intents_.append(event,hook);
   receiver_->register_order(order);
   orders_.emplace(order.client_order_id,event);ordered_.push_back(order);
   return true;
  }catch(...){healthy_=false;throw;}
 }
 bool receive(const ExecutionNotice& notice,Timestamp time,void(*hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("client requires restart");
  return receiver_->receive(notice,time,hook);
 }
 // This resends only previously authorized, durable intents. A new venue
 // must be reconstructed from its own log before reconciliation is safe.
 void reconcile(DurableVenue& venue,Timestamp time){
  if(!healthy()||!venue.healthy())throw std::logic_error("reconciliation requires healthy endpoints");
  for(const auto& order:ordered_){
   auto result=venue.submit(order);
   for(const auto& notice:result.response.notices)receive(notice,time);
  }
 }
};
}
