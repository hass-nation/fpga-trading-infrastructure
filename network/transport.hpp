#pragma once
#include "fabric.hpp"
#include <span>
namespace network{
struct TransportStats{std::uint64_t sent{},delivered{},retransmissions{},failures{};};
class UdpTransport{LeafSpineFabric&fabric_;TransportStats stats_;public:explicit UdpTransport(LeafSpineFabric&fabric):fabric_(fabric){}void send(Packet packet,std::function<void(const Packet&)>receive){++stats_.sent;fabric_.send(std::move(packet),[this,receive=std::move(receive)](const Packet&p){++stats_.delivered;receive(p);});}const TransportStats&stats()const{return stats_;}};
inline void multicast_source_replication(LeafSpineFabric&fabric,Packet prototype,std::span<const std::uint32_t>destinations,std::function<void(const Packet&)>receive){if(destinations.empty())throw std::invalid_argument("empty multicast group");for(std::size_t i=0;i<destinations.size();++i){auto copy=prototype;copy.id+=i;copy.destination=destinations[i];fabric.send(std::move(copy),receive);}}
class SimplifiedTcp{
 struct State{Packet packet;std::size_t attempts{};bool done{};};Simulator&sim_;LeafSpineFabric&fabric_;Nanoseconds rto_;std::size_t max_retransmissions_;std::uint64_t next_packet_id_;TransportStats stats_;
 void attempt(const std::shared_ptr<State>&state,const std::shared_ptr<std::function<void()>>&complete){if(state->done)return;++state->attempts;++stats_.sent;auto data=state->packet;data.id=next_packet_id_++;fabric_.send(data,[this,state,complete](const Packet&delivered){if(state->done)return;Packet ack{next_packet_id_++,state->packet.flow,delivered.destination,delivered.source,64,0};fabric_.send(ack,[this,state,complete](const Packet&){if(state->done)return;state->done=true;++stats_.delivered;(*complete)();});});sim_.schedule_after(rto_,[this,state,complete]{if(state->done)return;if(state->attempts<=max_retransmissions_){++stats_.retransmissions;attempt(state,complete);}else{state->done=true;++stats_.failures;}});}
public:
 SimplifiedTcp(Simulator&sim,LeafSpineFabric&fabric,Nanoseconds retransmission_timeout,std::size_t max_retransmissions,std::uint64_t first_packet_id=1'000'000):sim_(sim),fabric_(fabric),rto_(retransmission_timeout),max_retransmissions_(max_retransmissions),next_packet_id_(first_packet_id){if(!rto_)throw std::invalid_argument("zero retransmission timeout");}
 void send(Packet packet,std::function<void()>complete){auto state=std::make_shared<State>();state->packet=packet;auto callback=std::make_shared<std::function<void()>>(std::move(complete));attempt(state,callback);}
 const TransportStats&stats()const{return stats_;}
};
class CreditTransport{LeafSpineFabric&fabric_;std::size_t credits_;TransportStats stats_;public:CreditTransport(LeafSpineFabric&fabric,std::size_t credits):fabric_(fabric),credits_(credits){if(!credits)throw std::invalid_argument("zero credits");}bool send(Packet packet,std::function<void(const Packet&)>receive){if(!credits_)return false;--credits_;++stats_.sent;fabric_.send(std::move(packet),[this,receive=std::move(receive)](const Packet&p){++credits_;++stats_.delivered;receive(p);});return true;}std::size_t available_credits()const{return credits_;}const TransportStats&stats()const{return stats_;}};
}
