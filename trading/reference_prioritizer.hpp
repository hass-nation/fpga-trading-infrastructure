#pragma once
#include "opportunity.hpp"
#include <cmath>
namespace trading{
inline Value reference_value(long double value){if(value>static_cast<long double>(std::numeric_limits<Value>::max())||value<static_cast<long double>(std::numeric_limits<Value>::min()))throw std::overflow_error("reference arithmetic overflow");return static_cast<Value>(value);}
inline Opportunity reference_evaluate(const MarketState&state,const PrioritizerConfig&config,const TopOfBook&buy,const TopOfBook&sell,Timestamp now){
 if(!buy.valid||!sell.valid||buy.instrument!=sell.instrument||buy.venue==sell.venue||buy.ask_price>=sell.bid_price||buy.timestamp_ns>now||sell.timestamp_ns>now)return{};
 auto age=std::max(now-buy.timestamp_ns,now-sell.timestamp_ns);if(age>config.stale_after_ns)return{};auto position=state.position(buy.instrument);if(std::abs(static_cast<long double>(position))>config.risk.position_limit)return{};
 auto room=std::min(static_cast<long double>(config.risk.position_limit)-position,static_cast<long double>(config.risk.position_limit)+position);Value quantity=reference_value(std::min({static_cast<long double>(buy.ask_quantity),static_cast<long double>(sell.bid_quantity),static_cast<long double>(config.risk.max_order_quantity),room}));if(quantity<=0)return{};
 Value gross=reference_value(static_cast<long double>(sell.bid_price-buy.ask_price)*quantity);Value fees=reference_value((static_cast<long double>(state.venue(buy.venue).fee_per_unit)+state.venue(sell.venue).fee_per_unit)*quantity);Value net=reference_value(static_cast<long double>(gross)-fees);if(net<=0)return{};
 long double score=static_cast<long double>(gross)*config.weights.gross_profit-static_cast<long double>(fees)*config.weights.fees+static_cast<long double>(quantity)*config.weights.liquidity-std::abs(static_cast<long double>(position))*quantity*config.weights.inventory-static_cast<long double>(age)*config.weights.quote_age;
 auto buy_latency=state.venue(buy.venue).execution_latency_ns;auto sell_latency=state.venue(sell.venue).execution_latency_ns;auto latency=buy_latency>std::numeric_limits<Timestamp>::max()-sell_latency?std::numeric_limits<Timestamp>::max():buy_latency+sell_latency;score-=static_cast<long double>(latency)*config.weights.execution_latency;Value fixed_score=reference_value(score);auto completion=latency>std::numeric_limits<Timestamp>::max()-now?std::numeric_limits<Timestamp>::max():now+latency;auto expiry=config.opportunity_ttl_ns>std::numeric_limits<Timestamp>::max()-now?std::numeric_limits<Timestamp>::max():now+config.opportunity_ttl_ns;
 return{buy.instrument,buy.venue,sell.venue,buy.ask_price,sell.bid_price,quantity,gross,fees,net,fixed_score,std::min(buy.timestamp_ns,sell.timestamp_ns),completion,expiry,false};
}
class ReferencePrioritizer{PrioritizerConfig config_;public:explicit ReferencePrioritizer(PrioritizerConfig config):config_(config){}
 std::vector<Opportunity>rank(const MarketState&state,Timestamp now)const{std::vector<Opportunity>all;for(const auto&[buy_key,buy]:state.books())for(const auto&[sell_key,sell]:state.books()){(void)buy_key;(void)sell_key;auto opportunity=reference_evaluate(state,config_,buy,sell,now);if(opportunity.quantity)all.push_back(opportunity);}std::stable_sort(all.begin(),all.end(),better);if(all.size()>config_.top_k)all.resize(config_.top_k);return all;}};
}
