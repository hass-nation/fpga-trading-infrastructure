#include "binary_codec.hpp"
#include "fabric.hpp"
#include "opportunity.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <string_view>

namespace {
using namespace network;
using namespace trading;
constexpr std::size_t seed_count = 64, background_count = 64, quote_count = 6;
constexpr Nanoseconds deadline = 8'000;
constexpr std::uint64_t bandwidth = 10'000'000'000ULL;
constexpr std::uint32_t destination = 5;
struct Factors { unsigned spines; std::size_t buffer, flows; std::uint64_t seed; };
struct Path {
 std::size_t background{}, offered{}, delivered{}, up_drops{}, down_drops{};
};
struct QuoteDelivery { std::uint64_t id; Nanoseconds source, arrival; };
struct Result {
 Factors factors;
 std::vector<Path> paths;
 std::vector<QuoteDelivery> quote_deliveries;
 std::size_t on_time{}, valid_books{}, opportunities{};
};
struct Quote {
 VenueId venue; Nanoseconds time; Value bid, bid_size, ask, ask_size;
};
constexpr std::array quotes{
 Quote{1,0,99,20,101,15}, Quote{2,100,104,10,106,20}, Quote{3,200,102,30,103,30}
};
struct Feed {
 market_data::SequenceTracker sequence;
 Value bid{}, bid_size{}, ask{}, ask_size{};
 bool have_bid{}, have_ask{}, valid{};
};
void require(bool value, std::string_view message) {
 if (!value) throw std::runtime_error(std::string(message));
}
FabricConfig config(Factors f) {
 FabricConfig c;
 c.leaves=3; c.hosts_per_leaf=2; c.spines=f.spines;
 c.link_bits_per_second=bandwidth; c.buffer_bytes=f.buffer;
 c.ecmp_seed=f.seed; c.propagation_delay=50; c.switch_processing_delay=10;
 return c;
}
Result run(Factors f) {
 Simulator sim; LeafSpineFabric fabric(sim,config(f));
 Result result{f,std::vector<Path>(f.spines),{},0,0,0};
 MarketState market; std::map<VenueId,Feed> feeds;
 for (auto q:quotes) market.add_venue({q.venue,0,q.venue==1?100u:q.venue==2?200u:50u});
 market.set_position(7,4);
 // Capture offered paths before any buffering; delivered paths alone would
 // underestimate concentration in a congested, lossy fabric.
 std::map<std::uint64_t,std::uint32_t> flow_paths;
 auto send = [&](Packet packet, bool background, auto receive) {
  const auto spine=fabric.select_spine(packet);
  auto [it, inserted]=flow_paths.emplace(packet.flow,spine);
  require(inserted || it->second==spine,"flow changed spine");
  auto& path=result.paths.at(spine); ++path.offered;
  if(background) ++path.background;
  fabric.send(packet,[&,spine,receive](const Packet& p) {
   require(p.trace.size()==5 && p.trace[2].stage==HopStage::spine &&
           p.trace[2].node==spine,"trace disagrees with selected path");
   ++result.paths[spine].delivered;
   receive(p);
  });
 };
 for(std::size_t i=0;i<background_count;++i) {
  sim.schedule_at(0,[&,i] {
   send({10'000+i,1000+i%f.flows,0,destination,512},true,[](const Packet&){});
  });
 }
 std::uint64_t id=1;
 for(auto q:quotes) for(std::uint8_t side=0;side<2;++side) {
  market_data::Message msg{std::uint64_t(side+1),q.venue*100+side,
   side?q.ask:q.bid,side?q.ask_size:q.bid_size,7,market_data::MessageType::add,side};
  const auto wire=market_data::encode(msg); const auto packet_id=id++;
  sim.schedule_at(q.time,[&,q,wire,packet_id] {
   send({packet_id,q.venue,q.venue-1,destination,wire.size()},false,[&,q,wire](const Packet& p) {
    const auto arrival=p.trace.back().time;
    require(arrival>=q.time,"negative quote latency");
    result.quote_deliveries.push_back({p.id,q.time,arrival});
    if(arrival>deadline) return;
    ++result.on_time;
    auto decoded=market_data::decode(wire); auto& feed=feeds[q.venue];
    if(!feed.sequence.accept(decoded.sequence)) { feed.valid=false; return; }
    if(decoded.side) { feed.ask=decoded.price; feed.ask_size=decoded.quantity; feed.have_ask=true; }
    else { feed.bid=decoded.price; feed.bid_size=decoded.quantity; feed.have_bid=true; }
    if(feed.have_bid&&feed.have_ask) feed.valid=market.update({q.venue,7,feed.bid,feed.bid_size,
        feed.ask,feed.ask_size,1,q.time});
   });
  });
 }
 sim.run();
 for(const auto& [venue,feed]:feeds) { (void)venue; if(feed.valid) ++result.valid_books; }
 PrioritizerConfig pc; pc.risk={20,100}; pc.weights={2,3,1,1,1,1}; pc.stale_after_ns=10'000; pc.top_k=4;
 result.opportunities=Prioritizer(pc).rank(market,deadline).size();
 std::size_t offered=0, delivered=0, dropped=0, backgrounds=0;
 for(unsigned s=0;s<f.spines;++s) {
  auto& p=result.paths[s]; std::size_t up_packets=0,down_packets=0;
  for(unsigned leaf=0;leaf<3;++leaf) {
   const auto& up=fabric.uplink_stats(leaf,s); const auto& down=fabric.downlink_stats(leaf,s);
   up_packets+=up.packets; p.up_drops+=up.drops;
   down_packets+=down.packets; p.down_drops+=down.drops;
   require(up.peak_queued_bytes<=f.buffer && down.peak_queued_bytes<=f.buffer,"buffer exceeded");
  }
  require(p.offered==up_packets+p.up_drops,"uplink conservation");
  require(up_packets==down_packets+p.down_drops,"downlink conservation");
  require(p.delivered==down_packets,"delivered conservation");
  offered+=p.offered; delivered+=p.delivered; dropped+=p.up_drops+p.down_drops; backgrounds+=p.background;
 }
 require(offered==background_count+quote_count && backgrounds==background_count,"offered count");
 const auto stats=fabric.stats();
 require(stats.offered==offered && stats.delivered==delivered && stats.dropped==dropped &&
         offered==delivered+dropped,"fabric conservation");
 require(result.on_time<=result.quote_deliveries.size() && result.quote_deliveries.size()<=quote_count &&
         result.valid_books*2<=result.on_time && result.opportunities<=3,"quote bounds");
 if(f.buffer==65536) require(dropped==0 && result.quote_deliveries.size()==quote_count,"roomy buffer lost traffic");
 return result;
}
void analytic() {
 // 38 B at 10 Gbit/s rounds up to 31 ns on each of two links;
 // 2*31 + 2*50 propagation + 3*10 switch processing = 192 ns.
 for(unsigned spines:{1u,2u,4u,8u}) for(std::uint64_t seed=0;seed<seed_count;++seed) {
  Simulator sim; LeafSpineFabric fabric(sim,config({spines,65536,64,seed}));
  std::size_t delivered=0;
  fabric.send({1,1,0,destination,38},[&](const Packet& p){
   require(p.trace.back().time==192,"isolated path analytical latency mismatch");
   ++delivered;
  });
  sim.run(); require(delivered==1 && !fabric.stats().dropped,"isolated delivery mismatch");
 }
}
void write(const Result& r) {
 const auto f=r.factors;
 std::cout<<"{\"spines\":"<<f.spines<<",\"buffer_bytes\":"<<f.buffer<<",\"flows\":"<<f.flows<<",\"seed\":"<<f.seed
  <<",\"on_time_quotes\":"<<r.on_time<<",\"valid_books\":"<<r.valid_books<<",\"opportunities\":"<<r.opportunities<<",\"paths\":[";
 for(std::size_t i=0;i<r.paths.size();++i) {
  const auto& p=r.paths[i]; if(i) std::cout<<',';
  std::cout<<"{\"background\":"<<p.background<<",\"offered\":"<<p.offered<<",\"delivered\":"<<p.delivered
   <<",\"up_drops\":"<<p.up_drops<<",\"down_drops\":"<<p.down_drops<<'}';
 }
 std::cout<<"],\"quotes\":[";
 for(std::size_t i=0;i<r.quote_deliveries.size();++i) {
  const auto& q=r.quote_deliveries[i]; if(i) std::cout<<',';
  std::cout<<"["<<q.id<<','<<q.source<<','<<q.arrival<<"]";
 }
 std::cout<<"]}\n";
}
}
int main(int argc,char** argv) {
 try {
  if(argc==2 && std::string_view(argv[1])=="--verify") analytic();
  else if(argc!=1) throw std::invalid_argument("usage: ecmp_seed_sweep [--verify]");
  for(unsigned spines:{1u,2u,4u,8u}) for(std::size_t buffer:{2048u,65536u})
   for(std::size_t flows:{4u,64u}) for(std::uint64_t seed=0;seed<seed_count;++seed)
    write(run({spines,buffer,flows,seed}));
 } catch(const std::exception& e) { std::cerr<<"ecmp_seed_sweep: "<<e.what()<<'\n'; return 1; }
}
