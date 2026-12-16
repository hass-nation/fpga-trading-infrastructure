#include "binary_codec.hpp"
#include <stdexcept>
void check(bool x){if(!x)throw std::runtime_error("test failed");}int main(){using namespace market_data;Message m{42,77,-125,900,3,MessageType::trade,1};auto b=encode(m);check(decode(b)==m);SequenceTracker s;check(s.accept(1));check(!s.accept(3));check(s.expected()==2);s.recover(3);check(s.accept(3));bool bad=false;try{decode(std::span<const std::byte>(b).first(3));}catch(const std::invalid_argument&){bad=true;}check(bad);}
