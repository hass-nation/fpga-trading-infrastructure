#include "order_book.hpp"
#include <stdexcept>
void check(bool ok){if(!ok) throw std::runtime_error("test failed");}
int main(){exchange::Book b; check(b.submit({1,101,5},false).empty()); b.submit({2,101,7},false); b.submit({3,100,2},false); auto f=b.submit({4,101,8},true); check(f.size()==3); check(f[0].maker==3 && f[0].price==100 && f[0].qty==2); check(f[1].maker==1 && f[1].qty==5); check(f[2].maker==2 && f[2].qty==1); auto g=b.submit({5,101,6},true); check(g.size()==1 && g[0].qty==6);}
