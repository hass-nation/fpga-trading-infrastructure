#include "durable_journal.hpp"
#include <sys/wait.h>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace trading;
struct Result { const char* name; SessionHealth health; Value position; std::uint64_t expected_sequence; std::size_t persisted_records; bool replayed, corruption_detected, operator_escalated; };
void require(bool value, std::string_view message) { if (!value) throw std::runtime_error(std::string(message)); }
ExecutionOrder hedge_order() { return {3001, 1, 7, ExecutionSide::sell, 99, 10}; }
std::array<SequencedFeedback, 2> feedback() {
 return {SequencedFeedback{1, 6001, FeedbackKind::acknowledgement, 3001, true, 0, 0, 100},
         SequencedFeedback{2, 6002, FeedbackKind::fill, 3001, false, 99, 10, 200}};
}
ExecutionTracker tracker() {
 ExecutionTracker value; value.set_position(7, 14); value.register_order(hedge_order()); return value;
}

Result clean_restart() {
 const auto records = feedback();
 const auto durable = encode_feedback_journal(records);
 auto restored = tracker(); SequencedExecutionSession session(restored);
 for (const auto& record : decode_feedback_journal(durable)) require(session.apply(record), "replay failed");
 return {"clean_restart", session.health(), restored.position(7), session.expected_sequence(), records.size(), true, false, false};
}
Result tail_recovery() {
 const auto records = feedback();
 const auto durable = encode_feedback_journal(std::span<const SequencedFeedback>(records).first(1));
 auto restored = tracker(); SequencedExecutionSession session(restored);
 for (const auto& record : decode_feedback_journal(durable)) require(session.apply(record), "prefix replay failed");
 require(session.apply(records[1]), "tail recovery failed");
 return {"tail_recovery", session.health(), restored.position(7), session.expected_sequence(), 1, true, false, false};
}
Result gap_escalation() {
 auto restored = tracker(); SequencedExecutionSession session(restored);
 const auto records = feedback(); require(session.apply(records[0]), "ack failed");
 auto gap = records[1]; gap.sequence = 3; require(!session.apply(gap), "gap accepted"); session.escalate();
 return {"gap_escalation", session.health(), restored.position(7), session.expected_sequence(), 1, false, false, true};
}
Result corruption_escalation() {
 auto records = feedback(); auto durable = encode_feedback_journal(records); durable[30] ^= 0x80;
 auto restored = tracker(); SequencedExecutionSession session(restored); bool detected = false;
 try { (void)decode_feedback_journal(durable); } catch (const std::invalid_argument&) { detected = true; }
 require(detected, "corruption accepted"); session.mark_uncertain("journal checksum failure"); session.escalate();
 return {"corruption_escalation", session.health(), restored.position(7), session.expected_sequence(), records.size(), false, true, true};
}
std::array<Result, 4> run() { return {clean_restart(), tail_recovery(), gap_escalation(), corruption_escalation()}; }
void verify_disk() {
 char directory[] = "/tmp/execution-journal-XXXXXX";
 require(::mkdtemp(directory) != nullptr, "temporary directory failed");
 struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{directory};
 const auto path = cleanup.path / "session.bin";
 const auto records = feedback();
 const auto prefix = std::span<const SequencedFeedback>(records).first(1);
 persist_feedback_journal(path, prefix);
 require(load_feedback_journal(path) == std::vector<SequencedFeedback>(prefix.begin(), prefix.end()), "prefix mismatch");
 for (int stage = 0; stage < 3; ++stage) {
  persist_feedback_journal(path, prefix);
  const auto child = ::fork();
  require(child >= 0, "fork failed");
  if (child == 0) {
   try {
    if (stage == 0) persist_feedback_journal(path, records, [](JournalStage s) { if (s == JournalStage::written) ::_exit(42); });
    if (stage == 1) persist_feedback_journal(path, records, [](JournalStage s) { if (s == JournalStage::synced) ::_exit(42); });
    if (stage == 2) persist_feedback_journal(path, records, [](JournalStage s) { if (s == JournalStage::renamed) ::_exit(42); });
   } catch (...) { ::_exit(43); }
   ::_exit(44);
  }
  int status = 0;
  require(::waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 42, "crash injection failed");
  const auto loaded = load_feedback_journal(path);
  const auto expected = stage == 2 ? std::vector<SequencedFeedback>(records.begin(), records.end()) : std::vector<SequencedFeedback>(prefix.begin(), prefix.end());
  require(loaded == expected, "atomic snapshot mismatch");
  auto restored = tracker(); SequencedExecutionSession session(restored);
  for (const auto& record : loaded) require(session.apply(record), "disk replay failed");
  require(restored.position(7) == (stage == 2 ? 4 : 14), "disk replay position mismatch");
 }
 persist_feedback_journal(path, records);
 require(load_feedback_journal(path).size() == 2, "durable replacement failed");
 const auto exact_size = encode_feedback_journal(records).size();
 require(load_feedback_journal(path, exact_size).size() == 2, "exact budget rejected");
 bool budget_rejected = false;
 try { (void)load_feedback_journal(path, exact_size - 1); } catch (const std::length_error&) { budget_rejected = true; }
 require(budget_rejected, "oversized journal read accepted");
 budget_rejected = false;
 try { persist_feedback_journal(path, records, journal_noop, exact_size - 1); } catch (const std::length_error&) { budget_rejected = true; }
 require(budget_rejected && load_feedback_journal(path).size() == 2, "oversized write changed snapshot");
 const auto tricky_path = cleanup.path / "XXXXXX-session.bin";
 persist_feedback_journal(tricky_path, prefix);
 bool injected = false;
 try { persist_feedback_journal(tricky_path, records, [](JournalStage s) {
  if (s == JournalStage::written) throw std::runtime_error("injected write failure");
 }); } catch (const std::runtime_error&) { injected = true; }
 require(injected && load_feedback_journal(tricky_path).size() == 1, "failed write changed snapshot");
 for (const auto& entry : std::filesystem::directory_iterator(cleanup.path))
  require(!entry.path().filename().string().starts_with("XXXXXX-session.bin.tmp."), "temporary file leaked");
 std::filesystem::resize_file(path, 107);
 bool rejected = false;
 try { (void)load_feedback_journal(path); } catch (const std::invalid_argument&) { rejected = true; }
 require(rejected, "truncated disk journal accepted");
 persist_feedback_journal(path, records);
 { std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary); file.seekp(30); file.put(char(0xff)); }
 rejected = false;
 try { (void)load_feedback_journal(path); } catch (const std::invalid_argument&) { rejected = true; }
 require(rejected, "corrupted disk journal accepted");
}
void verify(const std::array<Result, 4>& results) {
 verify_disk();
 require(results[0].position == 4 && results[0].expected_sequence == 3 && results[0].replayed, "restart mismatch");
 require(results[1].position == 4 && results[1].expected_sequence == 3 && results[1].replayed, "tail mismatch");
 require(results[2].health == SessionHealth::escalated && results[2].position == 14, "gap escalation mismatch");
 require(results[3].health == SessionHealth::escalated && results[3].corruption_detected, "corruption mismatch");
}
const char* health_name(SessionHealth health) { return health == SessionHealth::healthy ? "healthy" : health == SessionHealth::uncertain ? "uncertain" : "escalated"; }
void write_json(const std::array<Result, 4>& results) {
 std::cout << "{\n  \"schema\": \"execution-session-v1\",\n  \"record_bytes\": 54,\n  \"cases\": [\n";
 for (std::size_t index = 0; index < results.size(); ++index) { const auto& result = results[index]; if (index) std::cout << ",\n";
  std::cout << "    {\"name\": \"" << result.name << "\", \"health\": \"" << health_name(result.health)
   << "\", \"position\": " << result.position << ", \"expected_sequence\": " << result.expected_sequence
   << ", \"persisted_records\": " << result.persisted_records << ", \"replayed\": " << (result.replayed ? "true" : "false")
   << ", \"corruption_detected\": " << (result.corruption_detected ? "true" : "false")
   << ", \"operator_escalated\": " << (result.operator_escalated ? "true" : "false") << "}"; }
 std::cout << "\n  ]\n}\n";
}
}
int main(int argc, char** argv) { try { const auto results = run(); if (argc == 2 && std::string_view(argv[1]) == "--verify") verify(results); else if (argc != 1) throw std::invalid_argument("usage: execution_session [--verify]"); write_json(results); } catch (const std::exception& error) { std::cerr << "execution_session: " << error.what() << '\n'; return 1; } }
