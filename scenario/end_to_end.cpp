#include "binary_codec.hpp"
#include "fabric.hpp"
#include "opportunity.hpp"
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

 std::uint64_t packet_id = 1;
 for (const auto& input : inputs) {
  for (std::uint8_t side = 0; side < 2; ++side) {
   Message message{std::uint64_t(side + 1), input.venue * 100 + side,
    side ? input.ask : input.bid, side ? input.ask_size : input.bid_size,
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
 result.fabric = fabric.stats();
 result.simulation_end = simulator.now();

 PrioritizerConfig prioritizer;
 prioritizer.risk = {20, 100};
 prioritizer.weights = {2, 3, 1, 1, 1, 1};
 prioritizer.stale_after_ns = 2'000;
 prioritizer.opportunity_ttl_ns = 500;
 prioritizer.top_k = 4;
 market.set_position(7, 4);
 result.opportunities = Prioritizer(prioritizer).rank(market, simulator.now());
 return result;
}

void verify(const Result& result) {
 require(result.fabric.offered == 6 && result.fabric.delivered == 6 && result.fabric.dropped == 0,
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
}

void write_json(const Result& result) {
 std::cout << "{\n  \"schema_version\": 1,\n  \"scenario\": \"deterministic_cross_venue\",\n"
           << "  \"simulation_end_ns\": " << result.simulation_end << ",\n"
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
 std::cout << "\n  ]\n}\n";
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
