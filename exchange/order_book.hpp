#pragma once
#include <map>
#include <list>
#include <unordered_map>
#include <vector>
#include <optional>
#include <cstdint>
#include <stdexcept>
#include <algorithm>
namespace exchange {
using I=std::int64_t;
struct Order { I id,price,qty; };
struct Fill { I maker,taker,price,qty; bool operator==(const Fill&) const=default; };
class Book {
 using Queue=std::list<Order>;
 using Levels=std::map<I,Queue>;
 struct Location {bool buy; I price; Queue::iterator node;};
 Levels bids,asks;
 std::unordered_map<I,Location> live;
 I last_id=0;
 Levels& side(bool buy){return buy?bids:asks;}
 std::vector<Fill> execute(Order o,bool buy){
  auto& opp=side(!buy); auto& own=side(buy);
  std::vector<Fill> fills;
  while(o.qty && !opp.empty()){
   auto level=buy?opp.begin():std::prev(opp.end());
   if(buy?level->first>o.price:level->first<o.price) break;
   auto& q=level->second; auto& m=q.front();
   I n=std::min(o.qty,m.qty);
   fills.push_back({m.id,o.id,m.price,n}); o.qty-=n;m.qty-=n;
   if(!m.qty){live.erase(m.id);q.pop_front();}
   if(q.empty())opp.erase(level);
  }
  if(o.qty){auto& q=own[o.price];q.push_back(o);live.emplace(o.id,Location{buy,o.price,std::prev(q.end())});}
  return fills;
 }
public:
 Book()=default;
 Book(const Book&)=delete; Book& operator=(const Book&)=delete;
 std::vector<Fill> submit(Order o,bool buy){
  if(o.id<=last_id||o.price<=0||o.qty<=0)throw std::invalid_argument("invalid order or nonmonotonic ID");
  last_id=o.id;return execute(o,buy);
 }
 bool cancel(I id){
  auto it=live.find(id);if(it==live.end())return false;
  auto loc=it->second;auto& levels=side(loc.buy);auto l=levels.find(loc.price);
  l->second.erase(loc.node);if(l->second.empty())levels.erase(l);live.erase(it);return true;
 }
 std::vector<Fill> amend(I id,I price,I qty){
  if(price<=0||qty<=0)throw std::invalid_argument("invalid amendment");
  auto it=live.find(id);if(it==live.end())throw std::invalid_argument("unknown order");
  auto loc=it->second;
  if(price==loc.price&&qty<=loc.node->qty){loc.node->qty=qty;return {};}
  cancel(id);return execute({id,price,qty},loc.buy);
 }
 std::optional<Order> lookup(I id)const{auto it=live.find(id);if(it==live.end())return {};return *it->second.node;}
 std::optional<I> best(bool buy)const{const auto& s=buy?bids:asks;if(s.empty())return {};return buy?s.rbegin()->first:s.begin()->first;}
 std::size_t size()const{return live.size();}
};
}
