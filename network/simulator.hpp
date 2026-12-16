#pragma once
#include <cstdint>
#include <functional>
#include <limits>
#include <queue>
#include <stdexcept>
#include <vector>
namespace network{
using Nanoseconds=std::uint64_t;
class Simulator{
 struct Event{Nanoseconds time;std::uint64_t sequence;std::function<void()>action;};struct Later{bool operator()(const Event&a,const Event&b)const{return a.time!=b.time?a.time>b.time:a.sequence>b.sequence;}};
 std::priority_queue<Event,std::vector<Event>,Later>events_;Nanoseconds now_{};std::uint64_t next_sequence_{};
public:
 Nanoseconds now()const{return now_;}void schedule_at(Nanoseconds time,std::function<void()>action){if(time<now_)throw std::invalid_argument("event scheduled in the past");events_.push({time,next_sequence_++,std::move(action)});}void schedule_after(Nanoseconds delay,std::function<void()>action){if(delay>std::numeric_limits<Nanoseconds>::max()-now_)throw std::overflow_error("simulation time overflow");schedule_at(now_+delay,std::move(action));}
 std::size_t run(){std::size_t count=0;while(!events_.empty()){auto event=events_.top();events_.pop();now_=event.time;event.action();++count;}return count;}bool empty()const{return events_.empty();}
};
struct LinkStats{std::uint64_t packets{},bytes{},drops{};Nanoseconds busy_time{};std::size_t peak_queued_bytes{};};
enum class QueueDiscipline:std::uint8_t{fifo,strict_priority};
enum class SwitchingMode:std::uint8_t{store_and_forward,cut_through};
class Link{
 struct Pending{std::size_t bytes;std::uint8_t priority;std::uint64_t sequence;std::function<void()>deliver;};Simulator&sim_;std::uint64_t bits_per_second_;Nanoseconds propagation_;std::size_t capacity_,queued_bytes_{},cut_through_bytes_;QueueDiscipline discipline_;SwitchingMode mode_;std::vector<Pending>queue_;bool transmitting_{};std::uint64_t next_sequence_{};LinkStats stats_;
 Nanoseconds serialization(std::size_t bytes)const{if(bytes>std::numeric_limits<std::uint64_t>::max()/8'000'000'000ULL)throw std::overflow_error("packet too large");auto numerator=std::uint64_t(bytes)*8'000'000'000ULL;return (numerator+bits_per_second_-1)/bits_per_second_;}
 std::size_t select()const{if(discipline_==QueueDiscipline::fifo)return 0;std::size_t best=0;for(std::size_t i=1;i<queue_.size();++i)if(queue_[i].priority<queue_[best].priority||(queue_[i].priority==queue_[best].priority&&queue_[i].sequence<queue_[best].sequence))best=i;return best;}
 void start_next(){if(queue_.empty()){transmitting_=false;return;}transmitting_=true;auto selected=select();Pending packet=std::move(queue_[selected]);queue_.erase(queue_.begin()+std::ptrdiff_t(selected));auto full_duration=serialization(packet.bytes);auto forwarding_bytes=mode_==SwitchingMode::cut_through?std::min(packet.bytes,cut_through_bytes_):packet.bytes;auto delivery_time=sim_.now()+serialization(forwarding_bytes)+propagation_;auto completion_time=sim_.now()+full_duration;if(delivery_time<sim_.now()||completion_time<sim_.now())throw std::overflow_error("link time overflow");stats_.busy_time+=full_duration;sim_.schedule_at(delivery_time,std::move(packet.deliver));sim_.schedule_at(completion_time,[this,bytes=packet.bytes]{queued_bytes_-=bytes;start_next();});}
public:
 Link(Simulator&sim,std::uint64_t bits_per_second,Nanoseconds propagation_delay,std::size_t buffer_bytes,QueueDiscipline discipline=QueueDiscipline::fifo,SwitchingMode mode=SwitchingMode::store_and_forward,std::size_t cut_through_bytes=64):sim_(sim),bits_per_second_(bits_per_second),propagation_(propagation_delay),capacity_(buffer_bytes),cut_through_bytes_(cut_through_bytes),discipline_(discipline),mode_(mode){if(!bits_per_second||!buffer_bytes||(mode==SwitchingMode::cut_through&&!cut_through_bytes))throw std::invalid_argument("invalid link configuration");}
 bool transmit(std::size_t bytes,std::function<void()>deliver,std::uint8_t priority=0){if(!bytes)throw std::invalid_argument("empty packet");if(bytes>capacity_-std::min(capacity_,queued_bytes_)){++stats_.drops;return false;}queued_bytes_+=bytes;queue_.push_back({bytes,priority,next_sequence_++,std::move(deliver)});stats_.packets++;stats_.bytes+=bytes;stats_.peak_queued_bytes=std::max(stats_.peak_queued_bytes,queued_bytes_);if(!transmitting_)start_next();return true;}
 const LinkStats&stats()const{return stats_;}std::size_t queued_bytes()const{return queued_bytes_;}
};}
