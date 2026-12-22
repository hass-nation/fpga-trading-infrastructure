#pragma once
#include "execution_session.hpp"
#include <filesystem>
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
inline std::vector<SequencedFeedback> load_feedback_journal(const std::filesystem::path& path,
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
 return decode_feedback_journal(bytes);
}
}
