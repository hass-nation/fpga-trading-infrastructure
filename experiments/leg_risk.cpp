#include "execution.hpp"
#include "fabric.hpp"
#include "venue_router.hpp"
#include <array>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

namespace {
using trading::ExecutionOrder;
using trading::ExecutionSide;
using trading::Value;
struct CaseConfig { const char* name; Value sell_liquidity; bool reject_sell, hedge; };
struct CaseResult {
 CaseConfig config;
 network::FabricStats fabric;
 Value initial_position{}, position_after_legs{}, final_position{}, residual_quantity{};
 Value cash_flow{}, hedge_slippage{};
 std::uint64_t exposure_start_ns{}, observation_end_ns{}, exposure_duration_ns{};
 std::size_t acknowledgements{}, fills{};
};

void require(bool value, std::string_view message) {
 if (!value) throw std::runtime_error(std::string(message));
}

CaseResult run_case(CaseConfig config) {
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
 exchange::VenueRouter books;
 for (trading::VenueId venue = 1; venue <= 3; ++venue) { books.add_venue(venue); books.add_instrument({venue,7}); }
 books.submit({1,7},{901, 99, 20, 900, exchange::Side::buy});
 if (config.sell_liquidity > 0)
  books.submit({2,7},{902, 104, config.sell_liquidity, 900, exchange::Side::buy});
 books.submit({3,7},{903, 103, 10, 900, exchange::Side::sell});

 trading::ExecutionTracker tracker;
 constexpr Value initial_position = 4;
 tracker.set_position(7, initial_position);
 std::uint64_t packet_id = 1;
 Value cash_flow = 0;
 std::uint64_t exposure_start = 0;
 constexpr std::uint32_t strategy_host = 3;

 auto submit = [&](ExecutionOrder order, bool reject) {
  tracker.register_order(order);
  fabric.send({packet_id++, 10'000 + order.client_order_id, strategy_host, order.venue - 1, 48},
   [&, order, reject](const network::Packet&) {
    exchange::RoutedResult matched;
    bool accepted = !reject;
    if (accepted) {
     matched = books.submit({order.venue,order.instrument},{exchange::I(order.client_order_id), order.price,
      order.quantity, 42, order.side == ExecutionSide::buy ? exchange::Side::buy : exchange::Side::sell,
      exchange::OrderType::limit, exchange::TimeInForce::ioc});
     accepted=matched.accepted();
    }
    simulator.schedule_after(order.venue == 2 ? 200 : order.venue == 3 ? 50 : 100,
     [&, order, accepted, fills = matched.fills] {
      fabric.send({packet_id++, 20'000 + order.client_order_id, order.venue - 1, strategy_host, 32},
       [&, order, accepted](const network::Packet& packet) {
        tracker.acknowledge(order.client_order_id, accepted, packet.trace.back().time);
       });
      for (const auto& matched_fill : fills) {
       fabric.send({packet_id++, 20'000 + order.client_order_id, order.venue - 1, strategy_host, 48},
        [&, order, matched_fill](const network::Packet& packet) {
         const auto& fill = tracker.fill(order.client_order_id, matched_fill.price, matched_fill.qty,
                                         packet.trace.back().time);
         cash_flow += (fill.side == ExecutionSide::sell ? fill.price * fill.quantity
                                                        : -fill.price * fill.quantity);
         if (!exposure_start && fill.resulting_position != initial_position)
          exposure_start = fill.received_ns;
        });
      }
     });
   });
 };

 submit({1001, 3, 7, ExecutionSide::buy, 103, 10}, false);
 submit({1002, 2, 7, ExecutionSide::sell, 104, 10}, config.reject_sell);
 simulator.run();
 const auto after_legs = tracker.position(7);
 const auto residual = after_legs - initial_position;
 Value slippage = 0;
 if (config.hedge && residual != 0) {
  auto hedge = trading::residual_hedge(1003, 1, 7, initial_position, after_legs, 99);
  slippage = hedge.quantity * (104 - hedge.price);
  submit(hedge, false);
  simulator.run();
 }
 const auto end = simulator.now();
 return {config, fabric.stats(), initial_position, after_legs, tracker.position(7), residual,
         cash_flow, slippage, exposure_start, end, exposure_start ? end - exposure_start : 0,
         tracker.acknowledgements().size(), tracker.fills().size()};
}

std::array<CaseResult, 4> run() {
 return {run_case({"partial_cancel", 4, false, false}),
         run_case({"partial_hedge", 4, false, true}),
         run_case({"rejected_cancel", 0, true, false}),
         run_case({"rejected_hedge", 0, true, true})};
}

void verify(const std::array<CaseResult, 4>& results) {
 for (const auto& result : results) {
  require(result.fabric.dropped == 0, "unexpected network loss");
  require(result.exposure_duration_ns > 0, "missing leg exposure");
 }
 require(results[0].position_after_legs == 10 && results[0].final_position == 10,
         "partial cancel mismatch");
 require(results[1].position_after_legs == 10 && results[1].final_position == 4 &&
         results[1].hedge_slippage == 30, "partial hedge mismatch");
 require(results[2].position_after_legs == 14 && results[2].final_position == 14,
         "rejected cancel mismatch");
 require(results[3].position_after_legs == 14 && results[3].final_position == 4 &&
         results[3].hedge_slippage == 50, "rejected hedge mismatch");
 require(results[1].exposure_duration_ns > results[0].exposure_duration_ns &&
         results[3].exposure_duration_ns > results[2].exposure_duration_ns,
         "hedge latency was not measured");
}

void write_json(const std::array<CaseResult, 4>& results) {
 std::cout << "{\n  \"schema\": \"leg-risk-v1\",\n  \"cases\": [\n";
 for (std::size_t index = 0; index < results.size(); ++index) {
  const auto& result = results[index];
  if (index) std::cout << ",\n";
  std::cout << "    {\"name\": \"" << result.config.name << "\", \"sell_liquidity\": "
            << result.config.sell_liquidity << ", \"sell_rejected\": "
            << (result.config.reject_sell ? "true" : "false") << ", \"policy\": \""
            << (result.config.hedge ? "hedge" : "cancel_only") << "\", \"fabric\": {\"offered\": "
            << result.fabric.offered << ", \"delivered\": " << result.fabric.delivered
            << ", \"dropped\": " << result.fabric.dropped << "}, \"acknowledgements\": "
            << result.acknowledgements << ", \"fills\": " << result.fills
            << ", \"initial_position\": " << result.initial_position
            << ", \"position_after_legs\": " << result.position_after_legs
            << ", \"final_position\": " << result.final_position
            << ", \"residual_quantity\": " << result.residual_quantity
            << ", \"cash_flow\": " << result.cash_flow
            << ", \"hedge_slippage\": " << result.hedge_slippage
            << ", \"exposure_start_ns\": " << result.exposure_start_ns
            << ", \"observation_end_ns\": " << result.observation_end_ns
            << ", \"exposure_duration_ns\": " << result.exposure_duration_ns << "}";
 }
 std::cout << "\n  ]\n}\n";
}
}

int main(int argc, char** argv) {
 try {
  const auto results = run();
  if (argc == 2 && std::string_view(argv[1]) == "--verify") verify(results);
  else if (argc != 1) throw std::invalid_argument("usage: leg_risk [--verify]");
  write_json(results);
 } catch (const std::exception& error) {
  std::cerr << "leg_risk: " << error.what() << '\n';
  return 1;
 }
}
