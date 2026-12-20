#pragma once
#include "simulator.hpp"
#include <memory>
#include <string>
namespace network{
enum class HopStage:std::uint8_t{source,ingress_leaf,spine,egress_leaf,destination};
struct TracePoint{HopStage stage{};std::uint32_t node{};Nanoseconds time{};bool operator==(const TracePoint&)const=default;};
struct Packet{std::uint64_t id{},flow{};std::uint32_t source{},destination{};std::size_t bytes{};std::uint8_t traffic_class{};Nanoseconds created{};std::vector<TracePoint>trace;Packet()=default;Packet(std::uint64_t packet_id,std::uint64_t flow_id,std::uint32_t source_host,std::uint32_t destination_host,std::size_t packet_bytes,std::uint8_t priority=0):id(packet_id),flow(flow_id),source(source_host),destination(destination_host),bytes(packet_bytes),traffic_class(priority){}};
struct FabricConfig{std::uint32_t leaves{2},spines{2},hosts_per_leaf{2};std::uint64_t link_bits_per_second{10'000'000'000ULL},ecmp_seed{};Nanoseconds propagation_delay{100},switch_processing_delay{50};std::size_t buffer_bytes{64*1024};QueueDiscipline queue_discipline{QueueDiscipline::fifo};SwitchingMode switching_mode{SwitchingMode::store_and_forward};std::size_t cut_through_bytes{64};};
struct FabricStats{std::uint64_t offered{},delivered{},dropped{};};
class LeafSpineFabric{
 Simulator&sim_;FabricConfig config_;FabricStats stats_;std::vector<std::unique_ptr<Link>>up_,down_;
 std::size_t index(std::uint32_t leaf,std::uint32_t spine)const{return std::size_t(leaf)*config_.spines+spine;}
 static std::uint64_t mix(std::uint64_t x){x^=x>>30;x*=0xbf58476d1ce4e5b9ULL;x^=x>>27;x*=0x94d049bb133111ebULL;return x^(x>>31);}
public:
 LeafSpineFabric(Simulator&sim,FabricConfig config):sim_(sim),config_(config){if(!config.leaves||!config.spines||!config.hosts_per_leaf)throw std::invalid_argument("invalid topology");auto count=std::size_t(config.leaves)*config.spines;up_.reserve(count);down_.reserve(count);for(std::size_t i=0;i<count;++i){up_.push_back(std::make_unique<Link>(sim,config.link_bits_per_second,config.propagation_delay,config.buffer_bytes,config.queue_discipline,config.switching_mode,config.cut_through_bytes));down_.push_back(std::make_unique<Link>(sim,config.link_bits_per_second,config.propagation_delay,config.buffer_bytes,config.queue_discipline,config.switching_mode,config.cut_through_bytes));}}
 std::uint32_t host_count()const{return config_.leaves*config_.hosts_per_leaf;}std::uint32_t leaf_for(std::uint32_t host)const{if(host>=host_count())throw std::out_of_range("unknown host");return host/config_.hosts_per_leaf;}
 std::uint32_t select_spine(const Packet&packet)const{return std::uint32_t(mix(packet.flow^(std::uint64_t(packet.source)<<32)^packet.destination^config_.ecmp_seed)%config_.spines);}
 void send(Packet packet,std::function<void(const Packet&)>receive){if(!packet.id||!packet.bytes||packet.source==packet.destination)throw std::invalid_argument("invalid packet");auto source_leaf=leaf_for(packet.source),destination_leaf=leaf_for(packet.destination),spine=select_spine(packet);packet.created=sim_.now();packet.trace.push_back({HopStage::source,packet.source,sim_.now()});++stats_.offered;auto shared=std::make_shared<Packet>(std::move(packet));
  sim_.schedule_after(config_.switch_processing_delay,[this,shared,source_leaf,destination_leaf,spine,receive=std::move(receive)]()mutable{shared->trace.push_back({HopStage::ingress_leaf,source_leaf,sim_.now()});bool accepted=up_[index(source_leaf,spine)]->transmit(shared->bytes,[this,shared,destination_leaf,spine,receive=std::move(receive)]()mutable{shared->trace.push_back({HopStage::spine,spine,sim_.now()});sim_.schedule_after(config_.switch_processing_delay,[this,shared,destination_leaf,spine,receive=std::move(receive)]()mutable{bool accepted_down=down_[index(destination_leaf,spine)]->transmit(shared->bytes,[this,shared,destination_leaf,receive=std::move(receive)]()mutable{shared->trace.push_back({HopStage::egress_leaf,destination_leaf,sim_.now()});sim_.schedule_after(config_.switch_processing_delay,[this,shared,receive=std::move(receive)]()mutable{shared->trace.push_back({HopStage::destination,shared->destination,sim_.now()});++stats_.delivered;receive(*shared);});},shared->traffic_class);if(!accepted_down)++stats_.dropped;});},shared->traffic_class);if(!accepted)++stats_.dropped;});
 }
 const FabricStats&stats()const{return stats_;}const LinkStats&uplink_stats(std::uint32_t leaf,std::uint32_t spine)const{return up_.at(index(leaf,spine))->stats();}const LinkStats&downlink_stats(std::uint32_t leaf,std::uint32_t spine)const{return down_.at(index(leaf,spine))->stats();}
};}
