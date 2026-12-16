#pragma once
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <stdexcept>
#include <tuple>
#include <vector>
namespace trading{
using Value=std::int64_t;using Timestamp=std::uint64_t;using VenueId=std::uint32_t;using InstrumentId=std::uint32_t;
struct VenueConfig{VenueId venue{};Value fee_per_unit{};std::uint64_t execution_latency_ns{};};
struct TopOfBook{VenueId venue{};InstrumentId instrument{};Value bid_price{},bid_quantity{},ask_price{},ask_quantity{};std::uint64_t sequence{};Timestamp timestamp_ns{};bool valid{};};
struct RiskConfig{Value position_limit{1'000'000},max_order_quantity{100'000};};
struct ScoreWeights{Value gross_profit{1},fees{1},liquidity{0},inventory{0},quote_age{0},execution_latency{0};};
struct PrioritizerConfig{RiskConfig risk{};ScoreWeights weights{};std::uint64_t stale_after_ns{1'000'000},opportunity_ttl_ns{100'000};std::size_t top_k{8};};
struct Opportunity{InstrumentId instrument{};VenueId buy_venue{},sell_venue{};Value buy_price{},sell_price{},quantity{},gross_profit{},fees{},net_profit{},score{};Timestamp oldest_quote_ns{},estimated_completion_ns{},expires_ns{};bool saturated{};bool operator==(const Opportunity&)const=default;};
inline bool better(const Opportunity&a,const Opportunity&b){return std::tie(a.score,a.net_profit,a.quantity,b.buy_venue,b.sell_venue,b.instrument)>std::tie(b.score,b.net_profit,b.quantity,a.buy_venue,a.sell_venue,a.instrument);}
class MarketState{
 using Key=std::pair<VenueId,InstrumentId>;std::map<VenueId,VenueConfig>venues_;std::map<Key,TopOfBook>books_;std::map<InstrumentId,Value>positions_;
public:
 void add_venue(VenueConfig config){if(!config.venue||config.fee_per_unit<0||!venues_.emplace(config.venue,config).second)throw std::invalid_argument("invalid venue");}
 bool update(TopOfBook quote){if(!venues_.contains(quote.venue)||!quote.instrument||!quote.sequence||quote.timestamp_ns==std::numeric_limits<Timestamp>::max()||quote.bid_price<=0||quote.ask_price<=0||quote.bid_price>=quote.ask_price||quote.bid_quantity<=0||quote.ask_quantity<=0)throw std::invalid_argument("invalid quote");auto key=Key{quote.venue,quote.instrument};auto found=books_.find(key);if(found==books_.end()&&quote.sequence!=1){quote.valid=false;books_[key]=quote;return false;}if(found!=books_.end()&&(!found->second.valid||quote.sequence!=found->second.sequence+1)){found->second.valid=false;return false;}quote.valid=true;books_[key]=quote;return true;}
 void recover(TopOfBook snapshot){if(!venues_.contains(snapshot.venue)||!snapshot.instrument||!snapshot.sequence||snapshot.bid_price<=0||snapshot.ask_price<=snapshot.bid_price||snapshot.bid_quantity<=0||snapshot.ask_quantity<=0)throw std::invalid_argument("invalid snapshot");snapshot.valid=true;books_[{snapshot.venue,snapshot.instrument}]=snapshot;}
 void set_position(InstrumentId instrument,Value position){if(!instrument)throw std::invalid_argument("invalid instrument");positions_[instrument]=position;}
 Value position(InstrumentId instrument)const{auto i=positions_.find(instrument);return i==positions_.end()?0:i->second;}
 const auto&books()const{return books_;}const VenueConfig&venue(VenueId id)const{return venues_.at(id);}
};
struct Arithmetic{
 bool saturated{};
 Value add(Value a,Value b){if(b>0&&a>std::numeric_limits<Value>::max()-b){saturated=true;return std::numeric_limits<Value>::max();}if(b<0&&a<std::numeric_limits<Value>::min()-b){saturated=true;return std::numeric_limits<Value>::min();}return a+b;}
 Value sub(Value a,Value b){if(b>0&&a<std::numeric_limits<Value>::min()+b){saturated=true;return std::numeric_limits<Value>::min();}if(b<0&&a>std::numeric_limits<Value>::max()+b){saturated=true;return std::numeric_limits<Value>::max();}return a-b;}
 Value mul(Value a,Value b){if(!a||!b)return 0;if((a==-1&&b==std::numeric_limits<Value>::min())||(b==-1&&a==std::numeric_limits<Value>::min())){saturated=true;return std::numeric_limits<Value>::max();}if(a>0&&b>0&&a>std::numeric_limits<Value>::max()/b){saturated=true;return std::numeric_limits<Value>::max();}if(a>0&&b<0&&b<std::numeric_limits<Value>::min()/a){saturated=true;return std::numeric_limits<Value>::min();}if(a<0&&b>0&&a<std::numeric_limits<Value>::min()/b){saturated=true;return std::numeric_limits<Value>::min();}if(a<0&&b<0&&a<std::numeric_limits<Value>::max()/b){saturated=true;return std::numeric_limits<Value>::max();}return a*b;}
};
inline Opportunity evaluate(const MarketState&state,const PrioritizerConfig&config,const TopOfBook&buy,const TopOfBook&sell,Timestamp now){
 if(!buy.valid||!sell.valid||buy.instrument!=sell.instrument||buy.venue==sell.venue||buy.ask_price>=sell.bid_price||buy.timestamp_ns>now||sell.timestamp_ns>now)return{};
 auto buy_age=now-buy.timestamp_ns;auto sell_age=now-sell.timestamp_ns;
 if(buy_age>config.stale_after_ns||sell_age>config.stale_after_ns)return{};
 auto position=state.position(buy.instrument);
 if(position>config.risk.position_limit||position<-config.risk.position_limit)return{};
 Arithmetic arithmetic;Value long_room=arithmetic.sub(config.risk.position_limit,position);Value short_room=arithmetic.add(config.risk.position_limit,position);
 Value quantity=std::min({buy.ask_quantity,sell.bid_quantity,config.risk.max_order_quantity,long_room,short_room});
 if(quantity<=0)return{};
 Value spread=arithmetic.sub(sell.bid_price,buy.ask_price);Value gross=arithmetic.mul(spread,quantity);
 Value fee_per_unit=arithmetic.add(state.venue(buy.venue).fee_per_unit,state.venue(sell.venue).fee_per_unit);Value fees=arithmetic.mul(fee_per_unit,quantity);Value net=arithmetic.sub(gross,fees);
 if(net<=0)return{};
 Value score{};score=arithmetic.add(score,arithmetic.mul(gross,config.weights.gross_profit));score=arithmetic.sub(score,arithmetic.mul(fees,config.weights.fees));score=arithmetic.add(score,arithmetic.mul(quantity,config.weights.liquidity));
 Value absolute_position=position<0?(position==std::numeric_limits<Value>::min()?std::numeric_limits<Value>::max():-position):position;Value exposure=arithmetic.mul(absolute_position,quantity);score=arithmetic.sub(score,arithmetic.mul(exposure,config.weights.inventory));
 Value age=Value(std::min<std::uint64_t>(std::max(buy_age,sell_age),std::uint64_t(std::numeric_limits<Value>::max())));score=arithmetic.sub(score,arithmetic.mul(age,config.weights.quote_age));
 auto buy_latency=state.venue(buy.venue).execution_latency_ns;auto sell_latency=state.venue(sell.venue).execution_latency_ns;auto latency_u=buy_latency>std::numeric_limits<std::uint64_t>::max()-sell_latency?std::numeric_limits<std::uint64_t>::max():buy_latency+sell_latency;Value latency=Value(std::min<std::uint64_t>(latency_u,std::uint64_t(std::numeric_limits<Value>::max())));score=arithmetic.sub(score,arithmetic.mul(latency,config.weights.execution_latency));
 Timestamp completion=latency_u>std::numeric_limits<Timestamp>::max()-now?std::numeric_limits<Timestamp>::max():now+latency_u;Timestamp expiry=config.opportunity_ttl_ns>std::numeric_limits<Timestamp>::max()-now?std::numeric_limits<Timestamp>::max():now+config.opportunity_ttl_ns;
 return{buy.instrument,buy.venue,sell.venue,buy.ask_price,sell.bid_price,quantity,gross,fees,net,score,std::min(buy.timestamp_ns,sell.timestamp_ns),completion,expiry,arithmetic.saturated};
}
class Prioritizer{
 PrioritizerConfig config_;
 struct BetterComparator{bool operator()(const Opportunity&a,const Opportunity&b)const{return better(a,b);}};
public:explicit Prioritizer(PrioritizerConfig config):config_(config){if(!config.top_k||config.risk.position_limit<0||config.risk.max_order_quantity<=0)throw std::invalid_argument("invalid prioritizer configuration");}
 std::vector<Opportunity>rank(const MarketState&state,Timestamp now)const{std::priority_queue<Opportunity,std::vector<Opportunity>,BetterComparator>heap;for(const auto&[buy_key,buy]:state.books())for(const auto&[sell_key,sell]:state.books()){(void)buy_key;(void)sell_key;auto opportunity=evaluate(state,config_,buy,sell,now);if(!opportunity.quantity)continue;if(heap.size()<config_.top_k)heap.push(opportunity);else if(better(opportunity,heap.top())){heap.pop();heap.push(opportunity);}}std::vector<Opportunity>out;out.reserve(heap.size());while(!heap.empty()){out.push_back(heap.top());heap.pop();}std::reverse(out.begin(),out.end());return out;}
 };
}
