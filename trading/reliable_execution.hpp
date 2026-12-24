#pragma once
#include "append_journal.hpp"
#include "venue_router.hpp"
#include <type_traits>

namespace trading {
struct ExecutionNotice {
 std::uint64_t message_id{};
 FeedbackKind kind{FeedbackKind::acknowledgement};
 std::uint64_t client_order_id{};
 bool accepted{};
 Value price{}, quantity{};
 bool operator==(const ExecutionNotice&) const = default;
};
inline ExecutionNotice notice_from(const SequencedFeedback& r) {
 return {r.message_id,r.kind,r.client_order_id,r.accepted,r.price,r.quantity};
}
struct CachedExecution {
 bool accepted{};
 std::vector<ExecutionNotice> notices;
};
struct CommandOutcome {
 const CachedExecution& response;
 bool replayed{};
};

// Single-process venue service. A client ID identifies one immutable command
// globally in this service, even though the underlying books scope IDs locally.
// No venue-side durability is implied: the cache must survive client reconnects.
class IdempotentVenueSession {
 struct Entry { ExecutionOrder order; CachedExecution result; };
 exchange::VenueRouter& router_;
 std::map<std::uint64_t,Entry> commands_;
 std::uint64_t next_message_{1};
 bool healthy_{true};

 static bool same(const ExecutionOrder& a,const ExecutionOrder& b) {
  return a.client_order_id==b.client_order_id && a.venue==b.venue &&
         a.instrument==b.instrument && a.side==b.side && a.price==b.price && a.quantity==b.quantity;
 }
 std::uint64_t message_id() {
  if(next_message_==std::numeric_limits<std::uint64_t>::max())
   throw std::overflow_error("feedback ID exhausted");
  return next_message_++;
 }
public:
 explicit IdempotentVenueSession(exchange::VenueRouter& router):router_(router){}
 bool healthy() const { return healthy_; }
 std::size_t command_count() const { return commands_.size(); }
 std::vector<std::pair<ExecutionOrder,CachedExecution>> cached_responses() const {
  std::vector<std::pair<ExecutionOrder,CachedExecution>> out;
  for(const auto& [id,entry]:commands_){(void)id;out.emplace_back(entry.order,entry.result);}
  std::sort(out.begin(),out.end(),[](const auto& a,const auto& b){
   return a.second.notices.front().message_id<b.second.notices.front().message_id;
  });
  return out;
 }
 std::uint64_t next_message_id()const{return next_message_;}
private:
 friend class DurableVenue;
 // Retirement is coordinated by DurableClient, which first persists
 // its promise never to send these order IDs again.
 void retire_through(std::uint64_t watermark){
  commands_.erase(commands_.begin(),commands_.upper_bound(watermark));
 }
 void advance_message_id(std::uint64_t next){
  if(!next||next<next_message_)throw std::invalid_argument("message sequence regression");
  next_message_=next;
 }
public:
 // Checkpoint restores responses without matching again. IDs must cover
 // the original contiguous allocation order; never silently renumber.
 void restore_cached(const ExecutionOrder& order,CachedExecution response) {
  if(!healthy_||!order.client_order_id||!order.venue||!order.instrument||order.price<=0||order.quantity<=0||
     (order.side!=ExecutionSide::buy&&order.side!=ExecutionSide::sell)||response.notices.empty()||
     commands_.contains(order.client_order_id))throw std::invalid_argument("invalid cached command");
  Value remaining=order.quantity;
  auto expected=next_message_;
  for(std::size_t i=0;i<response.notices.size();++i){
   const auto& n=response.notices[i];
   if(expected==std::numeric_limits<std::uint64_t>::max()||n.message_id!=expected++||
      n.client_order_id!=order.client_order_id)throw std::invalid_argument("invalid cached notice identity");
   if(i==0){
    if(n.kind!=FeedbackKind::acknowledgement||n.accepted!=response.accepted||n.price||n.quantity)
     throw std::invalid_argument("invalid cached acknowledgement");
   }else{
    if(!response.accepted||n.kind!=FeedbackKind::fill||n.accepted||n.price<=0||n.quantity<=0||
       n.quantity>remaining||(order.side==ExecutionSide::buy?n.price>order.price:n.price<order.price))
     throw std::invalid_argument("invalid cached fill");
    remaining-=n.quantity;
   }
  }
  commands_.emplace(order.client_order_id,Entry{order,std::move(response)});next_message_=expected;
 }
 // force_reject is an experiment fault injection, not a command field.
 // Its first outcome is cached; retries cannot change that outcome.
 CommandOutcome submit(const ExecutionOrder& order,bool force_reject=false) {
  if(!healthy_) throw std::logic_error("ambiguous venue execution; operator reconciliation required");
  if(!order.client_order_id || order.client_order_id>std::uint64_t(std::numeric_limits<exchange::I>::max()) ||
     !order.venue || !order.instrument || order.price<=0 || order.quantity<=0 ||
     (order.side!=ExecutionSide::buy && order.side!=ExecutionSide::sell))
   throw std::invalid_argument("invalid execution command");
  auto found=commands_.find(order.client_order_id);
  if(found!=commands_.end()) {
   if(!same(found->second.order,order)) throw std::invalid_argument("conflicting command ID");
   return {found->second.result,true};
  }
  auto [entry,inserted]=commands_.emplace(order.client_order_id,Entry{order,{}});
  (void)inserted;
  auto& response=entry->second.result;
  try {
   exchange::RoutedResult match;
   if(!force_reject)
    match=router_.submit({order.venue,order.instrument},
      {exchange::I(order.client_order_id),order.price,order.quantity,42,
       order.side==ExecutionSide::buy?exchange::Side::buy:exchange::Side::sell,
       exchange::OrderType::limit,exchange::TimeInForce::ioc});
   response.accepted=!force_reject && match.accepted();
   response.notices.reserve(1+match.fills.size());
   response.notices.push_back({message_id(),FeedbackKind::acknowledgement,order.client_order_id,response.accepted,0,0});
   for(const auto& fill:match.fills)
    response.notices.push_back({message_id(),FeedbackKind::fill,order.client_order_id,false,fill.price,fill.qty});
  } catch(...) {
   // If matching or response construction fails, its outcome may be ambiguous.
   // Do not execute any further commands until the venue is reconciled.
   healthy_=false;
   throw;
  }
  return {response,false};
 }
};

// Client-side write-ahead feedback receiver. Caller supplies the exact
// initial positions and registered command intents on restart. Every unique
// notice is validated against a staged tracker before the fsync boundary.
// Its original arrival time is preserved on replay; later duplicates are ignored.
class DurableExecutionReceiver {
 ExecutionTracker tracker_;
 AppendFeedbackJournal journal_;
 std::map<std::uint64_t,ExecutionNotice> seen_;
 std::size_t duplicates_{};
 bool healthy_{true};

