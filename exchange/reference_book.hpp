#pragma once
#include "order_book.hpp"
#include <algorithm>
#include <deque>
#include <stdexcept>
namespace exchange{
// Deliberately simple O(n) oracle. It shares value types, not matching data structures.
class ReferenceBook{
 std::deque<Order> orders_;std::unordered_set<I> used_;
 static bool crosses(const Order&o,const Order&r){return o.side!=r.side&&(o.type==OrderType::market||(o.side==Side::buy?o.price>=r.price:o.price<=r.price));}
 auto best_match(const Order&o){return std::min_element(orders_.begin(),orders_.end(),[&](const Order&a,const Order&b){bool ac=crosses(o,a),bc=crosses(o,b);if(ac!=bc)return ac;if(!ac)return false;if(a.price!=b.price)return o.side==Side::buy?a.price<b.price:a.price>b.price;return false;});}
public:
 SubmitResult submit(Order o){if(o.id<=0||o.qty<=0||used_.contains(o.id))throw std::invalid_argument("invalid reference order");used_.insert(o.id);SubmitResult result{OrderState::accepted,o.qty,{}};while(o.qty){auto it=best_match(o);if(it==orders_.end()||!crosses(o,*it))break;I q=std::min(o.qty,it->qty);result.fills.push_back({it->id,o.id,it->price,q,0});o.qty-=q;it->qty-=q;if(!it->qty)orders_.erase(it);}result.remaining=o.qty;if(!o.qty)result.state=OrderState::filled;else if(!result.fills.empty())result.state=OrderState::partially_filled;if(o.qty&&o.type==OrderType::limit&&o.tif==TimeInForce::gtc)orders_.push_back(o);else if(o.qty)result.state=OrderState::cancelled;return result;}
 bool cancel(I id){auto i=std::find_if(orders_.begin(),orders_.end(),[&](const Order&o){return o.id==id;});if(i==orders_.end())return false;orders_.erase(i);return true;}
 std::vector<Order>orders()const{std::vector<Order>out(orders_.begin(),orders_.end());std::sort(out.begin(),out.end(),[](const Order&a,const Order&b){return a.id<b.id;});return out;}
};}
