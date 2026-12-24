#pragma once
#include "durable_journal.hpp"
#include <sys/stat.h>
#include <utility>

namespace trading {
// Legacy 54-byte frames or a packed checkpoint plus 54-byte suffix. One writer owns a path;
// do not replace or modify it externally while open.
enum class JournalTailPolicy { reject, truncate_partial };
class AppendFeedbackJournal {
 static constexpr std::size_t frame_size = 54;
 std::filesystem::path path_;
 int fd_ = -1;
 std::size_t size_ = 0, max_bytes_;
 std::uint64_t next_ = 1;
 bool poisoned_ = false;
 std::size_t discarded_ = 0, checkpoint_records_ = 0;
 std::vector<SequencedFeedback> initial_;

 void scan(JournalTailPolicy policy) {
  struct stat info {};
  journal_check(::fstat(fd_, &info) == 0, "stat append journal");
  if (!S_ISREG(info.st_mode) || info.st_size < 0)
   throw std::invalid_argument("append journal is not a regular file");
  if (static_cast<std::uintmax_t>(info.st_size) > max_bytes_)
   throw std::length_error("journal exceeds byte budget");
  size_ = static_cast<std::size_t>(info.st_size);
  auto bytes=read_feedback_bytes(path_,max_bytes_);
  if(bytes.size()!=size_)throw std::runtime_error("journal changed during scan");
  auto recovery=decode_feedback_storage(bytes,policy==JournalTailPolicy::truncate_partial);
  next_=recovery.records.size()+1;
  checkpoint_records_=recovery.checkpoint_records;
  initial_=std::move(recovery.records);
  if(recovery.discarded){
   journal_check(::ftruncate(fd_,static_cast<off_t>(size_-recovery.discarded))==0,"truncate incomplete journal tail");
   discarded_=recovery.discarded;size_-=discarded_;
  }
 }
public:
 explicit AppendFeedbackJournal(const std::filesystem::path& path,
  JournalTailPolicy policy = JournalTailPolicy::reject,
  std::size_t max_bytes = journal_default_max_bytes) : path_(path), max_bytes_(max_bytes) {
  auto parent = path.parent_path();
  if (parent.empty()) parent = ".";
  int dir = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  journal_check(dir >= 0, "open append journal directory");
  try {
   fd_ = ::open(path.c_str(), O_RDWR | O_APPEND | O_CREAT | O_CLOEXEC | O_NONBLOCK, 0600);
   journal_check(fd_ >= 0, "open append journal");
   scan(policy);
   // Ensure newly created files and explicit tail repairs are durable.
   journal_sync(fd_, "sync recovered append journal");
   journal_sync(dir, "sync append journal directory");
  } catch (...) {
   if (fd_ >= 0) ::close(fd_);
   ::close(dir);
   throw;
  }
  ::close(dir);
 }
 ~AppendFeedbackJournal() { if (fd_ >= 0) ::close(fd_); }
 AppendFeedbackJournal(const AppendFeedbackJournal&) = delete;
 AppendFeedbackJournal& operator=(const AppendFeedbackJournal&) = delete;

 std::uint64_t next_sequence() const { return next_; }
 std::size_t size_bytes() const { return size_; }
 std::size_t discarded_tail_bytes() const { return discarded_; }

 std::vector<SequencedFeedback> take_initial(){return std::move(initial_);}
 std::size_t checkpoint_records()const{return checkpoint_records_;}
 // Atomic replacement of a packed prefix. Never discard notice identities or
 // timestamps. No growth for small or already compacted journals.
 bool compact(void(*hook)(JournalStage)=journal_noop){
  if(poisoned_)throw std::logic_error("ambiguous append; reopen journal");
  auto records=load_feedback_journal(path_,max_bytes_);
  if(records.size()+1!=next_)throw std::logic_error("journal changed during compaction");
  auto bytes=encode_feedback_checkpoint(records);
  if(bytes.size()>=size_)return false;
  auto parent=path_.parent_path();if(parent.empty())parent=".";
  auto pattern=path_.string()+".feedback.XXXXXX";
  int dir=::open(parent.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);
  journal_check(dir>=0,"open feedback checkpoint directory");
  int fd=-1;bool created=false,renamed=false;
  try{
   fd=::mkstemp(pattern.data());journal_check(fd>=0,"create feedback checkpoint");created=true;
   journal_check(::fcntl(fd,F_SETFL,O_APPEND)==0,"set checkpoint append");
   journal_check(::fcntl(fd,F_SETFD,FD_CLOEXEC)==0,"set checkpoint cloexec");
   std::size_t offset=0;
   while(offset<bytes.size()){
    auto n=::write(fd,bytes.data()+offset,bytes.size()-offset);
    if(n<0&&errno==EINTR)continue;
    if(n==0)throw std::runtime_error("zero-length feedback checkpoint write");
    journal_check(n>0,"write feedback checkpoint");offset+=static_cast<std::size_t>(n);
   }
   hook(JournalStage::written);journal_sync(fd,"sync feedback checkpoint");hook(JournalStage::synced);
   journal_check(::rename(pattern.c_str(),path_.c_str())==0,"rename feedback checkpoint");renamed=true;
   hook(JournalStage::renamed);journal_sync(dir,"sync feedback checkpoint directory");
   ::close(fd_);fd_=fd;fd=-1;size_=bytes.size();checkpoint_records_=records.size();initial_.clear();
  }catch(...){
   if(fd>=0)::close(fd);
   if(created&&!renamed)::unlink(pattern.c_str());
   ::close(dir);poisoned_=true;throw;
  }
  ::close(dir);return true;
 }
 void append(const SequencedFeedback& record,
             void (*checkpoint)(JournalStage) = journal_noop) {
  if (poisoned_) throw std::logic_error("ambiguous append; reopen journal");
  if (record.sequence != next_ || next_ == std::numeric_limits<std::uint64_t>::max())
   throw std::invalid_argument("invalid append journal sequence");
  if (frame_size > max_bytes_ - size_)
   throw std::length_error("journal exceeds byte budget");
  const auto bytes = encode_feedback_journal(std::span<const SequencedFeedback>(&record, 1));
  // Validate the encoded record before changing disk contents.
  if (decode_feedback_journal(bytes).front() != record)
   throw std::invalid_argument("invalid append journal record");
  try {
   std::size_t offset = 0;
   while (offset < bytes.size()) {
    auto n = ::write(fd_, bytes.data() + offset, bytes.size() - offset);
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) throw std::runtime_error("zero-length append journal write");
    journal_check(n > 0, "append journal record");
    offset += static_cast<std::size_t>(n);
   }
   checkpoint(JournalStage::written);
   journal_sync(fd_, "sync appended journal record");
   checkpoint(JournalStage::synced);
  } catch (...) {
   // A failed call may already have written a complete record. Reopen and
   // inspect the durable prefix before resubmitting; never blindly retry.
   poisoned_ = true;
   throw;
  }
  size_ += frame_size;
  ++next_;
 }
};
}
