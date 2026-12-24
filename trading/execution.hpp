#pragma once
#include "opportunity.hpp"
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace trading {
enum class ExecutionSide : std::uint8_t { buy, sell };

struct ExecutionOrder {
 std::uint64_t client_order_id{};
 VenueId venue{};
 InstrumentId instrument{};
 ExecutionSide side{ExecutionSide::buy};
 Value price{}, quantity{};
};

struct ExecutionAcknowledgement {
 std::uint64_t client_order_id{};
 VenueId venue{};
 bool accepted{};
 Timestamp received_ns{};
};

struct ExecutionFill {
 std::uint64_t client_order_id{};
 VenueId venue{};
 InstrumentId instrument{};
 ExecutionSide side{ExecutionSide::buy};
 Value price{}, quantity{}, resulting_position{};
 Timestamp received_ns{};
};

inline ExecutionOrder residual_hedge(std::uint64_t client_order_id, VenueId venue,
                                     InstrumentId instrument, Value initial_position,
                                     Value current_position, Value price) {
 if (!client_order_id || !venue || !instrument || price <= 0) throw std::invalid_argument("invalid hedge");
 if (current_position == initial_position) return {};
 Arithmetic arithmetic;
 const auto difference = arithmetic.sub(current_position, initial_position);
 if (arithmetic.saturated || difference == std::numeric_limits<Value>::min())
  throw std::overflow_error("hedge quantity overflow");
 return {client_order_id, venue, instrument,
         difference > 0 ? ExecutionSide::sell : ExecutionSide::buy,
         price, difference > 0 ? difference : -difference};
}

class FeedbackDeduplicator {
 std::unordered_set<std::uint64_t> seen_;
 std::size_t duplicates_{};
public:
 bool accept(std::uint64_t message_id) {
  if (!message_id) throw std::invalid_argument("invalid feedback message ID");
  if (!seen_.insert(message_id).second) { ++duplicates_; return false; }
  return true;
 }
 std::size_t accepted() const { return seen_.size(); }
 std::size_t duplicates() const { return duplicates_; }
};

class ExecutionTracker {
 struct State { ExecutionOrder order; Value remaining{}; bool acknowledged{}, accepted{}; };
 std::map<std::uint64_t, State> orders_;
 std::map<InstrumentId, Value> positions_;
 std::vector<ExecutionAcknowledgement> acknowledgements_;
 std::vector<ExecutionFill> fills_;
public:
 void set_position(InstrumentId instrument, Value position) {
  if (!instrument) throw std::invalid_argument("invalid instrument");
  positions_[instrument] = position;
 }
 Value position(InstrumentId instrument) const {
  const auto found = positions_.find(instrument);
  return found == positions_.end() ? 0 : found->second;
 }
 void register_order(ExecutionOrder order) {
  if (!order.client_order_id || !order.venue || !order.instrument || order.price <= 0 || order.quantity <= 0 ||
      (order.side != ExecutionSide::buy && order.side != ExecutionSide::sell) ||
      !orders_.emplace(order.client_order_id, State{order, order.quantity}).second)
   throw std::invalid_argument("invalid execution order");
 }
 void acknowledge(std::uint64_t client_order_id, bool accepted, Timestamp received_ns) {
  auto found = orders_.find(client_order_id);
  if (found == orders_.end() || found->second.acknowledged) throw std::logic_error("invalid acknowledgement");
  found->second.acknowledged = true;
  found->second.accepted = accepted;
  acknowledgements_.push_back({client_order_id, found->second.order.venue, accepted, received_ns});
 }
 const ExecutionFill& fill(std::uint64_t client_order_id, Value price, Value quantity, Timestamp received_ns) {
  auto found = orders_.find(client_order_id);
  if (found == orders_.end() || !found->second.acknowledged || !found->second.accepted || price <= 0 ||
      quantity <= 0 || quantity > found->second.remaining) throw std::logic_error("invalid fill");
  const auto& order = found->second.order;
  if ((order.side == ExecutionSide::buy && price > order.price) ||
      (order.side == ExecutionSide::sell && price < order.price))
   throw std::logic_error("fill violates limit price");
  auto current = position(order.instrument);
  Value delta = order.side == ExecutionSide::buy ? quantity : -quantity;
  if ((delta > 0 && current > std::numeric_limits<Value>::max() - delta) ||
      (delta < 0 && current < std::numeric_limits<Value>::min() - delta)) throw std::overflow_error("position overflow");
  found->second.remaining -= quantity;
  current += delta;
  positions_[order.instrument] = current;
  fills_.push_back({client_order_id, order.venue, order.instrument, order.side, price, quantity, current, received_ns});
  return fills_.back();
 }
 Value remaining(std::uint64_t client_order_id) const { return orders_.at(client_order_id).remaining; }
 const auto& acknowledgements() const { return acknowledgements_; }
 const auto& fills() const { return fills_; }
};
}
