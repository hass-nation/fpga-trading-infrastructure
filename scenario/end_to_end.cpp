#include "binary_codec.hpp"
#include "execution.hpp"
#include "fabric.hpp"
#include "opportunity.hpp"
#include "venue_router.hpp"
#include <array>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

namespace {
using market_data::Message;

struct FeedState {
 market_data::SequenceTracker sequence;
 trading::Value bid_price{}, bid_quantity{}, ask_price{}, ask_quantity{};
 trading::Timestamp source_time{};
 std::uint64_t arrival_time{};
 std::uint64_t quote_sequence{};
 bool bid{}, ask{}, valid{};
};

struct Result {
 network::FabricStats fabric;
 std::uint64_t simulation_end{};
 std::uint64_t decoded{}, rejected{};
 std::map<trading::VenueId, FeedState> feeds;
 std::vector<trading::Opportunity> opportunities;
 std::vector<trading::ExecutionAcknowledgement> acknowledgements;
 std::vector<trading::ExecutionFill> fills;
 trading::Value initial_position{}, final_position{};
 std::uint64_t decision_time{};
};

void require(bool condition, std::string_view message) {
 if (!condition) throw std::runtime_error(std::string(message));
}

Result run_scenario() {
 using namespace trading;
 network::Simulator simulator;
 network::FabricConfig fabric_config;
 fabric_config.leaves = 2;
 fabric_config.spines = 2;
 fabric_config.hosts_per_leaf = 2;
 fabric_config.link_bits_per_second = 1'000'000'000;
 fabric_config.propagation_delay = 50;
 fabric_config.switch_processing_delay = 10;
 fabric_config.buffer_bytes = 4096;
 network::LeafSpineFabric fabric(simulator, fabric_config);

 MarketState market;
 market.add_venue({1, 0, 100});
 market.add_venue({2, 0, 200});
 market.add_venue({3, 0, 50});
 Result result;

 struct QuoteInput { VenueId venue; Timestamp time; Value bid, bid_size, ask, ask_size; };
 constexpr std::array inputs{
  QuoteInput{1, 0, 99, 20, 101, 15},
  QuoteInput{2, 100, 104, 10, 106, 20},
  QuoteInput{3, 200, 102, 30, 103, 30},
 };

 // Generate the wire feed from the same books which later execute orders.
 exchange::VenueRouter venue_books;
 std::uint64_t packet_id = 1;
 for (const auto& input : inputs) {
  const exchange::Route route{input.venue, 7};
  venue_books.add_venue(input.venue);
  venue_books.add_instrument(route);
  require(venue_books.submit(route, {9000 + exchange::I(input.venue) * 2, input.bid,
   input.bid_size, 900, exchange::Side::buy}).accepted(), "seed bid rejected");
  require(venue_books.submit(route, {9001 + exchange::I(input.venue) * 2, input.ask,
   input.ask_size, 900, exchange::Side::sell}).accepted(), "seed ask rejected");
  const auto quote = venue_books.quote(route);
  require(quote && quote->bid && quote->ask, "missing exchange quote");
  for (std::uint8_t side = 0; side < 2; ++side) {
   const auto& level = side ? *quote->ask : *quote->bid;
   Message message{std::uint64_t(side + 1), input.venue * 100 + side,
    level.price, level.quantity,
    7, market_data::MessageType::add, side};
   const auto wire = market_data::encode(message);
   const auto id = packet_id++;
   simulator.schedule_at(input.time, [&, input, wire, id] {
    network::Packet packet{id, input.venue, input.venue - 1, 3, wire.size()};
    fabric.send(packet, [&, input, wire](const network::Packet& delivered) {
     auto decoded = market_data::decode(wire);
     auto& feed = result.feeds[input.venue];
     if (!feed.sequence.accept(decoded.sequence)) {
      ++result.rejected;
      feed.valid = false;
      return;
     }
     ++result.decoded;
     feed.source_time = input.time;
     feed.arrival_time = delivered.trace.back().time;
     if (decoded.side == 0) {
      feed.bid_price = decoded.price;
      feed.bid_quantity = decoded.quantity;
      feed.bid = true;
     } else {
      feed.ask_price = decoded.price;
      feed.ask_quantity = decoded.quantity;
      feed.ask = true;
     }
     if (feed.bid && feed.ask) {
      ++feed.quote_sequence;
      feed.valid = market.update({input.venue, decoded.instrument,
       feed.bid_price, feed.bid_quantity, feed.ask_price, feed.ask_quantity,
       feed.quote_sequence, feed.source_time});
     }
    });
   });
  }
 }
 simulator.run();
 result.decision_time = simulator.now();

 PrioritizerConfig prioritizer;
 prioritizer.risk = {20, 100};
 prioritizer.weights = {2, 3, 1, 1, 1, 1};
 prioritizer.stale_after_ns = 2'000;
 prioritizer.opportunity_ttl_ns = 500;
 prioritizer.top_k = 4;
 market.set_position(7, 4);
 result.initial_position = market.position(7);
 result.opportunities = Prioritizer(prioritizer).rank(market, simulator.now());
 require(!result.opportunities.empty(), "no opportunity to execute");

 ExecutionTracker tracker;
 tracker.set_position(7, result.initial_position);
 const auto& selected = result.opportunities.front();
 const std::array orders{
  ExecutionOrder{1001, selected.buy_venue, selected.instrument, ExecutionSide::buy,
                 selected.buy_price, selected.quantity},
  ExecutionOrder{1002, selected.sell_venue, selected.instrument, ExecutionSide::sell,
                 selected.sell_price, selected.quantity},
 };
 for (const auto& order : orders) tracker.register_order(order);

 constexpr std::uint32_t strategy_host = 3;
 for (const auto& order : orders) {
  network::Packet request{packet_id++, 10'000 + order.client_order_id, strategy_host, order.venue - 1, 48};
  fabric.send(request, [&, order](const network::Packet&) {
   exchange::Order exchange_order{exchange::I(order.client_order_id), order.price, order.quantity, 42,
    order.side == ExecutionSide::buy ? exchange::Side::buy : exchange::Side::sell,
    exchange::OrderType::limit, exchange::TimeInForce::ioc};
   auto match = venue_books.submit({order.venue, order.instrument}, exchange_order);
   const bool accepted = match.accepted();
   const auto processing_delay = market.venue(order.venue).execution_latency_ns;
   simulator.schedule_after(processing_delay, [&, order, accepted, fills = match.fills] {
    network::Packet acknowledgement{packet_id++, 20'000 + order.client_order_id,
     order.venue - 1, strategy_host, 32};
    fabric.send(acknowledgement, [&, order, accepted](const network::Packet& delivered) {
     tracker.acknowledge(order.client_order_id, accepted, delivered.trace.back().time);
    });
    for (const auto& matched : fills) {
     network::Packet fill_packet{packet_id++, 20'000 + order.client_order_id,
      order.venue - 1, strategy_host, 48};
     fabric.send(fill_packet, [&, order, matched](const network::Packet& delivered) {
      const auto& fill = tracker.fill(order.client_order_id, matched.price, matched.qty,
                                      delivered.trace.back().time);
      market.set_position(fill.instrument, fill.resulting_position);
     });
    }
   });
  });
 }
 simulator.run();
 // The actual exchange books must reflect fills, not just position feedback.
 const auto sell_book = venue_books.quote({2, 7});
 const auto buy_book = venue_books.quote({3, 7});
 const auto untouched = venue_books.quote({1, 7});
 require(sell_book && !sell_book->bid && sell_book->ask == exchange::PriceLevel{106,20},
         "sell venue book did not consume bid");
 require(buy_book && buy_book->ask == exchange::PriceLevel{103,20},
         "buy venue book did not decrement ask");
 require(untouched && untouched->bid == exchange::PriceLevel{99,20} &&
         untouched->ask == exchange::PriceLevel{101,15}, "unrelated venue changed");
 result.fabric = fabric.stats();
 result.simulation_end = simulator.now();
 result.acknowledgements = tracker.acknowledgements();
 result.fills = tracker.fills();
 result.final_position = market.position(7);
 return result;
}

void verify(const Result& result) {
 require(result.fabric.offered == 12 && result.fabric.delivered == 12 && result.fabric.dropped == 0,
  "unexpected fabric counters");
 require(result.decoded == 6 && result.rejected == 0 && result.feeds.size() == 3,
  "unexpected feed counters");
 for (const auto& [venue, feed] : result.feeds) {
  (void)venue;
  require(feed.valid && feed.sequence.expected() == 3 && feed.arrival_time > feed.source_time,
   "invalid reconstructed feed");
 }
 require(result.opportunities.size() == 3, "unexpected opportunity count");
 require(result.opportunities.front().buy_venue == 3 && result.opportunities.front().sell_venue == 2,
  "unexpected top opportunity");
 require(result.acknowledgements.size() == 2 && result.fills.size() == 2,
  "unexpected execution feedback");
 require(result.acknowledgements[0].accepted && result.acknowledgements[1].accepted,
  "execution rejected");
 require(result.fills[0].quantity == 10 && result.fills[1].quantity == 10,
  "unexpected fill quantity");
 require(result.initial_position == 4 && result.final_position == 4,
  "position feedback did not reconcile");
 require(result.fills[0].resulting_position != result.initial_position,
  "fill did not update position");
}

void write_json(const Result& result) {
 std::cout << "{\n  \"schema_version\": 2,\n  \"scenario\": \"deterministic_cross_venue_execution\",\n"
           << "  \"simulation_end_ns\": " << result.simulation_end << ",\n"
           << "  \"decision_time_ns\": " << result.decision_time << ",\n"
           << "  \"fabric\": {\"offered\": " << result.fabric.offered
           << ", \"delivered\": " << result.fabric.delivered
           << ", \"dropped\": " << result.fabric.dropped << "},\n"
           << "  \"market_data\": {\"decoded\": " << result.decoded
           << ", \"rejected\": " << result.rejected << "},\n  \"books\": [\n";
 bool first = true;
 for (const auto& [venue, feed] : result.feeds) {
  if (!first) std::cout << ",\n";
  first = false;
  std::cout << "    {\"venue\": " << venue << ", \"instrument\": 7, \"bid\": " << feed.bid_price
            << ", \"bid_quantity\": " << feed.bid_quantity << ", \"ask\": " << feed.ask_price
            << ", \"ask_quantity\": " << feed.ask_quantity << ", \"source_time_ns\": " << feed.source_time
            << ", \"arrival_time_ns\": " << feed.arrival_time << ", \"valid\": "
            << (feed.valid ? "true" : "false") << "}";
 }
 std::cout << "\n  ],\n  \"opportunities\": [\n";
 first = true;
 for (const auto& opportunity : result.opportunities) {
  if (!first) std::cout << ",\n";
  first = false;
  std::cout << "    {\"instrument\": " << opportunity.instrument
            << ", \"buy_venue\": " << opportunity.buy_venue
            << ", \"sell_venue\": " << opportunity.sell_venue
            << ", \"quantity\": " << opportunity.quantity
            << ", \"gross_profit\": " << opportunity.gross_profit
            << ", \"fees\": " << opportunity.fees
            << ", \"net_profit\": " << opportunity.net_profit
            << ", \"score\": " << opportunity.score
            << ", \"estimated_completion_ns\": " << opportunity.estimated_completion_ns
            << ", \"expires_ns\": " << opportunity.expires_ns
            << ", \"saturated\": " << (opportunity.saturated ? "true" : "false") << "}";
 }
 std::cout << "\n  ],\n  \"execution\": {\n    \"initial_position\": " << result.initial_position
           << ", \"final_position\": " << result.final_position << ",\n    \"acknowledgements\": [\n";
 first = true;
 for (const auto& acknowledgement : result.acknowledgements) {
  if (!first) std::cout << ",\n";
  first = false;
  std::cout << "      {\"client_order_id\": " << acknowledgement.client_order_id
            << ", \"venue\": " << acknowledgement.venue
            << ", \"accepted\": " << (acknowledgement.accepted ? "true" : "false")
            << ", \"received_ns\": " << acknowledgement.received_ns << "}";
 }
 std::cout << "\n    ],\n    \"fills\": [\n";
 first = true;
 for (const auto& fill : result.fills) {
  if (!first) std::cout << ",\n";
  first = false;
  std::cout << "      {\"client_order_id\": " << fill.client_order_id
            << ", \"venue\": " << fill.venue << ", \"instrument\": " << fill.instrument
            << ", \"side\": \"" << (fill.side == trading::ExecutionSide::buy ? "buy" : "sell")
            << "\", \"price\": " << fill.price << ", \"quantity\": " << fill.quantity
            << ", \"resulting_position\": " << fill.resulting_position
            << ", \"received_ns\": " << fill.received_ns << "}";
 }
 std::cout << "\n    ]\n  }\n}\n";
}
}

int main(int argc, char** argv) {
 try {
  const auto result = run_scenario();
  if (argc == 2 && std::string_view(argv[1]) == "--verify") verify(result);
  else if (argc != 1) throw std::invalid_argument("usage: end_to_end_scenario [--verify]");
  write_json(result);
 } catch (const std::exception& error) {
  std::cerr << "end_to_end_scenario: " << error.what() << '\n';
  return 1;
 }
}
