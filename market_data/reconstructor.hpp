#pragma once
#include "binary_codec.hpp"
#include <map>
#include <optional>
#include <unordered_map>
namespace market_data{
class GapError:public std::runtime_error{public:using std::runtime_error::runtime_error;};
class Reconstructor{
 std::unordered_map<std::uint64_t,Message> live_,snapshot_;SequenceTracker sequence_;bool stale_{},snapshotting_{};
 void apply_to(std::unordered_map<std::uint64_t,Message>&book,const Message&m){if(m.type==MessageType::add){if(!m.order_id||m.price<=0||m.quantity<=0||book.contains(m.order_id))throw std::invalid_argument("invalid add");book.emplace(m.order_id,m);}else if(m.type==MessageType::cancel){if(book.erase(m.order_id)!=1)throw std::invalid_argument("unknown cancel");}else if(m.type==MessageType::trade){auto i=book.find(m.order_id);if(i==book.end()||m.quantity<=0||m.quantity>i->second.quantity)throw std::invalid_argument("invalid trade");i->second.quantity-=m.quantity;if(!i->second.quantity)book.erase(i);}}
public:
 void apply(const Message&m){
  if(m.type==MessageType::snapshot_begin){snapshot_.clear();snapshotting_=true;sequence_.recover(m.sequence+1);return;}
  if(!sequence_.accept(m.sequence)){stale_=true;throw GapError("market data sequence gap");}
  if(m.type==MessageType::snapshot_end){if(!snapshotting_)throw std::invalid_argument("snapshot end without begin");live_.swap(snapshot_);snapshot_.clear();snapshotting_=false;stale_=false;return;}
  if(stale_&&!snapshotting_)throw GapError("incremental stream is stale");
  apply_to(snapshotting_?snapshot_:live_,m);
 }
 bool stale()const{return stale_;}bool snapshotting()const{return snapshotting_;}std::size_t size()const{return live_.size();}
 std::optional<std::int64_t>best(std::uint32_t instrument,std::uint8_t side)const{std::optional<std::int64_t>out;for(const auto&[id,m]:live_){(void)id;if(m.instrument!=instrument||m.side!=side)continue;if(!out||(side==0?m.price>*out:m.price<*out))out=m.price;}return out;}
};}
