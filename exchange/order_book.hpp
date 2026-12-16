#pragma once
#include <map>
#include <deque>
#include <vector>
#include <cstdint>
#include <stdexcept>
#include <functional>
#include <algorithm>
namespace exchange {
using I=std::int64_t;
struct Order { I id, price, qty; };
struct Fill { I maker, taker, price, qty; };
class Book {
 std::map<I,std::deque<Order>,std::greater<I>> bids;
 std::map<I,std::deque<Order>> asks;
 template<class Opp,class Own> static std::vector<Fill> match(Order o, Opp& opp, Own& own, bool buy) {
  std::vector<Fill> fills;
  while(o.qty && !opp.empty()) {
   auto it=opp.begin(); if(buy ? it->first>o.price : it->first<o.price) break;
   auto& q=it->second; auto& maker=q.front(); I n=std::min(o.qty,maker.qty);
   fills.push_back({maker.id,o.id,maker.price,n}); o.qty-=n; maker.qty-=n;
   if(!maker.qty) q.pop_front(); if(q.empty()) opp.erase(it);
  }
  if(o.qty) own[o.price].push_back(o); return fills;
 }
 public:
 std::vector<Fill> submit(Order o,bool buy) { if(o.qty<=0||o.price<=0) throw std::invalid_argument("invalid order"); return buy?match(o,asks,bids,true):match(o,bids,asks,false); }
};
}
