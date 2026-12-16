#pragma once
#include "binary_codec.hpp"
#include <vector>
namespace market_data{
inline std::uint32_t crc32(std::span<const std::byte>data){std::uint32_t crc=0xffffffffu;for(auto b:data){crc^=std::to_integer<std::uint8_t>(b);for(int i=0;i<8;++i)crc=(crc>>1)^(0xedb88320u&std::uint32_t(0-(crc&1u)));}return ~crc;}
class Journal{
 std::vector<std::byte> bytes_;
public:
 static constexpr std::size_t record_size=wire_size+4;
 void append(const Message&m){auto wire=encode(m);bytes_.insert(bytes_.end(),wire.begin(),wire.end());auto c=crc32(wire);for(unsigned i=0;i<4;++i)bytes_.push_back(std::byte((c>>(8*i))&0xff));}
 std::span<const std::byte>bytes()const{return bytes_;}
 static std::vector<Message>read(std::span<const std::byte>data){if(data.size()%record_size)throw std::invalid_argument("truncated journal");std::vector<Message>out;out.reserve(data.size()/record_size);for(std::size_t off=0;off<data.size();off+=record_size){auto payload=data.subspan(off,wire_size);std::uint32_t expected{};for(unsigned i=0;i<4;++i)expected|=std::uint32_t(std::to_integer<unsigned>(data[off+wire_size+i]))<<(8*i);if(crc32(payload)!=expected)throw std::invalid_argument("journal checksum mismatch");out.push_back(decode(payload));}return out;}
};}
