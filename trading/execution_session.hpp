#pragma once
#include "execution.hpp"
#include <span>
#include <string>

namespace trading {
enum class FeedbackKind : std::uint8_t { acknowledgement = 1, fill = 2 };
enum class SessionHealth : std::uint8_t { healthy, uncertain, escalated };

struct SequencedFeedback {
 std::uint64_t sequence{}, message_id{};
 FeedbackKind kind{FeedbackKind::acknowledgement};
 std::uint64_t client_order_id{};
 bool accepted{};
 Value price{}, quantity{};
 Timestamp received_ns{};
 bool operator==(const SequencedFeedback&) const = default;
};

inline std::uint32_t execution_crc32(std::span<const std::uint8_t> bytes) {
 std::uint32_t crc = 0xffffffffu;
 for (auto byte : bytes) {
  crc ^= byte;
  for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
 }
 return ~crc;
}

inline void append_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
 for (int shift = 0; shift < 64; shift += 8) bytes.push_back(std::uint8_t(value >> shift));
}
inline std::uint64_t read_u64(std::span<const std::uint8_t> bytes, std::size_t offset) {
 std::uint64_t value = 0;
 for (int shift = 0; shift < 64; shift += 8) value |= std::uint64_t(bytes[offset++]) << shift;
 return value;
}

inline std::vector<std::uint8_t> encode_feedback_journal(std::span<const SequencedFeedback> records) {
 constexpr std::size_t payload_size = 50;
 std::vector<std::uint8_t> bytes;
 bytes.reserve(records.size() * (payload_size + 4));
 for (const auto& record : records) {
  const auto start = bytes.size();
  append_u64(bytes, record.sequence);
  append_u64(bytes, record.message_id);
  bytes.push_back(std::uint8_t(record.kind));
  append_u64(bytes, record.client_order_id);
  bytes.push_back(record.accepted ? 1 : 0);
  append_u64(bytes, std::uint64_t(record.price));
  append_u64(bytes, std::uint64_t(record.quantity));
  append_u64(bytes, record.received_ns);
  const auto crc = execution_crc32(std::span<const std::uint8_t>(bytes).subspan(start, payload_size));
  for (int shift = 0; shift < 32; shift += 8) bytes.push_back(std::uint8_t(crc >> shift));
 }
 return bytes;
}

inline std::vector<SequencedFeedback> decode_feedback_journal(std::span<const std::uint8_t> bytes) {
 constexpr std::size_t payload_size = 50, record_size = 54;
 if (bytes.size() % record_size) throw std::invalid_argument("truncated execution journal");
 std::vector<SequencedFeedback> records;
 for (std::size_t offset = 0; offset < bytes.size(); offset += record_size) {
  const auto expected_crc = std::uint32_t(bytes[offset + 50]) |
   (std::uint32_t(bytes[offset + 51]) << 8) | (std::uint32_t(bytes[offset + 52]) << 16) |
   (std::uint32_t(bytes[offset + 53]) << 24);
  if (execution_crc32(bytes.subspan(offset, payload_size)) != expected_crc)
   throw std::invalid_argument("execution journal checksum mismatch");
  SequencedFeedback record;
  record.sequence = read_u64(bytes, offset);
  record.message_id = read_u64(bytes, offset + 8);
  record.kind = FeedbackKind(bytes[offset + 16]);
  record.client_order_id = read_u64(bytes, offset + 17);
  record.accepted = bytes[offset + 25] != 0;
  record.price = Value(read_u64(bytes, offset + 26));
  record.quantity = Value(read_u64(bytes, offset + 34));
  record.received_ns = read_u64(bytes, offset + 42);
  if (!record.sequence || !record.message_id ||
      (record.kind != FeedbackKind::acknowledgement && record.kind != FeedbackKind::fill))
   throw std::invalid_argument("invalid execution journal record");
  records.push_back(record);
 }
 return records;
}

class SequencedExecutionSession {
 ExecutionTracker& tracker_;
 FeedbackDeduplicator deduplicator_;
 std::uint64_t expected_sequence_{1};
 SessionHealth health_{SessionHealth::healthy};
 std::string reason_;
public:
 explicit SequencedExecutionSession(ExecutionTracker& tracker) : tracker_(tracker) {}
 bool apply(const SequencedFeedback& feedback) {
  if (health_ != SessionHealth::healthy) return false;
  if (feedback.sequence != expected_sequence_) {
   health_ = SessionHealth::uncertain;
   reason_ = "feedback sequence gap";
   return false;
  }
  ++expected_sequence_;
  if (!deduplicator_.accept(feedback.message_id)) return true;
  if (feedback.kind == FeedbackKind::acknowledgement)
   tracker_.acknowledge(feedback.client_order_id, feedback.accepted, feedback.received_ns);
  else
   tracker_.fill(feedback.client_order_id, feedback.price, feedback.quantity, feedback.received_ns);
  return true;
 }
 void mark_uncertain(std::string reason) {
  if (health_ == SessionHealth::healthy) { health_ = SessionHealth::uncertain; reason_ = std::move(reason); }
 }
 void escalate() {
  if (health_ != SessionHealth::uncertain) throw std::logic_error("session is not uncertain");
  health_ = SessionHealth::escalated;
 }
 std::uint64_t expected_sequence() const { return expected_sequence_; }
 SessionHealth health() const { return health_; }
 const std::string& reason() const { return reason_; }
};
}
