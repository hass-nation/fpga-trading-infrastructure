#pragma once
#include "order_book.hpp"
#include <limits>
#include <unordered_map>
namespace exchange{
// Bounded-price, bounded-capacity experiment: direct-addressed levels and intrusive pooled FIFO nodes.
class PooledBook{
 static constexpr std::uint32_t none=std::numeric_limits<std::uint32_t>::max();
 struct Node{Order order{};std::uint32_t previous{none},next{none};};
 struct Level{std::uint32_t head{none},tail{none};};
 I minimum_,maximum_;std::vector<Level>bids_,asks_;std::vector<Node>nodes_;std::vector<std::uint32_t>free_;std::unordered_map<I,std::uint32_t>live_;
 std::size_t offset(I price)const{return std::size_t(price-minimum_);}std::vector<Level>&levels(Side side){return side==Side::buy?bids_:asks_;}
 std::uint32_t allocate(){if(free_.empty())throw std::overflow_error("order pool exhausted");auto index=free_.back();free_.pop_back();return index;}
 void release(std::uint32_t index){free_.push_back(index);}
 void unlink(std::vector<Level>&side,I price,std::uint32_t index){auto&level=side[offset(price)];auto&node=nodes_[index];if(node.previous==none)level.head=node.next;else nodes_[node.previous].next=node.next;if(node.next==none)level.tail=node.previous;else nodes_[node.next].previous=node.previous;live_.erase(node.order.id);release(index);}
 std::optional<I>best_price(Side side)const{const auto&ls=side==Side::buy?bids_:asks_;if(side==Side::buy){for(std::size_t i=ls.size();i-->0;)if(ls[i].head!=none)return minimum_+I(i);}else for(std::size_t i=0;i<ls.size();++i)if(ls[i].head!=none)return minimum_+I(i);return{};}
public:
 PooledBook(I minimum_price,I maximum_price,std::size_t capacity):minimum_(minimum_price),maximum_(maximum_price),bids_(std::size_t(maximum_price-minimum_price+1)),asks_(bids_.size()),nodes_(capacity){if(minimum_price<=0||maximum_price<minimum_price||!capacity)throw std::invalid_argument("invalid pooled book configuration");free_.reserve(capacity);for(std::size_t i=capacity;i-->0;)free_.push_back(std::uint32_t(i));live_.reserve(capacity);}
 SubmitResult submit(Order order){if(order.id<=0||order.qty<=0||order.type!=OrderType::limit||order.tif!=TimeInForce::gtc||order.price<minimum_||order.price>maximum_||live_.contains(order.id))throw std::invalid_argument("invalid pooled order");SubmitResult result{OrderState::accepted,order.qty,{}};Side opposite=order.side==Side::buy?Side::sell:Side::buy;auto&opp=levels(opposite);
  while(order.qty){auto price=best_price(opposite);if(!price||(order.side==Side::buy?*price>order.price:*price<order.price))break;auto index=opp[offset(*price)].head;while(index!=none&&order.qty){auto next=nodes_[index].next;I quantity=std::min(order.qty,nodes_[index].order.qty);result.fills.push_back({nodes_[index].order.id,order.id,*price,quantity,0});order.qty-=quantity;nodes_[index].order.qty-=quantity;if(!nodes_[index].order.qty)unlink(opp,*price,index);index=next;}}
  result.remaining=order.qty;if(!order.qty)result.state=OrderState::filled;else if(!result.fills.empty())result.state=OrderState::partially_filled;if(order.qty){auto index=allocate();nodes_[index]={order,none,none};auto&level=levels(order.side)[offset(order.price)];nodes_[index].previous=level.tail;if(level.tail==none)level.head=index;else nodes_[level.tail].next=index;level.tail=index;live_.emplace(order.id,index);}return result;}
 bool cancel(I id){auto found=live_.find(id);if(found==live_.end())return false;auto index=found->second;auto order=nodes_[index].order;unlink(levels(order.side),order.price,index);return true;}
 std::optional<Order>lookup(I id)const{auto found=live_.find(id);return found==live_.end()?std::nullopt:std::optional<Order>(nodes_[found->second].order);}std::size_t size()const{return live_.size();}std::size_t capacity()const{return nodes_.size();}
 std::vector<Order>orders()const{std::vector<Order>out;out.reserve(live_.size());for(const auto&[id,index]:live_){(void)id;out.push_back(nodes_[index].order);}std::sort(out.begin(),out.end(),[](const Order&a,const Order&b){return a.id<b.id;});return out;}
};}
