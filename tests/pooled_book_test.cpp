#include "pooled_book.hpp"
#include "reference_book.hpp"
#include <random>
#include <stdexcept>
using namespace exchange;void check(bool x){if(!x)throw std::runtime_error("pooled differential mismatch");}
int main(){PooledBook pool(90,110,20000);ReferenceBook reference;std::mt19937 rng(0xc001d00d);I next=1;std::vector<I>live;for(int n=0;n<15000;++n){if(!live.empty()&&rng()%5==0){auto pos=std::size_t(rng()%live.size());check(pool.cancel(live[pos])==reference.cancel(live[pos]));live.erase(live.begin()+std::ptrdiff_t(pos));}else{Order o{next++,I(90+rng()%21),I(1+rng()%100),I(1+rng()%16),rng()%2?Side::buy:Side::sell};auto a=pool.submit(o),b=reference.submit(o);check(a.state==b.state&&a.remaining==b.remaining&&a.fills==b.fills);if(pool.lookup(o.id))live.push_back(o.id);}check(pool.orders()==reference.orders());}PooledBook tiny(1,2,1);tiny.submit({1,1,1,1,Side::buy});bool full=false;try{tiny.submit({2,1,1,2,Side::buy});}catch(const std::overflow_error&){full=true;}check(full);
 PooledBook sparse(1,10000,16);
 sparse.submit({1,1,3,1,Side::sell});
 sparse.submit({2,65,4,1,Side::sell});
 sparse.submit({3,4097,5,1,Side::sell});
 sparse.submit({4,10000,6,1,Side::sell});
 check(sparse.cancel(1));check(sparse.cancel(3));
 auto a=sparse.submit({5,10000,10,1,Side::buy});
 check(a.fills.size()==2&&a.fills[0].maker==2&&a.fills[1].maker==4);
 check(sparse.size()==0);
 sparse.submit({6,1,2,1,Side::buy});
 sparse.submit({7,4097,2,1,Side::buy});
 sparse.submit({8,4097,2,1,Side::buy});
 auto b=sparse.submit({9,1,6,1,Side::sell});
 check(b.fills.size()==3&&b.fills[0].maker==7&&b.fills[1].maker==8&&b.fills[2].maker==6);
 check(sparse.size()==0);
 bool invalid=false;try{PooledBook bad(10,1,1);}catch(const std::invalid_argument&){invalid=true;}check(invalid);
}

