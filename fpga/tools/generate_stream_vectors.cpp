#include "binary_codec.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <tuple>
#include <vector>

using I=std::int32_t;
using U=std::uint32_t;
using Q=std::uint64_t;
struct Score {
 bool saturated=false;
 I clamp(std::int64_t x){
  if(x>std::numeric_limits<I>::max()){saturated=true;return std::numeric_limits<I>::max();}
  if(x<std::numeric_limits<I>::min()){saturated=true;return std::numeric_limits<I>::min();}
  return static_cast<I>(x);
 }
 I add(I a,I b){return clamp(std::int64_t(a)+b);}
 I sub(I a,I b){return clamp(std::int64_t(a)-b);}
 I mul(I a,I b){return clamp(std::int64_t(a)*b);}
};
struct Descriptor {
 Q sequence; bool eligible; U buy,sell;
 std::array<I,12> x; // gross, fees, qty, position, age, latency, six weights
};
struct Result {Q seq; U instrument,buy,sell; I score,net,qty; bool saturated;};
Result rank(const market_data::Message& m,const Descriptor& d){
 auto [g,f,q,p,a,l,wg,wf,wq,wp,wa,wl]=d.x;
 Score s;
 I abs_p=p==std::numeric_limits<I>::min()?std::numeric_limits<I>::max():(p<0?-p:p);
 I score=s.sub(s.mul(g,wg),s.mul(f,wf));
 score=s.add(score,s.mul(q,wq));score=s.sub(score,s.mul(s.mul(abs_p,q),wp));
 score=s.sub(score,s.mul(a,wa));score=s.sub(score,s.mul(l,wl));
 return {m.sequence,m.instrument,d.buy,d.sell,score,I(g-f),q,s.saturated};
}
bool better(const Result& a,const Result& b){
 if(a.score!=b.score)return a.score>b.score;
 if(a.net!=b.net)return a.net>b.net;
 if(a.qty!=b.qty)return a.qty>b.qty;
 return std::tie(a.buy,a.sell,a.instrument,a.seq)<std::tie(b.buy,b.sell,b.instrument,b.seq);
}
void hex(Q v,int width){std::cout<<' '<<std::hex<<std::setw(width)<<std::setfill('0')<<v<<std::dec;}
int main(){
 constexpr unsigned batches=16,K=4,frames=40;
 std::mt19937_64 random(0x935d76b321ULL);
 std::cout<<batches<<'\n';
 for(unsigned b=0;b<batches;++b){
  const Q first=b==12?std::numeric_limits<Q>::max()-frames+1:
                b==13?std::numeric_limits<Q>::max()-10:Q(1+b*100);
  struct Item{market_data::Message m;Descriptor d;};
  std::vector<Item> items;std::vector<Result> ranked;
  bool error=false;Q expected=first;unsigned candidate_count=0,saturated=0;
  for(unsigned n=0;n<frames;++n){
   market_data::Message m{first+n,random(),I(random()%2000)+1,I(random()%500)+1,U(random()%8+1),market_data::MessageType::add,0};
   Descriptor d{m.sequence,b!=1&&n%5!=0,U(random()%4+1),U(random()%4+5),
    {I(random()%20000+1000),I(random()%1000),I(random()%30+1),I(random()%200)-100,I(random()%300),I(random()%300),
     I(random()%7)-3,2,3,1,1,1}};
   if(b==2){d.eligible=true;d.x={100,10,2,0,0,0,1,1,1,0,0,0};d.buy=1;d.sell=2;m.instrument=1;}
   if(b==3&&n==19){m.sequence+=2;d.sequence=m.sequence;}
   if(b==4&&n==17)m.side=2;
   if(b==5&&n==11)d.sequence+=1;
   if(b==6&&n==12){d.eligible=true;d.buy=d.sell;}
   if(b==7&&n==8){d.eligible=true;d.x[0]=std::numeric_limits<I>::max();d.x[6]=2;}
   if(b==8&&n==8){d.eligible=true;d.x[3]=std::numeric_limits<I>::min();d.x[2]=2;d.x[9]=2;}
   if(b==9&&n==13)m.instrument=0;
   if(b==10&&n==4){d.eligible=true;d.x[1]=-1;}
   if(b==11&&n==3){d.eligible=true;d.x[0]=d.x[1];}
   if(b==14&&n==0)m.type=static_cast<market_data::MessageType>(9);
   if(b==15&&n==9){d.eligible=true;d.buy=0;}
   bool bad=false;try{(void)market_data::decode(market_data::encode(m));}catch(...){bad=true;}
   bad|=m.sequence!=expected||d.sequence!=m.sequence;
   auto& x=d.x;
   bad|=d.eligible&&(x[0]<=x[1]||x[1]<0||x[2]<=0||x[4]<0||x[5]<0||!d.buy||!d.sell||d.buy==d.sell);
   if(d.eligible&&!error&&!bad){auto r=rank(m,d);ranked.push_back(r);++candidate_count;saturated+=r.saturated;}
   error|=bad||(expected==std::numeric_limits<Q>::max()&&n+1!=frames);
   ++expected;items.push_back({m,d});
  }
  std::stable_sort(ranked.begin(),ranked.end(),better);
  if(ranked.size()>K)ranked.resize(K);
  if(error)ranked.clear();
  if(b==2){assert(ranked.size()==K&&ranked.front().seq==first&&ranked.back().seq==first+3);}
  std::cout<<frames<<' '<<error<<' '<<ranked.size()<<' '<<candidate_count<<' '<<saturated;hex(first,16);std::cout<<'\n';
  for(const auto& [m,d]:items){
   auto bytes=market_data::encode(m);
   for(auto i=bytes.rbegin();i!=bytes.rend();++i)std::cout<<std::hex<<std::setw(2)<<std::setfill('0')<<std::to_integer<unsigned>(*i);
   std::cout<<std::dec;hex(d.sequence,16);std::cout<<' '<<d.eligible;hex(d.buy,8);hex(d.sell,8);
   for(I x:d.x)hex(U(x),8);
   std::cout<<'\n';
  }
  for(const auto& r:ranked){hex(r.seq,16);hex(r.instrument,8);hex(r.buy,8);hex(r.sell,8);hex(U(r.score),8);hex(U(r.net),8);hex(U(r.qty),8);std::cout<<'\n';}
 }
}
