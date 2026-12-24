#pragma once
#include "durable_journal.hpp"
#include <sys/stat.h>
#include <utility>

namespace trading {
// Same 54-byte format as the snapshot API. Only one writer may own a path;
// do not replace or modify it externally while open.
enum class JournalTailPolicy { reject, truncate_partial };
class AppendFeedbackJournal {
 static constexpr std::size_t frame_size = 54;
 int fd_ = -1;
 std::size_t size_ = 0, max_bytes_;
 std::uint64_t next_ = 1;
 bool poisoned_ = false;
 std::size_t discarded_ = 0;

 void scan(JournalTailPolicy policy) {
  struct stat info {};
  journal_check(::fstat(fd_, &info) == 0, "stat append journal");
  if (!S_ISREG(info.st_mode) || info.st_size < 0)
   throw std::invalid_argument("append journal is not a regular file");
  if (static_cast<std::uintmax_t>(info.st_size) > max_bytes_)
   throw std::length_error("journal exceeds byte budget");
  size_ = static_cast<std::size_t>(info.st_size);
  const auto complete = size_ - size_ % frame_size;
  std::uint8_t bytes[frame_size];
  for (std::size_t offset = 0; offset < complete; offset += frame_size) {
   std::size_t read = 0;
   while (read < frame_size) {
    auto n = ::pread(fd_, bytes + read, frame_size - read,
                     static_cast<off_t>(offset + read));
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) throw std::runtime_error("journal changed during recovery");
    journal_check(n > 0, "read append journal");
    read += static_cast<std::size_t>(n);
   }
   const auto decoded = decode_feedback_journal(bytes);
   if (decoded.front().sequence != next_)
    throw std::invalid_argument("append journal sequence mismatch");
   ++next_;
  }
  if (complete != size_) {
   if (policy == JournalTailPolicy::reject)
    throw std::invalid_argument("truncated append journal");
   // Never discard a complete corrupt frame, even if it is last.
   journal_check(::ftruncate(fd_, static_cast<off_t>(complete)) == 0,
                 "truncate incomplete journal tail");
   discarded_ = size_ - complete;
   size_ = complete;
  }
 }
public:
 explicit AppendFeedbackJournal(const std::filesystem::path& path,
  JournalTailPolicy policy = JournalTailPolicy::reject,
  std::size_t max_bytes = journal_default_max_bytes) : max_bytes_(max_bytes) {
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
