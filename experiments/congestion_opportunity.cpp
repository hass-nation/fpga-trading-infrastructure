#include "binary_codec.hpp"
#include "fabric.hpp"
#include "opportunity.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

namespace {
struct CaseConfig { const char* name; std::size_t buffer_bytes, background_packets; };
struct Feed { market_data::SequenceTracker sequence; trading::Value bid{},bid_size{},ask{},ask_size{};trading::Timestamp source{};bool have_bid{},have_ask{},valid{}; };
struct CaseResult { CaseConfig config;network::FabricStats fabric;std::uint64_t quote_delivered{},quote_rejected{},observation_ns{},p50_latency_ns{},p99_latency_ns{};std::size_t valid_books{},opportunities{};std::vector<std::uint64_t>latencies; };

std::uint64_t nearest_rank(std::vector<std::uint64_t> values,std::size_t numerator,std::size_t denominator){if(values.empty())return 0;std::sort(values.begin(),values.end());auto rank=(values.size()*numerator+denominator-1)/denominator;return values[std::max<std::size_t>(1,rank)-1];}
void require(bool value,std::string_view message){if(!value)throw std::runtime_error(std::string(message));}

CaseResult run_case(CaseConfig experiment){
 using namespace trading;network::Simulator sim;network::FabricConfig config;config.leaves=2;config.spines=1;config.hosts_per_leaf=2;config.link_bits_per_second=1'000'000'000;config.propagation_delay=50;config.switch_processing_delay=10;config.buffer_bytes=experiment.buffer_bytes;network::LeafSpineFabric fabric(sim,config);MarketState market;for(VenueId venue=1;venue<=3;++venue)market.add_venue({venue,0,venue==1?100u:venue==2?200u:50u});market.set_position(7,4);std::map<VenueId,Feed>feeds;CaseResult result;result.config=experiment;
 for(std::size_t i=0;i<experiment.background_packets;++i)sim.schedule_at(0,[&,i]{fabric.send({10'000+i,900,0,3,256},[](const network::Packet&){});});
 struct Quote{VenueId venue;Timestamp time;Value bid,bid_size,ask,ask_size;};constexpr std::array quotes{Quote{1,0,99,20,101,15},Quote{2,100,104,10,106,20},Quote{3,200,102,30,103,30}};std::uint64_t packet_id=1;
 for(const auto&q:quotes)for(std::uint8_t side=0;side<2;++side){market_data::Message message{std::uint64_t(side+1),q.venue*100+side,side?q.ask:q.bid,side?q.ask_size:q.bid_size,7,market_data::MessageType::add,side};auto wire=market_data::encode(message);auto id=packet_id++;sim.schedule_at(q.time,[&,q,wire,id]{fabric.send({id,q.venue,q.venue-1,3,wire.size()},[&,q,wire](const network::Packet&packet){auto decoded=market_data::decode(wire);auto&feed=feeds[q.venue];if(!feed.sequence.accept(decoded.sequence)){++result.quote_rejected;feed.valid=false;return;}++result.quote_delivered;auto arrival=packet.trace.back().time;result.observation_ns=std::max(result.observation_ns,arrival);result.latencies.push_back(arrival-q.time);feed.source=q.time;if(decoded.side){feed.ask=decoded.price;feed.ask_size=decoded.quantity;feed.have_ask=true;}else{feed.bid=decoded.price;feed.bid_size=decoded.quantity;feed.have_bid=true;}if(feed.have_bid&&feed.have_ask)feed.valid=market.update({q.venue,7,feed.bid,feed.bid_size,feed.ask,feed.ask_size,1,feed.source});});});}
 sim.run();result.fabric=fabric.stats();for(const auto&[venue,feed]:feeds){(void)venue;if(feed.valid)++result.valid_books;}PrioritizerConfig prioritizer;prioritizer.risk={20,100};prioritizer.weights={2,3,1,1,1,1};prioritizer.stale_after_ns=3'000;prioritizer.opportunity_ttl_ns=500;prioritizer.top_k=4;result.opportunities=Prioritizer(prioritizer).rank(market,result.observation_ns).size();result.p50_latency_ns=nearest_rank(result.latencies,50,100);result.p99_latency_ns=nearest_rank(result.latencies,99,100);return result;
}

std::array<CaseResult,3>run(){return{run_case({"baseline",4096,0}),run_case({"queued",4096,4}),run_case({"overload",512,4})};}
void verify(const std::array<CaseResult,3>&r){require(r[0].fabric.dropped==0&&r[0].quote_delivered==6&&r[0].valid_books==3&&r[0].opportunities==3,"baseline mismatch");require(r[1].fabric.dropped==0&&r[1].quote_delivered==6&&r[1].p99_latency_ns>r[0].p99_latency_ns&&r[1].opportunities<r[0].opportunities,"queued regime did not induce stale detection loss");require(r[2].fabric.dropped>0&&r[2].quote_delivered<6&&r[2].valid_books<3&&r[2].opportunities<r[0].opportunities,"overload regime did not degrade detection");}
void write_json(const std::array<CaseResult,3>&results){std::cout<<"{\n  \"schema\": \"congestion-opportunity-v1\",\n  \"cases\": [\n";for(std::size_t i=0;i<results.size();++i){const auto&r=results[i];if(i)std::cout<<",\n";std::cout<<"    {\"name\": \""<<r.config.name<<"\", \"buffer_bytes\": "<<r.config.buffer_bytes<<", \"background_packets\": "<<r.config.background_packets<<", \"fabric\": {\"offered\": "<<r.fabric.offered<<", \"delivered\": "<<r.fabric.delivered<<", \"dropped\": "<<r.fabric.dropped<<"}, \"quote_delivered\": "<<r.quote_delivered<<", \"quote_rejected\": "<<r.quote_rejected<<", \"observation_ns\": "<<r.observation_ns<<", \"quote_latency_ns\": {\"p50\": "<<r.p50_latency_ns<<", \"p99\": "<<r.p99_latency_ns<<", \"samples\": [";for(std::size_t j=0;j<r.latencies.size();++j){if(j)std::cout<<", ";std::cout<<r.latencies[j];}std::cout<<"]}, \"valid_books\": "<<r.valid_books<<", \"opportunities\": "<<r.opportunities<<"}";}std::cout<<"\n  ]\n}\n";}
}
int main(int argc,char**argv){try{auto results=run();if(argc==2&&std::string_view(argv[1])=="--verify")verify(results);else if(argc!=1)throw std::invalid_argument("usage: congestion_opportunity [--verify]");write_json(results);}catch(const std::exception&error){std::cerr<<"congestion_opportunity: "<<error.what()<<'\n';return 1;}}
