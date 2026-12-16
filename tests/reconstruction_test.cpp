#include "journal.hpp"
#include "reconstructor.hpp"
#include <stdexcept>
void check(bool x){if(!x)throw std::runtime_error("test failed");}
int main(){using namespace market_data;Journal j;j.append({1,10,100,8,7,MessageType::add,0});j.append({2,11,105,3,7,MessageType::add,1});j.append({3,10,0,3,7,MessageType::trade,0});auto events=Journal::read(j.bytes());Reconstructor r;for(auto&m:events)r.apply(m);check(r.size()==2&&r.best(7,0)==100&&r.best(7,1)==105);auto corrupted=std::vector<std::byte>(j.bytes().begin(),j.bytes().end());corrupted[4]^=std::byte{1};bool bad=false;try{Journal::read(corrupted);}catch(const std::invalid_argument&){bad=true;}check(bad);bad=false;try{r.apply({5,10,0,1,7,MessageType::trade,0});}catch(const GapError&){bad=true;}check(bad&&r.stale());r.apply({10,0,0,0,7,MessageType::snapshot_begin,0});r.apply({11,20,99,4,7,MessageType::add,0});r.apply({12,0,0,0,7,MessageType::snapshot_end,0});check(!r.stale()&&r.size()==1&&r.best(7,0)==99);}
