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
class Link{
 struct Departure{Nanoseconds transmission_end;std::size_t bytes;};Simulator&sim_;std::uint64_t bits_per_second_;Nanoseconds propagation_;std::size_t capacity_,queued_{};Nanoseconds available_{};std::queue<Departure>departures_;LinkStats stats_;
 Nanoseconds serialization(std::size_t bytes)const{if(bytes>std::numeric_limits<std::uint64_t>::max()/8'000'000'000ULL)throw std::overflow_error("packet too large");auto numerator=std::uint64_t(bytes)*8'000'000'000ULL;return (numerator+bits_per_second_-1)/bits_per_second_;}
 void drain(){while(!departures_.empty()&&departures_.front().transmission_end<=sim_.now()){queued_-=departures_.front().bytes;departures_.pop();}}
public:
 Link(Simulator&sim,std::uint64_t bits_per_second,Nanoseconds propagation_delay,std::size_t buffer_bytes):sim_(sim),bits_per_second_(bits_per_second),propagation_(propagation_delay),capacity_(buffer_bytes){if(!bits_per_second||!buffer_bytes)throw std::invalid_argument("invalid link configuration");}
 bool transmit(std::size_t bytes,std::function<void()>deliver){if(!bytes)throw std::invalid_argument("empty packet");drain();if(bytes>capacity_-std::min(capacity_,queued_)){++stats_.drops;return false;}auto start=std::max(sim_.now(),available_);auto duration=serialization(bytes);auto end=start+duration;if(end<start||end>std::numeric_limits<Nanoseconds>::max()-propagation_)throw std::overflow_error("link time overflow");available_=end;queued_+=bytes;departures_.push({end,bytes});stats_.packets++;stats_.bytes+=bytes;stats_.busy_time+=duration;stats_.peak_queued_bytes=std::max(stats_.peak_queued_bytes,queued_);sim_.schedule_at(end+propagation_,std::move(deliver));return true;}
 const LinkStats&stats()const{return stats_;}std::size_t queued_bytes(){drain();return queued_;}
};}
