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
 std::size_t replayed_commands_{};
 std::uint64_t retired_through_{};
 friend class DurableClient;
 static void validate_watermark(std::uint64_t watermark,std::uint64_t previous){
  if(watermark<=previous||watermark>std::uint64_t(std::numeric_limits<Value>::max()))
   throw std::invalid_argument("invalid retirement watermark");
 }
 void apply_retirement(std::uint64_t watermark){
  validate_watermark(watermark,retired_through_);
  commands_.erase(commands_.begin(),commands_.upper_bound(watermark));
  session_.retire_through(watermark);retired_through_=watermark;
 }
 void persist_retirement(std::uint64_t watermark,void(*hook)(JournalStage)){
  if(!healthy())throw std::logic_error("venue requires restart");
  validate_watermark(watermark,retired_through_);
  if(!log_.can_append(1))throw std::length_error("venue retirement exceeds budget");
  try{log_.append({ReplayTag::venue_retirement,{watermark}},hook);apply_retirement(watermark);}
  catch(...){healthy_=false;throw;}
 }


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
 std::vector<ReplayEvent> checkpoint_events() const {
  const auto venues=router_.venue_ids();
  auto books=router_.snapshots();
  const auto cache=session_.cached_responses();
  std::vector<ReplayEvent> events;
  events.push_back({ReplayTag::checkpoint_begin,{venues.size(),books.size(),cache.size(),retired_through_,0,0,0,0}});
  for(auto v:venues)events.push_back({ReplayTag::venue,{v}});
  for(auto& [route,state]:books){
   // No future submit can use retired IDs. Keep historical IDs for
   // live seeds: restore requires these IDs to remain in the book.
   if(retired_through_){
    std::unordered_set<exchange::I> live;
    for(const auto& o:state.fifo)live.insert(o.id);
    std::erase_if(state.historical,[&](auto id){
     return id>0&&std::uint64_t(id)<=retired_through_&&!live.contains(id);
    });
   }
   events.push_back({ReplayTag::instrument,{route.venue,route.instrument,replay_bits(state.config.tick_size),
      replay_bits(state.config.lot_size),static_cast<std::uint64_t>(state.config.self_trade),
      replay_bits(state.risk.max_order_qty),replay_bits(state.risk.max_notional),0}});
   events.push_back({ReplayTag::checkpoint_book,{route.venue,route.instrument,state.sequence,state.historical.size(),state.fifo.size(),0,0,0}});
   for(std::size_t offset=0;offset<state.historical.size();offset+=8){
    ReplayEvent chunk{ReplayTag::checkpoint_ids,{}};
    for(std::size_t j=0;j<8&&offset+j<state.historical.size();++j)chunk.fields[j]=replay_bits(state.historical[offset+j]);
    events.push_back(chunk);
   }
   for(const auto& o:state.fifo)
    events.push_back({ReplayTag::checkpoint_order,{route.venue,route.instrument,replay_bits(o.id),replay_bits(o.price),
      replay_bits(o.qty),replay_bits(o.participant),static_cast<std::uint64_t>(o.side),0}});
  }
  for(const auto& [order,response]:cache){
   auto event=commands_.at(order.client_order_id);
   const auto count=response.notices.size()-1;
   if(count>std::numeric_limits<std::uint64_t>::max()/4)throw std::length_error("too many checkpoint fills");
   event.tag=ReplayTag::checkpoint_command;
   event.fields[6]|=(response.accepted?2ULL:0ULL)|(std::uint64_t(count)<<2);
   event.fields[7]=response.notices.front().message_id;
   events.push_back(event);
   for(std::size_t offset=1;offset<response.notices.size();offset+=4){
    ReplayEvent chunk{ReplayTag::checkpoint_fills,{}};
    for(std::size_t j=0;j<4&&offset+j<response.notices.size();++j){
     chunk.fields[j*2]=replay_bits(response.notices[offset+j].price);
     chunk.fields[j*2+1]=replay_bits(response.notices[offset+j].quantity);
    }
    events.push_back(chunk);
   }
  }
  events.push_back({ReplayTag::checkpoint_seal,{session_.next_message_id(),cache.size(),0,0,0,0,0,0}});
  return events;
 }
 std::size_t restore_checkpoint(const std::vector<ReplayEvent>& records){
  std::size_t i=0;
  auto take=[&](ReplayTag tag)->const ReplayEvent&{
   if(i>=records.size()||records[i].tag!=tag)throw std::invalid_argument("unexpected checkpoint record");
   return records[i++];
  };
  auto zero_suffix=[](const ReplayEvent& e,std::size_t from){
   if(std::any_of(e.fields.begin()+std::ptrdiff_t(from),e.fields.end(),[](auto v){return v!=0;}))
    throw std::invalid_argument("nonzero checkpoint padding");
  };
  const auto& header=take(ReplayTag::checkpoint_begin);zero_suffix(header,4);
  if(header.fields[3]){validate_watermark(header.fields[3],0);retired_through_=header.fields[3];}
  auto venue_count=header.fields[0],book_count=header.fields[1],command_count=header.fields[2];
  if(!venue_count||!book_count||venue_count>records.size()||book_count>records.size()||command_count>records.size())
   throw std::invalid_argument("invalid checkpoint counts");
  for(std::uint64_t v=0;v<venue_count;++v)genesis_event(take(ReplayTag::venue));
  for(std::uint64_t b=0;b<book_count;++b){
   const auto& cfg=take(ReplayTag::instrument);zero_suffix(cfg,7);
   const auto& f=cfg.fields;
   if(f[4]>2)throw std::invalid_argument("invalid snapshot STP");
   exchange::Route route{replay_u32(f[0]),replay_u32(f[1])};
   const auto& meta=take(ReplayTag::checkpoint_book);zero_suffix(meta,5);
   const auto& m=meta.fields;
   if(m[0]!=route.venue||m[1]!=route.instrument||m[3]/8>records.size()||m[4]>records.size())
    throw std::invalid_argument("invalid book checkpoint counts");
   exchange::BookSnapshot state{{replay_value(f[2]),replay_value(f[3]),static_cast<exchange::SelfTradePolicy>(f[4])},
      {replay_value(f[5]),replay_value(f[6])},m[2],{},{}};
   for(std::uint64_t n=0;n<m[3];){
    const auto& chunk=take(ReplayTag::checkpoint_ids);
    auto count=std::min<std::uint64_t>(8,m[3]-n);
    for(std::size_t j=0;j<count;++j)state.historical.push_back(replay_value(chunk.fields[j]));
    zero_suffix(chunk,count);n+=count;
   }
   for(std::uint64_t n=0;n<m[4];++n){
    const auto& o=take(ReplayTag::checkpoint_order).fields;
    if(o[0]!=route.venue||o[1]!=route.instrument||o[6]>1||o[7])throw std::invalid_argument("invalid checkpoint order route");
    state.fifo.push_back({replay_value(o[2]),replay_value(o[3]),replay_value(o[4]),replay_value(o[5]),static_cast<exchange::Side>(o[6])});
   }
   router_.restore_book(route,state);
  }
  for(std::uint64_t c=0;c<command_count;++c){
   auto event=take(ReplayTag::checkpoint_command);
   const auto packed=event.fields[6],first=event.fields[7],count=packed>>2;
   if(count/4>records.size()||first<session_.next_message_id()||(!retired_through_&&first!=session_.next_message_id())||count>=std::numeric_limits<std::uint64_t>::max()-first)
    throw std::invalid_argument("invalid checkpoint response bounds");
   event.tag=ReplayTag::command;event.fields[6]=packed&1;event.fields[7]=0;
   auto order=read_command(event);
   if(order.client_order_id<=retired_through_)throw std::invalid_argument("retired checkpoint command");
   if(retired_through_)session_.advance_message_id(first);
   CachedExecution response{bool(packed&2),{}};
   if((event.fields[6]&&response.accepted)||(!response.accepted&&count))throw std::invalid_argument("invalid checkpoint response");
   response.notices.push_back({first,FeedbackKind::acknowledgement,order.client_order_id,response.accepted,0,0});
   std::uint64_t n=0;
   while(n<count){
    const auto& chunk=take(ReplayTag::checkpoint_fills);
    auto part=std::min<std::uint64_t>(4,count-n);
    for(std::size_t j=0;j<part;++j){
     response.notices.push_back({first+1+n+j,FeedbackKind::fill,order.client_order_id,false,
       replay_value(chunk.fields[2*j]),replay_value(chunk.fields[2*j+1])});
    }
    zero_suffix(chunk,part*2);n+=part;
   }
   if(!commands_.emplace(order.client_order_id,event).second)throw std::invalid_argument("duplicate checkpoint command");
   session_.restore_cached(order,std::move(response));
  }
  const auto& seal=take(ReplayTag::checkpoint_seal);zero_suffix(seal,2);
  if(retired_through_)session_.advance_message_id(seal.fields[0]);
  if(seal.fields[0]!=session_.next_message_id()||seal.fields[1]!=command_count)
   throw std::invalid_argument("checkpoint seal mismatch");
  return i;
 }
 void recover(){
  const auto& records=log_.initial();
  std::size_t i=0;
  if(records.front().tag==ReplayTag::checkpoint_begin)i=restore_checkpoint(records);
  else{
   for(;i<records.size()&&records[i].tag!=ReplayTag::venue_seal;++i)genesis_event(records[i]);
   if(i==records.size()||!zero_fields(records[i]))throw std::invalid_argument("unsealed venue checkpoint");
   ++i;
  }
  while(i<records.size()){
   auto command=records[i++];
   if(command.tag==ReplayTag::venue_retirement){
    if(std::any_of(command.fields.begin()+1,command.fields.end(),[](auto v){return v!=0;}))
     throw std::invalid_argument("invalid venue retirement record");
    apply_retirement(command.fields[0]);continue;
   }
   if(command.tag!=ReplayTag::command)throw std::invalid_argument("expected venue command");
   auto order=read_command(command);
   if(order.client_order_id<=retired_through_)throw std::invalid_argument("retired command in suffix");
   if(!commands_.emplace(order.client_order_id,command).second)throw std::invalid_argument("duplicate durable command");
   const auto outcome=session_.submit(order,command.fields[6]!=0);
   ++replayed_commands_;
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
 std::uint64_t retired_through()const{return retired_through_;}
 std::size_t replayed_commands()const{return replayed_commands_;}
 std::size_t log_bytes()const{return log_.size_bytes();}
 void checkpoint(void(*hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("venue requires restart");
  const auto events=checkpoint_events();
  try{log_.replace(events,hook);}catch(...){healthy_=false;throw;}
 }

 auto quote(exchange::Route route)const{return router_.quote(route);}
 CommandOutcome submit(const ExecutionOrder& order,bool reject=false,
              void(*command_hook)(JournalStage)=journal_noop,void(*response_hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("venue requires restart");
  auto event=command_event(ReplayTag::command,order,reject);
  if(order.client_order_id<=retired_through_)throw std::invalid_argument("command ID retired");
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
 std::uint64_t retired_through_{};
 std::array<std::uint64_t,2> retirement_proof_{};
 std::array<std::uint64_t,2> feedback_proof(std::uint64_t watermark)const{
  std::uint64_t count=0,hash=14695981039346656037ULL;
  auto fold=[&](std::uint64_t x){for(int i=0;i<8;++i){hash^=x&255;hash*=1099511628211ULL;x>>=8;}};
  for(const auto& [id,notice]:receiver_->seen_notices()){
   if(notice.client_order_id>watermark)continue;
   ++count;fold(id);fold(notice.client_order_id);fold(static_cast<std::uint64_t>(notice.kind));
   fold(notice.accepted);fold(replay_bits(notice.price));fold(replay_bits(notice.quantity));
  }
  return {count,hash};
 }
 void validate_retirement(DurableVenue& venue,std::uint64_t watermark)const{
  if(!healthy()||!venue.healthy()||venue.retired_through()>watermark)
   throw std::logic_error("retirement requires compatible healthy endpoints");
  const auto lower=venue.retired_through();
  std::map<std::uint64_t,std::vector<ExecutionNotice>> received;
  for(const auto& [id,notice]:receiver_->seen_notices()){
   (void)id;
   if(notice.client_order_id>lower&&notice.client_order_id<=watermark)
    received[notice.client_order_id].push_back(notice);
  }
  std::unordered_set<std::uint64_t> verified;
  for(const auto& [order,response]:venue.session_.cached_responses()){
   const auto id=order.client_order_id;
   if(id<=lower||id>watermark)continue;
   const auto local=orders_.find(id);
   if(local==orders_.end()||local->second!=command_event(ReplayTag::intent,order)||
      received[id]!=response.notices)
    throw std::logic_error("retirement requires complete matching feedback");
   verified.insert(id);
  }
  for(const auto& order:ordered_)
   if(order.client_order_id>lower&&order.client_order_id<=watermark&&!verified.contains(order.client_order_id))
    throw std::logic_error("retirement includes unresolved intent");
 }
 void sync_retirement(DurableVenue& venue,void(*hook)(JournalStage)=journal_noop){
  if(!healthy()||!venue.healthy())throw std::logic_error("retirement requires healthy endpoints");
  if(venue.retired_through()>retired_through_)throw std::logic_error("venue retirement ahead of client");
  if(venue.retired_through()<retired_through_){
   validate_retirement(venue,retired_through_);
   venue.persist_retirement(retired_through_,hook);
  }
 }
 void add_intent(const ReplayEvent& event,ExecutionTracker& tracker){
  auto order=read_command(event);
  if(order.client_order_id<=retired_through_)throw std::invalid_argument("retired client intent");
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
     if(event.tag==ReplayTag::client_retirement){
      if(std::any_of(event.fields.begin()+3,event.fields.end(),[](auto v){return v!=0;}))
       throw std::invalid_argument("invalid client retirement record");
      DurableVenue::validate_watermark(event.fields[0],retired_through_);
      retired_through_=event.fields[0];retirement_proof_={event.fields[1],event.fields[2]};continue;
     }
     if(event.tag!=ReplayTag::intent)throw std::invalid_argument("unexpected client intent record");
     add_intent(event,tracker);
    }
   }
   if(!sealed)throw std::invalid_argument("unsealed client checkpoint");
  }
  receiver_=std::make_unique<DurableExecutionReceiver>(feedback_path,std::move(tracker),budget,tail);
  if(retired_through_&&feedback_proof(retired_through_)!=retirement_proof_)
   throw std::invalid_argument("retired feedback missing or changed");
 }
 bool healthy()const{return healthy_&&receiver_->healthy();}
 const auto& orders()const{return ordered_;}
 std::uint64_t retired_through()const{return retired_through_;}
 const ExecutionTracker& tracker()const{return receiver_->tracker();}
 std::size_t accepted()const{return receiver_->accepted();}
 std::size_t duplicates()const{return receiver_->duplicates();}
 std::size_t feedback_bytes()const{return receiver_->journal_bytes();}
 std::size_t checkpointed_feedback()const{return receiver_->checkpoint_records();}
 bool checkpoint(void(*hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("client requires restart");
  return receiver_->checkpoint(hook);
 }
 bool record_intent(const ExecutionOrder& order,void(*hook)(JournalStage)=journal_noop){
  if(!healthy())throw std::logic_error("client requires restart");
  auto event=command_event(ReplayTag::intent,order);
  if(order.client_order_id<=retired_through_)throw std::invalid_argument("client order ID retired");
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
  if(notice.client_order_id<=retired_through_&&!receiver_->seen_notices().contains(notice.message_id))
   throw std::invalid_argument("unexpected feedback for retired order");
  return receiver_->receive(notice,time,hook);
 }
 // Explicit two-phase retention: fully verify all feedback, fsync a
 // client promise, then fsync venue retirement. A crash between the
 // two records is repaired by reconciliation, not by re-execution.
 void retire_through(DurableVenue& venue,std::uint64_t watermark,
    void(*client_hook)(JournalStage)=journal_noop,void(*venue_hook)(JournalStage)=journal_noop){
  if(watermark==retired_through_){sync_retirement(venue,venue_hook);return;}
  DurableVenue::validate_watermark(watermark,retired_through_);
  if(venue.retired_through()>retired_through_)throw std::logic_error("venue retirement ahead of client");
  validate_retirement(venue,watermark);
  if(!intents_.can_append(1))throw std::length_error("client retirement exceeds budget");
  const auto proof=feedback_proof(watermark);
  try{intents_.append({ReplayTag::client_retirement,{watermark,proof[0],proof[1]}},client_hook);retired_through_=watermark;retirement_proof_=proof;}
  catch(...){healthy_=false;throw;}
  sync_retirement(venue,venue_hook);
 }
 // This resends only previously authorized, durable intents. A new venue
 // must be reconstructed from its own log before reconciliation is safe.
 void reconcile(DurableVenue& venue,Timestamp time){
  if(!healthy()||!venue.healthy())throw std::logic_error("reconciliation requires healthy endpoints");
  sync_retirement(venue);
  for(const auto& order:ordered_){
   if(order.client_order_id<=retired_through_)continue;
   auto result=venue.submit(order);
   for(const auto& notice:result.response.notices)receive(notice,time);
  }
 }
};
}
