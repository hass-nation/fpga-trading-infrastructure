#pragma once
#include "append_journal.hpp"
#include <array>
#include <bit>

namespace trading {
// Fixed versioned records: magic, contiguous sequence, event tag, eight
// little-endian 64-bit fields, CRC32. No native object layout is persisted.
enum class ReplayTag : std::uint64_t {
 venue=1,instrument,seed,venue_seal,command,response,position=20,client_seal,intent,client_retirement,venue_retirement,
 checkpoint_begin=40,checkpoint_book,checkpoint_ids,checkpoint_order,checkpoint_command,checkpoint_fills,checkpoint_seal
};
struct ReplayEvent {
 ReplayTag tag{};
 std::array<std::uint64_t,8> fields{};
 bool operator==(const ReplayEvent&) const=default;
};
inline constexpr std::size_t replay_frame_bytes=92;
inline constexpr std::uint64_t replay_magic=0x31594c5045525046ULL; // FPREPLY1
inline std::uint64_t replay_bits(Value value){return std::bit_cast<std::uint64_t>(value);}
inline Value replay_value(std::uint64_t value){return std::bit_cast<Value>(value);}
inline std::vector<std::uint8_t> encode_replay(const ReplayEvent& event,std::uint64_t sequence){
 std::vector<std::uint8_t> bytes;bytes.reserve(replay_frame_bytes);
 append_u64(bytes,replay_magic);append_u64(bytes,sequence);
 append_u64(bytes,static_cast<std::uint64_t>(event.tag));
 for(auto f:event.fields)append_u64(bytes,f);
 const auto crc=execution_crc32(bytes);
 for(int shift=0;shift<32;shift+=8)bytes.push_back(std::uint8_t(crc>>shift));
 return bytes;
}
inline ReplayEvent decode_replay(std::span<const std::uint8_t> bytes,std::uint64_t expected){
 if(bytes.size()!=replay_frame_bytes||read_u64(bytes,0)!=replay_magic||
    read_u64(bytes,8)!=expected)throw std::invalid_argument("replay format or sequence mismatch");
 const auto crc=std::uint32_t(bytes[88])|(std::uint32_t(bytes[89])<<8)|
   (std::uint32_t(bytes[90])<<16)|(std::uint32_t(bytes[91])<<24);
 if(execution_crc32(bytes.first(88))!=crc)throw std::invalid_argument("replay checksum mismatch");
 ReplayEvent event{static_cast<ReplayTag>(read_u64(bytes,16)),{}};
 for(std::size_t i=0;i<event.fields.size();++i)event.fields[i]=read_u64(bytes,24+8*i);
 return event;
}

// Single writer, trusted local directory. Explicit short-tail repair only;
// never discard a complete corrupt frame. Failed append poisons the handle.
class ReplayLog {
 std::filesystem::path path_;
 int fd_{-1};
 std::size_t size_{},budget_,discarded_{};
 std::uint64_t next_{1};
 bool poisoned_{};
 std::vector<ReplayEvent> initial_;
 void scan(JournalTailPolicy policy){
  struct stat stat{};
  journal_check(::fstat(fd_,&stat)==0,"stat replay log");
  if(!S_ISREG(stat.st_mode)||stat.st_size<0)throw std::invalid_argument("not a regular replay log");
  if(static_cast<std::uintmax_t>(stat.st_size)>budget_)throw std::length_error("replay budget exceeded");
  size_=static_cast<std::size_t>(stat.st_size);
  auto complete=size_-size_%replay_frame_bytes;
  std::array<std::uint8_t,replay_frame_bytes> frame{};
  for(std::size_t offset=0;offset<complete;offset+=frame.size()){
   std::size_t read=0;
   while(read<frame.size()){
    auto n=::pread(fd_,frame.data()+read,frame.size()-read,static_cast<off_t>(offset+read));
    if(n<0&&errno==EINTR)continue;
    if(n==0)throw std::runtime_error("replay log changed during scan");
    journal_check(n>0,"read replay frame");read+=static_cast<std::size_t>(n);
   }
   initial_.push_back(decode_replay(frame,next_++));
  }
  if(complete!=size_){
   if(policy==JournalTailPolicy::reject)throw std::invalid_argument("partial replay frame");
   journal_check(::ftruncate(fd_,static_cast<off_t>(complete))==0,"truncate partial replay frame");
   discarded_=size_-complete;size_=complete;
  }
 }
public:
 explicit ReplayLog(const std::filesystem::path& path,JournalTailPolicy policy=JournalTailPolicy::reject,
                    std::size_t budget=journal_default_max_bytes):path_(path),budget_(budget){
  auto parent=path.parent_path();if(parent.empty())parent=".";
  int dir=::open(parent.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
  journal_check(dir>=0,"open replay directory");
  try{
   fd_=::open(path.c_str(),O_RDWR|O_APPEND|O_CREAT|O_CLOEXEC|O_NONBLOCK,0600);
   journal_check(fd_>=0,"open replay log");
   scan(policy);journal_sync(fd_,"sync replay log");journal_sync(dir,"sync replay directory");
  }catch(...){if(fd_>=0)::close(fd_);::close(dir);throw;}
  ::close(dir);
 }
 ~ReplayLog(){if(fd_>=0)::close(fd_);}
 ReplayLog(const ReplayLog&)=delete;ReplayLog& operator=(const ReplayLog&)=delete;
 const auto& initial()const{return initial_;}
 std::size_t discarded_tail_bytes()const{return discarded_;}
 std::size_t size_bytes()const{return size_;}
 std::uint64_t next_sequence()const{return next_;}
 bool can_append(std::size_t frames)const{return frames<=(budget_-size_)/replay_frame_bytes;}
 // Replace the log atomically with a sealed checkpoint, retaining an
 // appendable descriptor on the new inode. A pre-rename crash leaves the
 // old log intact; after rename the new complete log is authoritative.
 void replace(std::span<const ReplayEvent> events,void(*checkpoint)(JournalStage)=journal_noop){
  if(poisoned_)throw std::logic_error("ambiguous replay log");
  if(events.empty()||events.size()>budget_/replay_frame_bytes)throw std::length_error("checkpoint exceeds budget");
  auto parent=path_.parent_path();if(parent.empty())parent=".";
  auto pattern=path_.string()+".checkpoint.XXXXXX";
  int dir=::open(parent.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
  journal_check(dir>=0,"open checkpoint directory");
  int temporary=-1;bool created=false,renamed=false;
  try{
   temporary=::mkstemp(pattern.data());journal_check(temporary>=0,"create checkpoint");
   created=true;
   journal_check(::fcntl(temporary,F_SETFL,O_APPEND)==0,"set checkpoint append");
   journal_check(::fcntl(temporary,F_SETFD,FD_CLOEXEC)==0,"set checkpoint cloexec");
   std::uint64_t sequence=1;
   for(const auto& event:events){
    const auto bytes=encode_replay(event,sequence++);std::size_t offset=0;
    while(offset<bytes.size()){
     auto n=::write(temporary,bytes.data()+offset,bytes.size()-offset);
     if(n<0&&errno==EINTR)continue;
     if(n==0)throw std::runtime_error("zero-length checkpoint write");
     journal_check(n>0,"write checkpoint");offset+=static_cast<std::size_t>(n);
    }
   }
   checkpoint(JournalStage::written);journal_sync(temporary,"sync checkpoint");checkpoint(JournalStage::synced);
   journal_check(::rename(pattern.c_str(),path_.c_str())==0,"rename checkpoint");renamed=true;
   checkpoint(JournalStage::renamed);journal_sync(dir,"sync checkpoint directory");
   ::close(fd_);fd_=temporary;temporary=-1;
   size_=events.size()*replay_frame_bytes;next_=sequence;initial_.clear();
  }catch(...){
   if(temporary>=0)::close(temporary);
   if(created&&!renamed)::unlink(pattern.c_str());
   ::close(dir);poisoned_=true;throw;
  }
  ::close(dir);
 }
 void append(const ReplayEvent& event,void(*checkpoint)(JournalStage)=journal_noop){
  if(poisoned_)throw std::logic_error("ambiguous replay append");
  if(!can_append(1))throw std::length_error("replay budget exceeded");
  if(next_==std::numeric_limits<std::uint64_t>::max())throw std::overflow_error("replay sequence exhausted");
  const auto bytes=encode_replay(event,next_);
  try{
   std::size_t offset=0;
   while(offset<bytes.size()){
    auto n=::write(fd_,bytes.data()+offset,bytes.size()-offset);
    if(n<0&&errno==EINTR)continue;
    if(n==0)throw std::runtime_error("zero-length replay append");
    journal_check(n>0,"write replay frame");offset+=static_cast<std::size_t>(n);
   }
   checkpoint(JournalStage::written);journal_sync(fd_,"sync replay frame");checkpoint(JournalStage::synced);
  }catch(...){poisoned_=true;throw;}
  size_+=bytes.size();++next_;
 }
};
}
