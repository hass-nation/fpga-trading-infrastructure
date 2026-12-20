#include "binary_codec.hpp"
#include "fabric.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

namespace {
using Samples=std::vector<std::uint64_t>;
struct PacketTiming{std::uint64_t id{},source_ns{};std::array<std::uint64_t,5>trace{};};
struct Result{std::vector<PacketTiming>packets;std::map<std::uint32_t,std::uint64_t>book_ready;std::uint64_t decision_ns{};};
std::uint64_t percentile(Samples values,std::size_t rank){std::sort(values.begin(),values.end());return values[(values.size()*rank+99)/100-1];}
void require(bool value,std::string_view message){if(!value)throw std::runtime_error(std::string(message));}

Result run(){network::Simulator sim;network::FabricConfig config;config.leaves=2;config.spines=2;config.hosts_per_leaf=2;config.link_bits_per_second=1'000'000'000;config.propagation_delay=50;config.switch_processing_delay=10;config.buffer_bytes=4096;network::LeafSpineFabric fabric(sim,config);Result result;std::map<std::uint32_t,market_data::SequenceTracker>sequences;std::map<std::uint32_t,std::uint8_t>sides;struct Input{std::uint32_t venue;std::uint64_t time;};constexpr std::array inputs{Input{1,0},Input{2,100},Input{3,200}};std::uint64_t id=1;
 for(const auto&input:inputs)for(std::uint8_t side=0;side<2;++side){market_data::Message message{std::uint64_t(side+1),input.venue*100+side,100+side,10,7,market_data::MessageType::add,side};auto wire=market_data::encode(message);auto packet_id=id++;sim.schedule_at(input.time,[&,input,wire,packet_id]{fabric.send({packet_id,input.venue,input.venue-1,3,wire.size()},[&,input,wire](const network::Packet&packet){auto decoded=market_data::decode(wire);require(sequences[input.venue].accept(decoded.sequence),"sequence failure");sides[input.venue]|=std::uint8_t(1u<<decoded.side);PacketTiming timing;timing.id=packet.id;timing.source_ns=input.time;require(packet.trace.size()==5,"incomplete trace");for(std::size_t i=0;i<5;++i)timing.trace[i]=packet.trace[i].time;result.packets.push_back(timing);result.decision_ns=std::max(result.decision_ns,timing.trace[4]);if(sides[input.venue]==3)result.book_ready[input.venue]=timing.trace[4];});});}
 sim.run();return result;}
Samples stage(const Result&r,std::size_t begin,std::size_t end){Samples out;for(const auto&p:r.packets)out.push_back(p.trace[end]-p.trace[begin]);return out;}
Samples wait_for_decision(const Result&r){Samples out;for(const auto&p:r.packets)out.push_back(r.decision_ns-p.trace[4]);return out;}
Samples total(const Result&r){Samples out;for(const auto&p:r.packets)out.push_back(r.decision_ns-p.source_ns);return out;}
void verify(const Result&r){require(r.packets.size()==6&&r.book_ready.size()==3&&r.decision_ns==1650,"scenario mismatch");for(const auto&p:r.packets){require(p.trace[0]==p.source_ns,"source mismatch");for(std::size_t i=1;i<5;++i)require(p.trace[i]>=p.trace[i-1],"non-monotonic trace");}auto source=stage(r,0,1),destination=stage(r,3,4);require(std::all_of(source.begin(),source.end(),[](auto v){return v==10;})&&std::all_of(destination.begin(),destination.end(),[](auto v){return v==10;}),"processing mismatch");}
void distribution(std::string_view name,const Samples&values,bool comma=true){std::cout<<"    {\"stage\": \""<<name<<"\", \"unit\": \"simulated_ns\", \"p50\": "<<percentile(values,50)<<", \"p99\": "<<percentile(values,99)<<", \"max\": "<<*std::max_element(values.begin(),values.end())<<", \"samples\": [";for(std::size_t i=0;i<values.size();++i){if(i)std::cout<<", ";std::cout<<values[i];}std::cout<<"]}"<<(comma?",":"")<<"\n";}
void write_json(const Result&r){std::cout<<"{\n  \"schema\": \"stage-latency-v1\",\n  \"clock_domain\": \"simulated_time_only\",\n  \"decision_ns\": "<<r.decision_ns<<",\n  \"instantaneous_model_stages\": [\"decode\", \"book_update\", \"ranking\"],\n  \"stages\": [\n";distribution("source_to_ingress",stage(r,0,1));distribution("ingress_to_spine",stage(r,1,2));distribution("spine_to_egress",stage(r,2,3));distribution("egress_to_destination",stage(r,3,4));distribution("destination_to_decision",wait_for_decision(r));distribution("source_to_decision",total(r),false);std::cout<<"  ],\n  \"book_ready_ns\": [";bool first=true;for(const auto&[venue,time]:r.book_ready){if(!first)std::cout<<", ";first=false;std::cout<<"{\"venue\": "<<venue<<", \"time\": "<<time<<"}";}std::cout<<"]\n}\n";}
}
int main(int argc,char**argv){try{auto result=run();if(argc==2&&std::string_view(argv[1])=="--verify")verify(result);else if(argc!=1)throw std::invalid_argument("usage: stage_latency [--verify]");write_json(result);}catch(const std::exception&error){std::cerr<<"stage_latency: "<<error.what()<<'\n';return 1;}}
