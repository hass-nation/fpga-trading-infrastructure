#include "simulator.hpp"
#include <stdexcept>
#include <vector>
void check(bool x){if(!x)throw std::runtime_error("network test failed");}
int main(){using namespace network;Simulator sim;std::vector<int>order;sim.schedule_at(5,[&]{order.push_back(1);sim.schedule_at(5,[&]{order.push_back(3);});});sim.schedule_at(5,[&]{order.push_back(2);});check(sim.run()==3&&order==std::vector<int>({1,2,3})&&sim.now()==5);Simulator wire;Link link(wire,1'000'000'000,50,250);std::vector<Nanoseconds>arrival;check(link.transmit(100,[&]{arrival.push_back(wire.now());}));check(link.transmit(100,[&]{arrival.push_back(wire.now());}));check(!link.transmit(100,[]{}));wire.run();check(arrival==std::vector<Nanoseconds>({850,1650}));check(link.stats().packets==2&&link.stats().bytes==200&&link.stats().drops==1&&link.stats().busy_time==1600&&link.stats().peak_queued_bytes==200);check(link.queued_bytes()==0);}
