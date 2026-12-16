#include "replay.hpp"
#include <random>
#include <stdexcept>
void check(bool x){if(!x)throw std::runtime_error("check failed");}
int main(){
 exchange::Replay r;
 r.apply("ADD A 1 B 100 10");r.apply("ADD A 2 B 100 10");r.apply("ADD B 1 S 90 10");
 r.apply("AMEND A 1 100 5");
 auto f=r.apply("ADD A 3 S 100 6");check(f.size()==2&&f[0].maker==1&&f[0].qty==5&&f[1].maker==2);
 r.apply("ADD A 4 B 100 4");r.apply("AMEND A 2 100 12");
 f=r.apply("ADD A 5 S 100 5");check(f.size()==2&&f[0].maker==4&&f[1].maker==2);
 check(r.book("B").size()==1);
 r.apply("AMEND A 2 99 3");check(r.book("A").best(true)==99);
 r.apply("CANCEL A 2");check(!r.book("A").best(true));
 exchange::Book b;std::mt19937 rng(42);
 for(exchange::I i=1;i<=10000;++i){
  auto qty=1+rng()%100;auto fills=b.submit({i,100,static_cast<exchange::I>(qty)},true);check(fills.empty());
  if(i%2==0)check(b.cancel(i));
 }
 check(b.size()==5000);
 for(exchange::I i=1;i<=10000;++i)check(b.lookup(i).has_value()==(i%2==1));
}
