#include "opportunity.hpp"
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>

using trading::Arithmetic;
using trading::Value;

static Value score(Value gross,Value fees,Value quantity,Value position,Value age,Value latency,
                   Value wg,Value wf,Value wq,Value wp,Value wa,Value wl,bool& saturated){
 Arithmetic a;Value result=a.mul(gross,wg);result=a.sub(result,a.mul(fees,wf));
 result=a.add(result,a.mul(quantity,wq));
 Value absolute=position<0?(position==std::numeric_limits<Value>::min()?std::numeric_limits<Value>::max():-position):position;
 result=a.sub(result,a.mul(a.mul(absolute,quantity),wp));
 result=a.sub(result,a.mul(age,wa));result=a.sub(result,a.mul(latency,wl));
 saturated=a.saturated;return result;
}
static void field(Value value){std::cout<<' '<<std::hex<<std::setw(16)<<std::setfill('0')<<std::uint64_t(value);}
int main(){
 std::mt19937_64 rng(0x5eed1234cafef00dULL);
 for(std::uint64_t n=0;n<512;++n){
  Value gross=Value(rng()%2'000'001)-1'000'000,fees=Value(rng()%100'001),quantity=Value(rng()%10'001);
  Value position=Value(rng()%200'001)-100'000,age=Value(rng()%1'000'001),latency=Value(rng()%100'001);
  Value wg=Value(rng()%33)-16,wf=Value(rng()%17),wq=Value(rng()%17)-8,wp=Value(rng()%9),wa=Value(rng()%9),wl=Value(rng()%9);
  if(n==0){gross=std::numeric_limits<Value>::max();wg=2;fees=quantity=position=age=latency=0;wf=wq=wp=wa=wl=0;}
  if(n==1){gross=std::numeric_limits<Value>::min();wg=2;fees=quantity=position=age=latency=0;wf=wq=wp=wa=wl=0;}
  if(n==2){gross=0;fees=0;quantity=2;position=std::numeric_limits<Value>::min();age=latency=0;wg=wf=wq=wa=wl=0;wp=2;}
  bool saturated=false;Value expected=score(gross,fees,quantity,position,age,latency,wg,wf,wq,wp,wa,wl,saturated);
  std::cout<<std::hex<<std::setw(16)<<std::setfill('0')<<n;
  for(Value v:{gross,fees,quantity,position,age,latency,wg,wf,wq,wp,wa,wl,expected})field(v);
  std::cout<<' '<<(saturated?1:0)<<' '<<std::setw(4)<<(n&0xffff)<<' '<<std::setw(4)<<((n+1)&0xffff)<<' '<<std::setw(4)<<((n+2)&0xffff)<<'\n';
 }
}
