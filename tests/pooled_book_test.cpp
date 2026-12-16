#include "pooled_book.hpp"
#include "reference_book.hpp"
#include <random>
#include <stdexcept>
using namespace exchange;void check(bool x){if(!x)throw std::runtime_error("pooled differential mismatch");}
int main(){PooledBook pool(90,110,20000);ReferenceBook reference;std::mt19937 rng(0xc001d00d);I next=1;std::vector<I>live;for(int n=0;n<15000;++n){if(!live.empty()&&rng()%5==0){auto pos=std::size_t(rng()%live.size());check(pool.cancel(live[pos])==reference.cancel(live[pos]));live.erase(live.begin()+std::ptrdiff_t(pos));}else{Order o{next++,I(90+rng()%21),I(1+rng()%100),I(1+rng()%16),rng()%2?Side::buy:Side::sell};auto a=pool.submit(o),b=reference.submit(o);check(a.state==b.state&&a.remaining==b.remaining&&a.fills==b.fills);if(pool.lookup(o.id))live.push_back(o.id);}check(pool.orders()==reference.orders());}PooledBook tiny(1,2,1);tiny.submit({1,1,1,1,Side::buy});bool full=false;try{tiny.submit({2,1,1,2,Side::buy});}catch(const std::overflow_error&){full=true;}check(full);}
