#pragma once
#include "fabric.hpp"
#include <span>
namespace network{
inline void schedule_incast(Simulator&sim,LeafSpineFabric&fabric,Nanoseconds start,std::uint64_t first_id,std::uint64_t flow,std::span<const std::uint32_t>sources,std::uint32_t destination,std::size_t bytes,std::function<void(const Packet&)>receive){if(start<sim.now())throw std::invalid_argument("incast starts in the past");for(std::size_t i=0;i<sources.size();++i)sim.schedule_at(start,[&,packet=Packet(first_id+i,flow+i,sources[i],destination,bytes),receive]{fabric.send(packet,receive);});}
inline void schedule_periodic(Simulator&sim,LeafSpineFabric&fabric,Nanoseconds start,Nanoseconds interval,std::size_t count,Packet prototype,std::function<void(const Packet&)>receive){if(!interval||start<sim.now())throw std::invalid_argument("invalid periodic traffic");for(std::size_t i=0;i<count;++i){if(i&&interval>std::numeric_limits<Nanoseconds>::max()/i)throw std::overflow_error("periodic time overflow");auto time=start+interval*i;if(time<start)throw std::overflow_error("periodic time overflow");sim.schedule_at(time,[&,packet=Packet(prototype.id+i,prototype.flow,prototype.source,prototype.destination,prototype.bytes,prototype.traffic_class),receive]{fabric.send(packet,receive);});}}
}
