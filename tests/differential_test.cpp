#include "order_book.hpp"
#include "reference_book.hpp"
#include <random>
#include <stdexcept>
using namespace exchange;void check(bool x){if(!x)throw std::runtime_error("differential mismatch");}
int main(){constexpr std::uint32_t seed=0x5eed1234;std::mt19937 rng(seed);Book fast({1,1,SelfTradePolicy::allow});ReferenceBook reference;I next=1;std::vector<I>live;
 for(int event=0;event<50000;++event){if(!live.empty()&&rng()%4==0){auto pos=std::size_t(rng()%live.size());I id=live[pos];check(fast.cancel(id)==reference.cancel(id));live.erase(live.begin()+std::ptrdiff_t(pos));}else{Order o{next++,I(95+rng()%11),I(1+rng()%100),I(1+rng()%8),rng()%2?Side::buy:Side::sell};auto a=fast.submit_order(o),b=reference.submit(o);check(a.state==b.state&&a.remaining==b.remaining&&a.fills.size()==b.fills.size());for(std::size_t i=0;i<a.fills.size();++i)check(a.fills[i].maker==b.fills[i].maker&&a.fills[i].taker==b.fills[i].taker&&a.fills[i].price==b.fills[i].price&&a.fills[i].qty==b.fills[i].qty);if(fast.lookup(o.id))live.push_back(o.id);}check(fast.orders()==reference.orders());}
}