 static void apply(ExecutionTracker& tracker,const ExecutionNotice& notice,Timestamp time) {
  if(!notice.message_id || !notice.client_order_id)
   throw std::invalid_argument("invalid notice ID");
  if(notice.kind==FeedbackKind::acknowledgement) {
   if(notice.price || notice.quantity) throw std::invalid_argument("invalid acknowledgement payload");
   tracker.acknowledge(notice.client_order_id,notice.accepted,time);
  } else if(notice.kind==FeedbackKind::fill) {
   if(notice.accepted) throw std::invalid_argument("invalid fill payload");
   tracker.fill(notice.client_order_id,notice.price,notice.quantity,time);
  } else throw std::invalid_argument("unknown feedback kind");
 }
public:
 explicit DurableExecutionReceiver(const std::filesystem::path& path,ExecutionTracker initial,
      std::size_t max_bytes=journal_default_max_bytes,JournalTailPolicy tail=JournalTailPolicy::reject)
     :tracker_(std::move(initial)),journal_(path,tail,max_bytes) {
  if(!tracker_.acknowledgements().empty() || !tracker_.fills().empty())
   throw std::invalid_argument("receiver baseline already contains feedback");
  std::uint64_t expected=1;
  for(const auto& record:journal_.take_initial()) {
   auto notice=notice_from(record);
   if(record.sequence!=expected++ || !seen_.emplace(notice.message_id,notice).second)
    throw std::invalid_argument("invalid durable feedback sequence or duplicate");
   apply(tracker_,notice,record.received_ns);
  }
  if(expected!=journal_.next_sequence()) throw std::logic_error("journal changed while recovering");
 }
 bool healthy() const { return healthy_; }
 std::size_t accepted() const { return seen_.size(); }
 std::size_t duplicates() const { return duplicates_; }
 std::uint64_t next_sequence() const { return journal_.next_sequence(); }
 const ExecutionTracker& tracker() const { return tracker_; }
 const auto& seen_notices()const{return seen_;}
 std::size_t journal_bytes()const{return journal_.size_bytes();}
 std::size_t checkpoint_records()const{return journal_.checkpoint_records();}
 bool checkpoint(void(*hook)(JournalStage)=journal_noop){
  if(!healthy_)throw std::logic_error("receiver requires recovery");
  try{return journal_.compact(hook);}catch(...){healthy_=false;throw;}
 }
 // Intent must be retained in the caller's restart baseline before this call.
 void register_order(ExecutionOrder order) {
  if(!healthy_) throw std::logic_error("receiver requires recovery");
  tracker_.register_order(order);
 }
 bool receive(const ExecutionNotice& notice,Timestamp time,
              void (*checkpoint)(JournalStage)=journal_noop) {
  if(!healthy_) throw std::logic_error("receiver requires recovery");
  try {
   auto found=seen_.find(notice.message_id);
   if(found!=seen_.end()) {
    if(found->second!=notice) throw std::invalid_argument("conflicting feedback ID");
    ++duplicates_;
    return false;
   }
   // Prototype prioritizes atomic validation over speed: copy the tracker.
   // A validation/allocation failure before append cannot alter live state.
   ExecutionTracker staged=tracker_;
   apply(staged,notice,time);
   auto [entry,inserted]=seen_.emplace(notice.message_id,notice);
   (void)inserted;
   try {
    journal_.append({journal_.next_sequence(),notice.message_id,notice.kind,notice.client_order_id,
        notice.accepted,notice.price,notice.quantity,time},checkpoint);
   } catch(...) {
    seen_.erase(entry);
    throw;
   }
   static_assert(std::is_nothrow_move_assignable_v<ExecutionTracker>);
   tracker_=std::move(staged);
   return true;
  } catch(...) {
   healthy_=false;
   throw;
  }
 }
};
}
