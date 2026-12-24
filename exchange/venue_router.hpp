#pragma once
#include "order_book.hpp"
#include <compare>
#include <memory>
#include <utility>

namespace exchange {
using VenueId = std::uint32_t;
using InstrumentId = std::uint32_t;

struct Route {
 VenueId venue{};
 InstrumentId instrument{};
 auto operator<=>(const Route&) const = default;
};
enum class RouteReject { none, unknown_venue, unknown_instrument, invalid_order, unknown_order };
struct RoutedResult {
 Route route;
 OrderState state{OrderState::rejected};
 RouteReject reject{RouteReject::none};
 Sequence sequence{};
 I remaining{};
 std::vector<Fill> fills;
 bool accepted() const { return reject == RouteReject::none; }
};
struct RoutedQuote {
 Route route;
 Sequence sequence{};
 std::optional<PriceLevel> bid, ask;
 bool operator==(const RoutedQuote&) const = default;
};

// Explicitly registered books only. IDs, FIFO and sequence numbers are
// local to (venue, instrument); callers must retain the route on feedback.
class VenueRouter {
 using Instruments = std::map<InstrumentId, std::unique_ptr<Book>>;
 std::map<VenueId, Instruments> venues_;

 struct Lookup { Book* book; RouteReject rejection; };
 Lookup find(Route route) {
  auto venue = venues_.find(route.venue);
  if (venue == venues_.end()) return {nullptr, RouteReject::unknown_venue};
  auto instrument = venue->second.find(route.instrument);
  if (instrument == venue->second.end()) return {nullptr, RouteReject::unknown_instrument};
  return {instrument->second.get(), RouteReject::none};
 }
 const Book* find(Route route) const {
  auto venue = venues_.find(route.venue);
  if (venue == venues_.end()) return nullptr;
  auto instrument = venue->second.find(route.instrument);
  return instrument == venue->second.end() ? nullptr : instrument->second.get();
 }
 static RoutedResult rejected(Route route, RouteReject reason, Sequence sequence = 0, I qty = 0) {
  return {route, OrderState::rejected, reason, sequence, qty, {}};
 }
 static RoutedResult finished(Route route, Book& book, SubmitResult result) {
  return {route, result.state, RouteReject::none, book.sequence(), result.remaining, std::move(result.fills)};
 }
 static bool valid_enums(Order order) {
  return (order.side == Side::buy || order.side == Side::sell) &&
         (order.type == OrderType::limit || order.type == OrderType::market) &&
         (order.tif == TimeInForce::gtc || order.tif == TimeInForce::ioc || order.tif == TimeInForce::fok);
 }
public:
 void add_venue(VenueId id) {
  if (!id || !venues_.try_emplace(id).second)
   throw std::invalid_argument("invalid or duplicate venue");
 }
 void add_instrument(Route route, InstrumentConfig config = {}, RiskLimits risk = {}) {
  auto venue = venues_.find(route.venue);
  if (venue == venues_.end() || !route.instrument || venue->second.contains(route.instrument))
   throw std::invalid_argument("invalid or duplicate instrument route");
  if (config.tick_size <= 0 || config.lot_size <= 0 ||
      (config.self_trade != SelfTradePolicy::allow &&
       config.self_trade != SelfTradePolicy::cancel_aggressor &&
       config.self_trade != SelfTradePolicy::cancel_resting) ||
      risk.max_order_qty <= 0 || risk.max_notional <= 0)
   throw std::invalid_argument("invalid route configuration");
  venue->second.emplace(route.instrument, std::make_unique<Book>(config, risk));
 }
 RoutedResult submit(Route route, Order order) {
  auto found = find(route);
  if (!found.book) return rejected(route, found.rejection, 0, order.qty);
  auto& book = *found.book;
  if (!valid_enums(order)) return rejected(route, RouteReject::invalid_order, book.sequence(), order.qty);
  try { return finished(route, book, book.submit_order(order)); }
  catch (const std::invalid_argument&) {
   return rejected(route, RouteReject::invalid_order, book.sequence(), order.qty);
  }
 }
 RoutedResult amend(Route route, I id, I price, I qty) {
  auto found = find(route);
  if (!found.book) return rejected(route, found.rejection, 0, qty);
  auto& book = *found.book;
  if (!book.lookup(id)) return rejected(route, RouteReject::unknown_order, book.sequence(), qty);
  try { return finished(route, book, book.amend_order(id, price, qty)); }
  catch (const std::invalid_argument&) {
   return rejected(route, RouteReject::invalid_order, book.sequence(), qty);
  }
 }
 RoutedResult cancel(Route route, I id) {
  auto found = find(route);
  if (!found.book) return rejected(route, found.rejection);
  auto& book = *found.book;
  if (!book.cancel(id)) return rejected(route, RouteReject::unknown_order, book.sequence());
  return {route, OrderState::cancelled, RouteReject::none, book.sequence(), 0, {}};
 }
 std::vector<VenueId> venue_ids() const {
  std::vector<VenueId> out;for(const auto& [id,books]:venues_){(void)books;out.push_back(id);}return out;
 }
 std::vector<std::pair<Route,BookSnapshot>> snapshots() const {
  std::vector<std::pair<Route,BookSnapshot>> out;
  for(const auto& [venue,books]:venues_)for(const auto& [instrument,book]:books)
   out.emplace_back(Route{venue,instrument},book->snapshot());
  return out;
 }
 void restore_book(Route route,const BookSnapshot& state) {
  add_instrument(route,state.config,state.risk);
  try{find(route).book->restore(state);}
  catch(...){venues_.at(route.venue).erase(route.instrument);throw;}
 }
 std::optional<Order> lookup(Route route, I id) const {
  const auto* book = find(route);
  return book ? book->lookup(id) : std::nullopt;
 }
 std::optional<RoutedQuote> quote(Route route) const {
  const auto* book = find(route);
  if (!book) return {};
  return RoutedQuote{route, book->sequence(), book->best_level(Side::buy), book->best_level(Side::sell)};
 }
};
}
