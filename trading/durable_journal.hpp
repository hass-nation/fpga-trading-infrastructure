#pragma once
#include "execution_session.hpp"
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <system_error>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <unistd.h>
#include <fcntl.h>

namespace trading {
// Single writer, trusted directory, local POSIX filesystem. A failure after
// rename is an ambiguous commit: reload before retrying.
enum class JournalStage { written, synced, renamed };
inline void journal_noop(JournalStage) {}
inline void journal_check(bool ok, const char* operation) {
 if (!ok) throw std::system_error(errno, std::generic_category(), operation);
}
inline void journal_sync(int fd, const char* operation) {
 int rc;
 do { rc = ::fsync(fd); } while (rc < 0 && errno == EINTR);
 journal_check(rc == 0, operation);
}
// Bound both persistence and recovery by default; callers may choose a larger budget.
inline constexpr std::size_t journal_default_max_bytes = 64u * 1024u * 1024u;
inline void persist_feedback_journal(const std::filesystem::path& path,
 std::span<const SequencedFeedback> records,
 void (*checkpoint)(JournalStage) = journal_noop,
 std::size_t max_bytes = journal_default_max_bytes) {
 // Each encoded record occupies 54 bytes; reject obviously oversized inputs
 // before allocating the encoded snapshot, then check the actual framing size.
 if (records.size() > max_bytes / 54) throw std::length_error("journal exceeds byte budget");
 auto bytes = encode_feedback_journal(records);
 if (bytes.size() > max_bytes) throw std::length_error("journal exceeds byte budget");
 auto parent = path.parent_path();
 if (parent.empty()) parent = ".";
 auto pattern = path.string() + ".tmp.XXXXXX";
 int dir = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
 journal_check(dir >= 0, "open journal directory");
 int fd = -1;
 bool renamed = false;
 bool created = false;
 try {
  fd = ::mkstemp(pattern.data());
  journal_check(fd >= 0, "create journal temporary");
  created = true;
  std::size_t offset = 0;
  while (offset < bytes.size()) {
   auto n = ::write(fd, bytes.data() + offset, bytes.size() - offset);
   if (n < 0 && errno == EINTR) continue;
   if (n == 0) throw std::runtime_error("zero-length journal write");
   journal_check(n > 0, "write journal");
   offset += static_cast<std::size_t>(n);
  }
  checkpoint(JournalStage::written);
  journal_sync(fd, "sync journal");
  checkpoint(JournalStage::synced);
  int rc = ::close(fd); fd = -1;
  journal_check(rc == 0, "close journal");
  journal_check(::rename(pattern.c_str(), path.c_str()) == 0, "rename journal");
  renamed = true;
  checkpoint(JournalStage::renamed);
  journal_sync(dir, "sync journal directory");
 } catch (...) {
  if (fd >= 0) ::close(fd);
  if (!renamed && created) ::unlink(pattern.c_str());
  ::close(dir);
  throw;
 }
 ::close(dir);
}
inline std::vector<std::uint8_t> read_feedback_bytes(const std::filesystem::path& path,
 std::size_t max_bytes = journal_default_max_bytes) {
 std::ifstream input(path, std::ios::binary);
 if (!input) throw std::runtime_error("cannot open execution journal");
 std::vector<std::uint8_t> bytes;
 char buffer[4096];
 while (input.read(buffer, sizeof buffer) || input.gcount()) {
  const auto count = static_cast<std::size_t>(input.gcount());
  if (count > max_bytes - bytes.size()) throw std::length_error("journal exceeds byte budget");
  bytes.insert(bytes.end(), buffer, buffer + count);
 }
 if (input.bad() || !input.eof()) throw std::runtime_error("cannot read execution journal");
 return bytes;
}
// Packed checkpoint: magic, record count, payload CRC, header CRC,
// followed by 42-byte canonical notices (implicit contiguous sequence).
// Ordinary 54-byte frames may follow the checkpoint.
inline constexpr std::uint64_t feedback_checkpoint_magic=0x3150434b42444646ULL;
inline constexpr std::size_t feedback_checkpoint_header=24,packed_feedback_size=42;
inline void feedback_append_crc(std::vector<std::uint8_t>& out,std::uint32_t crc){
 for(int shift=0;shift<32;shift+=8)out.push_back(std::uint8_t(crc>>shift));
}
inline std::uint32_t feedback_read_crc(std::span<const std::uint8_t> data,std::size_t i){
 return std::uint32_t(data[i])|(std::uint32_t(data[i+1])<<8)|(std::uint32_t(data[i+2])<<16)|(std::uint32_t(data[i+3])<<24);
}
inline std::vector<std::uint8_t> encode_feedback_checkpoint(std::span<const SequencedFeedback> records){
 std::vector<std::uint8_t> payload;
 if(records.size()>payload.max_size()/packed_feedback_size)throw std::length_error("checkpoint too large");
 payload.reserve(records.size()*packed_feedback_size);
 std::uint64_t sequence=1;
 for(const auto& r:records){
  if(r.sequence!=sequence++)throw std::invalid_argument("checkpoint sequence mismatch");
  const auto frame=encode_feedback_journal(std::span<const SequencedFeedback>(&r,1));
  if(decode_feedback_journal(frame).front()!=r)throw std::invalid_argument("invalid checkpoint record");
  payload.insert(payload.end(),frame.begin()+8,frame.begin()+50);
 }
 std::vector<std::uint8_t> out;
 append_u64(out,feedback_checkpoint_magic);append_u64(out,records.size());
 feedback_append_crc(out,execution_crc32(payload));
 feedback_append_crc(out,execution_crc32(out));
 out.insert(out.end(),payload.begin(),payload.end());return out;
}
struct FeedbackStorage {
 std::vector<SequencedFeedback> records;
 std::size_t checkpoint_records{},discarded{};
};
inline FeedbackStorage decode_feedback_storage(std::span<const std::uint8_t> bytes,bool repair_tail=false){
 FeedbackStorage result;
 std::size_t offset=0;
 // A partial checkpoint magic is never a repairable append tail.
 bool magic_prefix=!bytes.empty();
 for(std::size_t i=0;i<std::min<std::size_t>(8,bytes.size());++i)
  magic_prefix &= bytes[i]==std::uint8_t(feedback_checkpoint_magic>>(i*8));
 if(magic_prefix){
  if(bytes.size()<feedback_checkpoint_header||
      feedback_read_crc(bytes,20)!=execution_crc32(bytes.first(20)))
   throw std::invalid_argument("invalid feedback checkpoint header");
  const auto count=read_u64(bytes,8);
  if(count>(bytes.size()-feedback_checkpoint_header)/packed_feedback_size)
   throw std::invalid_argument("incomplete feedback checkpoint");
  auto payload=bytes.subspan(feedback_checkpoint_header,static_cast<std::size_t>(count)*packed_feedback_size);
  if(feedback_read_crc(bytes,16)!=execution_crc32(payload))
   throw std::invalid_argument("feedback checkpoint checksum mismatch");
  result.checkpoint_records=static_cast<std::size_t>(count);
  result.records.reserve(result.checkpoint_records);
  for(std::size_t i=0;i<count;++i){
   auto r=payload.subspan(i*packed_feedback_size,packed_feedback_size);
   const auto kind=static_cast<FeedbackKind>(r[8]);
   if(!read_u64(r,0)||!read_u64(r,9)||r[17]>1||
      (kind!=FeedbackKind::acknowledgement&&kind!=FeedbackKind::fill))
    throw std::invalid_argument("invalid packed feedback record");
   result.records.push_back({i+1,read_u64(r,0),kind,read_u64(r,9),bool(r[17]),Value(read_u64(r,18)),Value(read_u64(r,26)),read_u64(r,34)});
  }
  offset=feedback_checkpoint_header+payload.size();
 }
 auto tail=bytes.subspan(offset);
 const auto complete=tail.size()-tail.size()%54;
 result.discarded=tail.size()-complete;
 if(result.discarded&&!repair_tail)throw std::invalid_argument("truncated append journal");
 auto records=decode_feedback_journal(tail.first(complete));
 for(auto& record:records){
  if(record.sequence!=result.records.size()+1)throw std::invalid_argument("append journal sequence mismatch");
  result.records.push_back(record);
 }
 return result;
}
inline std::vector<SequencedFeedback> load_feedback_journal(const std::filesystem::path& path,
 std::size_t max_bytes=journal_default_max_bytes){
 return decode_feedback_storage(read_feedback_bytes(path,max_bytes)).records;
}
}
