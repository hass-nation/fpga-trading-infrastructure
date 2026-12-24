#pragma once
#include <algorithm>
#include <cstdint>
#include <list>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace exchange {
using I=std::int64_t; using Sequence=std::uint64_t;
enum class Side:std::uint8_t{buy,sell}; enum class OrderType:std::uint8_t{limit,market}; enum class TimeInForce:std::uint8_t{gtc,ioc,fok};
enum class SelfTradePolicy:std::uint8_t{allow,cancel_aggressor,cancel_resting}; enum class OrderState:std::uint8_t{accepted,partially_filled,filled,cancelled,rejected};
struct Order{I id{},price{},qty{},participant{};Side side{Side::buy};OrderType type{OrderType::limit};TimeInForce tif{TimeInForce::gtc};bool operator==(const Order&)const=default;};
struct Fill{I maker{},taker{},price{},qty{};Sequence sequence{};bool operator==(const Fill&)const=default;};
struct RiskLimits{I max_order_qty{1'000'000},max_notional{1'000'000'000'000LL};};
struct InstrumentConfig{I tick_size{1},lot_size{1};SelfTradePolicy self_trade{SelfTradePolicy::cancel_aggressor};};
struct PriceLevel{I price{},quantity{};bool operator==(const PriceLevel&)const=default;};
struct BookSnapshot{InstrumentConfig config;RiskLimits risk;Sequence sequence{};std::vector<I> historical;std::vector<Order> fifo;};
struct SubmitResult{OrderState state{OrderState::rejected};I remaining{};std::vector<Fill> fills;};
class Book{
 using Queue=std::list<Order>;using Levels=std::map<I,Queue>;struct Location{Side side;I price;Queue::iterator node;};
 Levels bids_,asks_;std::unordered_map<I,Location> live_;std::unordered_set<I> used_ids_;InstrumentConfig config_;RiskLimits risk_;Sequence sequence_{};
 Levels& levels(Side s){return s==Side::buy?bids_:asks_;}const Levels& levels(Side s)const{return s==Side::buy?bids_:asks_;}static Side opposite(Side s){return s==Side::buy?Side::sell:Side::buy;}
 bool crosses(const Order&o,I p)const{return o.type==OrderType::market||(o.side==Side::buy?p<=o.price:p>=o.price);}
 // FOK must predict the actual price-time traversal, including STP.
 // Subtract from demand rather than adding available quantities (which can overflow).
 bool fully_executable(const Order& o) const {
  I remaining = o.qty;
  const auto& opp = levels(opposite(o.side));
  auto visit = [&](const auto& level) {
   for (const auto& resting : level.second) {
    if (resting.participant == o.participant && config_.self_trade != SelfTradePolicy::allow) {
     if (config_.self_trade == SelfTradePolicy::cancel_aggressor) return false;
     continue; // cancel_resting removes this order without executing it
    }
    remaining -= std::min(remaining, resting.qty);
    if (remaining == 0) return true;
   }
   return true;
  };
  if (o.side == Side::buy) {
   for (auto it = opp.begin(); it != opp.end() && crosses(o, it->first); ++it) {
    if (!visit(*it)) return false;
    if (remaining == 0) return true;
   }
  } else {
   for (auto it = opp.rbegin(); it != opp.rend() && crosses(o, it->first); ++it) {
    if (!visit(*it)) return false;
    if (remaining == 0) return true;
   }
  }
  return false;
 }
 void validate(const Order&o,bool replacing=false)const{if(o.id<=0||o.qty<=0||o.qty>risk_.max_order_qty)throw std::invalid_argument("risk: invalid quantity");if(o.qty%config_.lot_size)throw std::invalid_argument("risk: lot size");if(o.type==OrderType::limit&&(o.price<=0||o.price%config_.tick_size))throw std::invalid_argument("risk: tick size");if(o.type==OrderType::market&&o.tif==TimeInForce::gtc)throw std::invalid_argument("market order cannot rest");if(o.type==OrderType::limit&&o.price>risk_.max_notional/o.qty)throw std::invalid_argument("risk: notional");if(!replacing&&used_ids_.contains(o.id))throw std::invalid_argument("duplicate order ID");}
public:
 explicit Book(InstrumentConfig c={},RiskLimits r={}):config_(c),risk_(r){if(c.tick_size<=0||c.lot_size<=0)throw std::invalid_argument("invalid instrument configuration");}Book(const Book&)=delete;Book&operator=(const Book&)=delete;
 SubmitResult submit_order(Order o){validate(o);used_ids_.insert(o.id);++sequence_;if(o.tif==TimeInForce::fok&&!fully_executable(o))return{OrderState::cancelled,o.qty,{}};SubmitResult result{OrderState::accepted,o.qty,{}};auto&opp=levels(opposite(o.side));
  while(o.qty&&!opp.empty()){auto level=o.side==Side::buy?opp.begin():std::prev(opp.end());if(!crosses(o,level->first))break;auto node=level->second.begin();while(node!=level->second.end()&&o.qty){if(node->participant==o.participant&&config_.self_trade!=SelfTradePolicy::allow){if(config_.self_trade==SelfTradePolicy::cancel_aggressor){result.state=OrderState::cancelled;result.remaining=o.qty;return result;}live_.erase(node->id);node=level->second.erase(node);continue;}I q=std::min(o.qty,node->qty);result.fills.push_back({node->id,o.id,node->price,q,++sequence_});o.qty-=q;node->qty-=q;if(!node->qty){live_.erase(node->id);node=level->second.erase(node);}else ++node;}if(level->second.empty())opp.erase(level);}
  result.remaining=o.qty;if(!o.qty)result.state=OrderState::filled;else if(!result.fills.empty())result.state=OrderState::partially_filled;if(o.qty&&o.type==OrderType::limit&&o.tif==TimeInForce::gtc){auto&q=levels(o.side)[o.price];q.push_back(o);live_.emplace(o.id,Location{o.side,o.price,std::prev(q.end())});}else if(o.qty)result.state=OrderState::cancelled;return result;}
 std::vector<Fill>submit(Order o,bool buy){o.side=buy?Side::buy:Side::sell;if(!o.participant)o.participant=o.id;return submit_order(o).fills;}
 bool cancel(I id){auto i=live_.find(id);if(i==live_.end())return false;auto loc=i->second;auto&ls=levels(loc.side);auto l=ls.find(loc.price);l->second.erase(loc.node);if(l->second.empty())ls.erase(l);live_.erase(i);++sequence_;return true;}
 SubmitResult amend_order(I id, I price, I qty) {
  auto i = live_.find(id);
  if (i == live_.end()) throw std::invalid_argument("unknown order");
  Order replacement = *i->second.node;
  replacement.price = price;
  replacement.qty = qty;
  // A risk rejection must leave the original live order, ID and sequence intact.
  validate(replacement, true);
  if (price == i->second.node->price && qty <= i->second.node->qty) {
   i->second.node->qty = qty;
   ++sequence_;
   return {OrderState::accepted, qty, {}};
  }
  // Valid reprice/increase loses priority; preserve historical ID ownership.
  used_ids_.erase(id);
  cancel(id);
  return submit_order(replacement);
 }
 std::vector<Fill>amend(I id,I p,I q){return amend_order(id,p,q).fills;}std::optional<Order>lookup(I id)const{auto i=live_.find(id);return i==live_.end()?std::nullopt:std::optional<Order>(*i->second.node);}std::optional<I>best(bool buy)const{const auto&ls=levels(buy?Side::buy:Side::sell);if(ls.empty())return{};return buy?ls.rbegin()->first:ls.begin()->first;}std::size_t size()const{return live_.size();}Sequence sequence()const{return sequence_;}
 // Aggregate only the best queue, using checked arithmetic.
 std::optional<PriceLevel> best_level(Side side) const {
  const auto& book = levels(side);
  if (book.empty()) return {};
  const auto& [price, queue] = side == Side::buy ? *book.rbegin() : *book.begin();
  I total = 0;
  for (const auto& order : queue) {
   if (order.qty > std::numeric_limits<I>::max() - total)
    throw std::overflow_error("best level quantity overflow");
   total += order.qty;
  }
  return PriceLevel{price, total};
 }
 BookSnapshot snapshot() const {
  BookSnapshot result{config_,risk_,sequence_,{},{}};
  result.historical.assign(used_ids_.begin(),used_ids_.end());
  std::sort(result.historical.begin(),result.historical.end());
  auto copy=[&](const Levels& ls){for(const auto& [price,queue]:ls){(void)price;result.fifo.insert(result.fifo.end(),queue.begin(),queue.end());}};
  copy(bids_);copy(asks_);return result;
 }
 // Restore into a newly configured, empty book. Preserve list order, not
 // sorted order IDs, because amendments can change time priority.
 void restore(const BookSnapshot& state) {
  if(sequence_||!live_.empty()||!used_ids_.empty()||
     config_.tick_size!=state.config.tick_size||config_.lot_size!=state.config.lot_size||
     config_.self_trade!=state.config.self_trade||risk_.max_order_qty!=state.risk.max_order_qty||
     risk_.max_notional!=state.risk.max_notional||state.sequence<state.historical.size())
   throw std::invalid_argument("invalid book snapshot state");
  Book staged(config_,risk_);
  std::unordered_set<I> history;
  for(auto id:state.historical)if(id<=0||!history.insert(id).second)
   throw std::invalid_argument("invalid historical ID");
  for(const auto& o:state.fifo){
   if((o.side!=Side::buy&&o.side!=Side::sell)||o.type!=OrderType::limit||o.tif!=TimeInForce::gtc||
      !history.contains(o.id)||staged.live_.contains(o.id))throw std::invalid_argument("invalid resting snapshot order");
   staged.validate(o);
   auto& q=staged.levels(o.side)[o.price];q.push_back(o);
   staged.live_.emplace(o.id,Location{o.side,o.price,std::prev(q.end())});
  }
  if(!staged.bids_.empty()&&!staged.asks_.empty()&&staged.bids_.rbegin()->first>=staged.asks_.begin()->first)
   throw std::invalid_argument("crossed book snapshot");
  bids_.swap(staged.bids_);asks_.swap(staged.asks_);live_.swap(staged.live_);
  used_ids_.swap(history);sequence_=state.sequence;
 }
 std::vector<Order> orders()const{std::vector<Order>out;out.reserve(live_.size());auto copy=[&](const Levels&ls){for(const auto&[price,queue]:ls){(void)price;out.insert(out.end(),queue.begin(),queue.end());}};copy(bids_);copy(asks_);std::sort(out.begin(),out.end(),[](const Order&a,const Order&b){return a.id<b.id;});return out;}
};}
