#include "venue_router.hpp"
#include <array>
#include <random>
#include <string_view>

using namespace exchange;
namespace {
void require(bool condition, std::string_view message) {
 if (!condition) throw std::runtime_error(std::string(message));
}
template<class Fn> void invalid(Fn fn) {
 bool caught = false;
 try { fn(); } catch (const std::invalid_argument&) { caught = true; }
 require(caught, "invalid registration accepted");
}
void routes() {
 VenueRouter router;
 constexpr Route a{1, 7}, b{2, 7}, c{1, 8};
 invalid([&]{ router.add_venue(0); });
 invalid([&]{ router.add_instrument(a); });
 router.add_venue(1); router.add_venue(2);
 invalid([&]{ router.add_venue(1); });
 invalid([&]{ router.add_instrument({1, 0}); });
 invalid([&]{ router.add_instrument(a, {0, 1}); });
 invalid([&]{ router.add_instrument(a, {}, {0, 100}); });
 router.add_instrument(a, {5, 10, SelfTradePolicy::cancel_aggressor}, {100, 10000});
 router.add_instrument(b, {1, 1, SelfTradePolicy::allow});
 router.add_instrument(c, {1, 1, SelfTradePolicy::cancel_resting});
 invalid([&]{ router.add_instrument(a); });
 require(!router.quote({3,7}) && !router.quote({1,9}), "unknown route materialized");
 require(router.submit({3,7}, {1,100,10}).reject == RouteReject::unknown_venue, "unknown venue");
 require(router.submit({1,9}, {1,100,10}).reject == RouteReject::unknown_instrument, "unknown instrument");
 require(router.quote(a)->sequence == 0 && !router.quote(a)->bid, "new empty quote");
 require(router.submit(a, {1,101,10,7,Side::buy}).reject == RouteReject::invalid_order, "tick");
 require(router.submit(a, {1,100,1,7,Side::buy}).reject == RouteReject::invalid_order, "lot");
 require(router.submit(a, {1,100,110,7,Side::buy}).reject == RouteReject::invalid_order, "max quantity");
 require(router.submit(a, {1,500,30,7,Side::buy}).reject == RouteReject::invalid_order, "notional");
 require(router.submit(a, {1,100,10,7,static_cast<Side>(9)}).reject == RouteReject::invalid_order, "enum");
 require(router.quote(a)->sequence == 0, "rejection mutated sequence");
 for (auto route : {a,b,c}) {
  auto placed = router.submit(route, {1,100,20,7,Side::buy});
  require(placed.accepted() && placed.sequence == 1 && placed.route == route, "route local ID");
 }
 auto added = router.submit(a, {2,100,30,8,Side::buy});
 require(added.accepted() && router.quote(a)->bid == PriceLevel{100,50}, "aggregated quote");
 auto self_a = router.submit(a, {3,100,10,7,Side::sell,OrderType::limit,TimeInForce::fok});
 require(self_a.accepted() && self_a.state == OrderState::cancelled && self_a.fills.empty(), "FOK STP");
 auto self_b = router.submit(b, {3,100,10,7,Side::sell,OrderType::limit,TimeInForce::ioc});
 require(self_b.accepted() && self_b.fills.size() == 1 && self_b.fills[0].maker == 1, "allow STP");
 auto self_c = router.submit(c, {3,100,10,7,Side::sell,OrderType::limit,TimeInForce::ioc});
 require(self_c.accepted() && !router.lookup(c,1) && self_c.fills.empty(), "cancel resting STP");
 require(router.lookup(a,1)->qty == 20 && router.lookup(b,1)->qty == 10, "route leakage");
 auto before = router.quote(a);
 require(router.amend(a,1,101,20).reject == RouteReject::invalid_order && router.quote(a) == before, "invalid amend");
 require(router.amend(a,1,100,10).accepted() && router.quote(a)->bid == PriceLevel{100,40}, "amend quote");
 auto sell = router.submit(a, {4,100,20,9,Side::sell,OrderType::limit,TimeInForce::ioc});
 require(sell.fills.size() == 2 && sell.fills[0].maker == 1 && sell.fills[1].maker == 2, "FIFO");
 require(router.cancel(c,2).reject == RouteReject::unknown_order && router.lookup(a,2), "wrong route cancel");
 require(router.cancel(a,2).accepted() && !router.quote(a)->bid, "cancel quote");
 require(router.submit(a,{1,100,10,7,Side::buy}).reject == RouteReject::invalid_order, "historical ID");
 require(router.quote(b)->bid == PriceLevel{100,10}, "unrelated quote changed");
}
void overflow() {
 VenueRouter router; router.add_venue(1);
 constexpr Route route{1,1};
 const auto huge = std::numeric_limits<I>::max();
 router.add_instrument(route, {}, {huge, huge});
 require(router.submit(route,{1,1,huge,1,Side::buy}).accepted(), "large order");
 require(router.submit(route,{2,1,1,2,Side::buy}).accepted(), "extra order");
 bool caught = false;
 try { (void)router.quote(route); } catch (const std::overflow_error&) { caught = true; }
 require(caught && router.lookup(route,1)->qty == huge, "aggregate overflow not detected");
 require(router.cancel(route,2).accepted() && router.quote(route)->bid->quantity == huge, "overflow recovery");
}
void randomized() {
 VenueRouter router;
 std::array<Route,6> routes{{{1,7},{1,8},{2,7},{2,8},{3,7},{3,8}}};
 std::array<std::unique_ptr<Book>,6> direct;
 std::array<I,6> next{}; next.fill(1);
 for (VenueId v=1;v<=3;++v) router.add_venue(v);
 for (std::size_t i=0;i<routes.size();++i) {
  InstrumentConfig config{I(1+i%2),1,static_cast<SelfTradePolicy>(i%3)};
  router.add_instrument(routes[i],config); direct[i]=std::make_unique<Book>(config);
 }
 std::mt19937 rng(0x3ef7a11);
 for (int event=0;event<12000;++event) {
  const auto index = rng()%routes.size(); auto route=routes[index]; auto& book=*direct[index];
  auto candidate=I(1+rng()%next[index]); auto op=rng()%4;
  if (op<2) {
   Order order{next[index]++, I((95+rng()%11)*(1+index%2)), I(1+rng()%20),
     I(1+rng()%4), rng()%2?Side::buy:Side::sell, OrderType::limit, static_cast<TimeInForce>(rng()%3)};
   auto expected=book.submit_order(order); auto actual=router.submit(route,order);
   require(actual.accepted() && actual.route==route && actual.state==expected.state &&
           actual.remaining==expected.remaining && actual.fills==expected.fills &&
           actual.sequence==book.sequence(), "routed submit differs");
  } else if (op==2) {
   const auto expected=book.cancel(candidate); auto a=router.cancel(route,candidate);
   require(a.accepted()==expected && a.sequence==book.sequence(), "routed cancel differs");
  } else {
   auto price=I((95+rng()%11)*(1+index%2)), qty=I(1+rng()%20);
   auto a=router.amend(route,candidate,price,qty);
   if (!book.lookup(candidate)) require(a.reject==RouteReject::unknown_order, "amend unknown differs");
   else {
    auto expected=book.amend_order(candidate,price,qty);
    require(a.accepted() && a.state==expected.state && a.remaining==expected.remaining &&
            a.fills==expected.fills, "routed amend differs");
   }
   require(a.sequence==book.sequence(), "amend sequence differs");
  }
  for (std::size_t i=0;i<routes.size();++i) {
   const auto q=router.quote(routes[i]);
   require(q && q->route==routes[i] && q->sequence==direct[i]->sequence() &&
           q->bid==direct[i]->best_level(Side::buy) && q->ask==direct[i]->best_level(Side::sell), "quote isolation");
   // Sample order lookup across all routes, including identical IDs.
   auto id=I(1+rng()%next[i]);
   require(router.lookup(routes[i],id)==direct[i]->lookup(id), "order isolation");
  }
 }
}
}
int main() { routes(); overflow(); randomized(); }
