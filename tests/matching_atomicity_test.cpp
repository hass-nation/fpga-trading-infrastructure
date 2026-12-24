#include "order_book.hpp"
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>
#include <tuple>
using namespace exchange;
namespace {
void require(bool ok, std::string_view message) {
 if (!ok) throw std::runtime_error(std::string(message));
}
void amendments() {
 Book book({5, 10, SelfTradePolicy::allow}, {100, 10'000});
 book.submit_order({1, 100, 40, 7, Side::buy});
 book.submit_order({2, 100, 20, 8, Side::buy});
 const auto original = book.orders();
 const auto seq = book.sequence();
 for (const auto& [price, qty] : std::vector<std::pair<I,I>>{
       {101, 40}, {0, 40}, {-5, 40}, {100, 0}, {100, -10},
       {100, 15}, {100, 110}, {500, 40}}) {
  bool rejected = false;
  try { (void)book.amend_order(1, price, qty); }
  catch (const std::invalid_argument&) { rejected = true; }
  require(rejected, "invalid amendment accepted");
  require(book.orders() == original && book.sequence() == seq, "invalid amendment mutated state");
 }
 bool rejected = false;
 try { book.submit_order({1, 100, 10, 7, Side::buy}); }
 catch (const std::invalid_argument&) { rejected = true; }
 require(rejected, "invalid amendment released historical ID");
 book.amend_order(1, 100, 20);
 auto result = book.submit_order({3, 100, 30, 9, Side::sell});
 require(result.fills.size() == 2 && result.fills[0].maker == 1 &&
         result.fills[1].maker == 2, "rejected amendments changed FIFO");
 Book increase({5, 10, SelfTradePolicy::allow});
 increase.submit_order({1, 100, 20, 1, Side::buy});
 increase.submit_order({2, 100, 20, 2, Side::buy});
 increase.amend_order(1, 100, 30);
 auto crossed = increase.submit_order({3, 100, 30, 3, Side::sell});
 require(crossed.fills.size() == 2 && crossed.fills[0].maker == 2 &&
         crossed.fills[1].maker == 1, "valid size increase retained priority");
}

struct Expected {
 std::vector<Order> remaining;
 std::vector<std::tuple<I,I,I>> fills; // maker, price, qty
 bool filled = false;
};
// Independent oracle: speculative matching on a sorted copy, then commit
// or discard the copy. It uses neither Book's maps nor its preflight helper.
Expected oracle(std::vector<Order> orders, const Order& incoming, SelfTradePolicy policy) {
 auto original = orders;
 std::stable_sort(orders.begin(), orders.end(), [&](const auto& a, const auto& b) {
  return incoming.side == Side::buy ? a.price < b.price : a.price > b.price;
 });
 auto demand = incoming.qty;
 std::vector<std::tuple<I,I,I>> fills;
 for (auto& resting : orders) {
  if (demand == 0) break;
  if (incoming.type == OrderType::limit &&
      (incoming.side == Side::buy ? resting.price > incoming.price : resting.price < incoming.price)) break;
  if (resting.participant == incoming.participant && policy != SelfTradePolicy::allow) {
   if (policy == SelfTradePolicy::cancel_aggressor) break;
   resting.qty = 0;
   continue;
  }
  auto qty = std::min(demand, resting.qty);
  demand -= qty;
  resting.qty -= qty;
  fills.emplace_back(resting.id, resting.price, qty);
 }
 if (demand != 0) return {original, {}, false};
 std::erase_if(orders, [](const Order& o) { return !o.qty; });
 std::sort(orders.begin(), orders.end(), [](const Order& a, const Order& b) { return a.id < b.id; });
 return {orders, fills, true};
}
void explicit_fok() {
 Book book({1, 1, SelfTradePolicy::cancel_aggressor});
 book.submit_order({1, 100, 3, 8, Side::sell});
 book.submit_order({2, 100, 1, 7, Side::sell});
 book.submit_order({3, 101, 20, 8, Side::sell});
 auto before = book.orders(); const auto seq = book.sequence();
 auto rejected = book.submit_order({4, 101, 5, 7, Side::buy, OrderType::limit, TimeInForce::fok});
 require(rejected.state == OrderState::cancelled && rejected.remaining == 5 &&
         rejected.fills.empty() && book.orders() == before && book.sequence() == seq + 1,
         "FOK reached own order after a partial fill");
 auto filled = book.submit_order({5, 101, 3, 7, Side::buy, OrderType::limit, TimeInForce::fok});
 require(filled.state == OrderState::filled && filled.fills.size() == 1 &&
         filled.fills[0].maker == 1, "FOK incorrectly blocked executable prefix");
 const auto huge = std::numeric_limits<I>::max();
 Book overflow({1, 1, SelfTradePolicy::allow}, {huge, huge});
 overflow.submit_order({1, 1, huge, 1, Side::sell});
 overflow.submit_order({2, 1, huge, 2, Side::sell});
 auto result = overflow.submit_order({3, 1, huge, 3, Side::buy, OrderType::limit, TimeInForce::fok});
 require(result.state == OrderState::filled && result.fills.size() == 1 &&
         result.fills[0].qty == huge && overflow.lookup(2)->qty == huge, "large liquidity overflow");
}
void randomized_fok() {
 std::mt19937 rng(0x97ab21);
 for (auto policy : {SelfTradePolicy::allow, SelfTradePolicy::cancel_aggressor, SelfTradePolicy::cancel_resting}) {
  for (auto side : {Side::buy, Side::sell}) {
   for (int trial = 0; trial < 1500; ++trial) {
    Book book({1, 1, policy});
    std::vector<Order> makers;
    const int count = int(rng() % 17);
    for (int i = 0; i < count; ++i) {
     Order o{I(i+1), I(95+rng()%11), I(1+rng()%10), I(1+rng()%4),
             side == Side::buy ? Side::sell : Side::buy};
     makers.push_back(o); book.submit_order(o);
    }
    Order incoming{100, I(95+rng()%11), I(1+rng()%35), I(1+rng()%4), side,
                   rng()%2 ? OrderType::limit : OrderType::market, TimeInForce::fok};
    const auto expected = oracle(makers, incoming, policy);
    auto before_sequence = book.sequence();
    auto result = book.submit_order(incoming);
    require(result.state == (expected.filled ? OrderState::filled : OrderState::cancelled), "oracle FOK state");
    require(result.remaining == (expected.filled ? 0 : incoming.qty), "oracle FOK remaining");
    require(book.orders() == expected.remaining, "oracle FOK final book");
    require(result.fills.size() == expected.fills.size(), "oracle FOK fill count");
    require(book.sequence() == before_sequence + 1 + result.fills.size(), "FOK sequence accounting");
    for (std::size_t i = 0; i < result.fills.size(); ++i) {
     const auto& f = result.fills[i];
     require(std::tuple{f.maker,f.price,f.qty} == expected.fills[i] &&
             f.taker == incoming.id && f.sequence == before_sequence + 2 + i, "oracle FOK fill mismatch");
    }
   }
  }
 }
}
}
int main() { amendments(); explicit_fok(); randomized_fok(); }
