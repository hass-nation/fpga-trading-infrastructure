#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <type_traits>
namespace market_data{
enum class MessageType:std::uint8_t{add=1,cancel=2,trade=3,snapshot_begin=4,snapshot_end=5};
struct Message{std::uint64_t sequence{},order_id{};std::int64_t price{},quantity{};std::uint32_t instrument{};MessageType type{};std::uint8_t side{};bool operator==(const Message&)const=default;};inline constexpr std::size_t wire_size=38;
template<class T>void put(std::span<std::byte>out,std::size_t&o,T value){using U=std::make_unsigned_t<T>;U bits=std::bit_cast<U>(value);for(std::size_t i=0;i<sizeof(T);++i)out[o++]=std::byte((bits>>(8*i))&0xff);}
template<class T>T get(std::span<const std::byte>in,std::size_t&o){using U=std::make_unsigned_t<T>;U bits{};for(std::size_t i=0;i<sizeof(T);++i)bits|=U(std::to_integer<unsigned>(in[o++]))<<(8*i);return std::bit_cast<T>(bits);}
inline std::array<std::byte,wire_size>encode(const Message&m){std::array<std::byte,wire_size>out{};std::span<std::byte>s(out);std::size_t o=0;put(s,o,m.sequence);put(s,o,m.order_id);put(s,o,m.price);put(s,o,m.quantity);put(s,o,m.instrument);put(s,o,std::uint8_t(m.type));put(s,o,m.side);return out;}
inline Message decode(std::span<const std::byte>in){if(in.size()!=wire_size)throw std::invalid_argument("invalid message length");std::size_t o=0;Message m;m.sequence=get<std::uint64_t>(in,o);m.order_id=get<std::uint64_t>(in,o);m.price=get<std::int64_t>(in,o);m.quantity=get<std::int64_t>(in,o);m.instrument=get<std::uint32_t>(in,o);m.type=MessageType(get<std::uint8_t>(in,o));m.side=get<std::uint8_t>(in,o);if(!m.sequence||!m.instrument||m.type<MessageType::add||m.type>MessageType::snapshot_end||m.side>1)throw std::invalid_argument("invalid message fields");return m;}
class SequenceTracker{std::uint64_t expected_{1};public:bool accept(std::uint64_t s){if(s!=expected_)return false;++expected_;return true;}void recover(std::uint64_t n){if(!n)throw std::invalid_argument("invalid recovery sequence");expected_=n;}std::uint64_t expected()const{return expected_;};};}
