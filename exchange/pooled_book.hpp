#pragma once
#include "order_book.hpp"
#include <limits>
#include <bit>
#include <unordered_map>
namespace exchange{
// Bounded-price, bounded-capacity experiment: direct-addressed levels and intrusive pooled FIFO nodes.
class PooledBook{
 static constexpr std::uint32_t none=std::numeric_limits<std::uint32_t>::max();
 struct Node{Order order{};std::uint32_t previous{none},next{none};};
 struct Level{std::uint32_t head{none},tail{none};};
 class Occupancy {
  std::vector<std::vector<std::uint64_t>> layers;
 public:
  explicit Occupancy(std::size_t n){do{n=n/64+(n%64!=0);layers.emplace_back(n,0);}while(n>1);}
  void set(std::size_t i,bool present){for(auto& layer:layers){auto word=i/64;auto mask=std::uint64_t{1}<<(i%64);auto before=layer[word];if(present)layer[word]|=mask;else layer[word]&=~mask;if((before!=0)==(layer[word]!=0))break;i=word;}}
  std::optional<std::size_t> best(bool high)const{if(!layers.back()[0])return {};std::size_t i=0;for(std::size_t l=layers.size();l-->0;){auto w=layers[l][i];i=i*64+(high?63-std::countl_zero(w):std::countr_zero(w));}return i;}
 };
 static std::size_t checked_levels(I lo,I hi,std::size_t capacity){if(lo<=0||hi<lo||!capacity||capacity>none)throw std::invalid_argument("invalid pooled book configuration");auto n=std::uint64_t(hi)-std::uint64_t(lo)+1;if(n>std::vector<Level>().max_size())throw std::length_error("price ladder too large");return std::size_t(n);}
 I minimum_,maximum_;std::vector<Level>bids_,asks_;Occupancy bid_index_,ask_index_;std::vector<Node>nodes_;std::vector<std::uint32_t>free_;std::unordered_map<I,std::uint32_t>live_;
 std::size_t offset(I price)const{return std::size_t(price-minimum_);}std::vector<Level>&levels(Side side){return side==Side::buy?bids_:asks_;}
 std::uint32_t allocate(){if(free_.empty())throw std::overflow_error("order pool exhausted");auto index=free_.back();free_.pop_back();return index;}
 void release(std::uint32_t index){free_.push_back(index);}
 void unlink(std::vector<Level>&side,I price,std::uint32_t index){auto&level=side[offset(price)];auto&node=nodes_[index];if(node.previous==none)level.head=node.next;else nodes_[node.previous].next=node.next;if(node.next==none)level.tail=node.previous;else nodes_[node.next].previous=node.previous;if(level.head==none)(&side==&bids_?bid_index_:ask_index_).set(offset(price),false);live_.erase(node.order.id);release(index);}
 std::optional<I>best_price(Side side)const{auto i=(side==Side::buy?bid_index_:ask_index_).best(side==Side::buy);return i?std::optional<I>(minimum_+I(*i)):std::nullopt;}
public:
 PooledBook(I minimum_price,I maximum_price,std::size_t capacity):minimum_(minimum_price),maximum_(maximum_price),bids_(checked_levels(minimum_price,maximum_price,capacity)),asks_(bids_.size()),bid_index_(bids_.size()),ask_index_(asks_.size()),nodes_(capacity){free_.reserve(capacity);for(std::size_t i=capacity;i-->0;)free_.push_back(std::uint32_t(i));live_.reserve(capacity);}
 SubmitResult submit(Order order){if(order.id<=0||order.qty<=0||order.type!=OrderType::limit||order.tif!=TimeInForce::gtc||order.price<minimum_||order.price>maximum_||live_.contains(order.id))throw std::invalid_argument("invalid pooled order");SubmitResult result{OrderState::accepted,order.qty,{}};Side opposite=order.side==Side::buy?Side::sell:Side::buy;auto&opp=levels(opposite);
  while(order.qty){auto price=best_price(opposite);if(!price||(order.side==Side::buy?*price>order.price:*price<order.price))break;auto index=opp[offset(*price)].head;while(index!=none&&order.qty){auto next=nodes_[index].next;I quantity=std::min(order.qty,nodes_[index].order.qty);result.fills.push_back({nodes_[index].order.id,order.id,*price,quantity,0});order.qty-=quantity;nodes_[index].order.qty-=quantity;if(!nodes_[index].order.qty)unlink(opp,*price,index);index=next;}}
  result.remaining=order.qty;if(!order.qty)result.state=OrderState::filled;else if(!result.fills.empty())result.state=OrderState::partially_filled;if(order.qty){auto index=allocate();nodes_[index]={order,none,none};auto&level=levels(order.side)[offset(order.price)];nodes_[index].previous=level.tail;if(level.tail==none){level.head=index;(order.side==Side::buy?bid_index_:ask_index_).set(offset(order.price),true);}else nodes_[level.tail].next=index;level.tail=index;live_.emplace(order.id,index);}return result;}
 bool cancel(I id){auto found=live_.find(id);if(found==live_.end())return false;auto index=found->second;auto order=nodes_[index].order;unlink(levels(order.side),order.price,index);return true;}
 std::optional<Order>lookup(I id)const{auto found=live_.find(id);return found==live_.end()?std::nullopt:std::optional<Order>(nodes_[found->second].order);}std::size_t size()const{return live_.size();}std::size_t capacity()const{return nodes_.size();}
 std::vector<Order>orders()const{std::vector<Order>out;out.reserve(live_.size());for(const auto&[id,index]:live_){(void)id;out.push_back(nodes_[index].order);}std::sort(out.begin(),out.end(),[](const Order&a,const Order&b){return a.id<b.id;});return out;}
};}
