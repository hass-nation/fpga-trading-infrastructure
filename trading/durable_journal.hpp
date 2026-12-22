#pragma once
#include "execution_session.hpp"
#include <filesystem>
#include <fstream>
#include <system_error>
#include <cerrno>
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
inline void persist_feedback_journal(const std::filesystem::path& path,
 std::span<const SequencedFeedback> records,
 void (*checkpoint)(JournalStage) = journal_noop) {
 auto bytes = encode_feedback_journal(records);
 auto parent = path.parent_path();
 if (parent.empty()) parent = ".";
 int dir = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
 journal_check(dir >= 0, "open journal directory");
 auto pattern = path.string() + ".tmp.XXXXXX";
 int fd = -1;
 bool renamed = false;
 try {
  fd = ::mkstemp(pattern.data());
  journal_check(fd >= 0, "create journal temporary");
  std::size_t offset = 0;
  while (offset < bytes.size()) {
   auto n = ::write(fd, bytes.data() + offset, bytes.size() - offset);
   if (n < 0 && errno == EINTR) continue;
   if (n == 0) throw std::runtime_error("zero-length journal write");
   journal_check(n > 0, "write journal");
   offset += static_cast<std::size_t>(n);
  }
  checkpoint(JournalStage::written);
  journal_check(::fsync(fd) == 0, "sync journal");
  checkpoint(JournalStage::synced);
  int rc = ::close(fd); fd = -1;
  journal_check(rc == 0, "close journal");
  journal_check(::rename(pattern.c_str(), path.c_str()) == 0, "rename journal");
  renamed = true;
  checkpoint(JournalStage::renamed);
  journal_check(::fsync(dir) == 0, "sync journal directory");
 } catch (...) {
  if (fd >= 0) ::close(fd);
  if (!renamed && pattern.find("XXXXXX") == std::string::npos) ::unlink(pattern.c_str());
  ::close(dir);
  throw;
 }
 ::close(dir);
}
inline std::vector<SequencedFeedback> load_feedback_journal(const std::filesystem::path& path) {
 std::ifstream input(path, std::ios::binary);
 if (!input) throw std::runtime_error("cannot open execution journal");
 std::vector<std::uint8_t> bytes;
 char buffer[4096];
 while (input.read(buffer, sizeof buffer) || input.gcount()) {
  bytes.insert(bytes.end(), buffer, buffer + input.gcount());
 }
 if (input.bad() || !input.eof()) throw std::runtime_error("cannot read execution journal");
 return decode_feedback_journal(bytes);
}
}
