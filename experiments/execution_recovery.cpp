#include "reliable_execution.hpp"
#include "fabric.hpp"

#include <array>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

namespace {
using trading::ExecutionOrder;
using trading::ExecutionSide;
enum class Schedule { lost_then_recovered, duplicate_feedback, rejected_then_fallback, loss_exhausted };
struct CaseConfig { const char* name; Schedule schedule; };
struct CaseResult {
 CaseConfig config;
 network::FabricStats fabric;
 std::size_t requests{}, retries{}, venue_executions{}, rejected_orders{};
 std::size_t feedback_lost{}, duplicate_feedback{}, accepted_feedback{};
 trading::Value observed_position{}, actual_position{};
 bool recovered{}, exhausted{};
 std::uint64_t completion_ns{};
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
 for (trading::VenueId venue : {1u,2u}) {
  books.add_venue(venue); books.add_instrument({venue,7});
 }
 require(books.submit({1,7},{901,99,30,900,exchange::Side::buy}).accepted(),"seed rejected");
 require(books.submit({2,7},{902,98,30,900,exchange::Side::buy}).accepted(),"seed rejected");
 trading::IdempotentVenueSession venue_session(books);
 constexpr trading::Value target_position = 4;
 trading::Value actual_position = 14;
 trading::ExecutionTracker initial;
 initial.set_position(7, actual_position);
 char directory[]="/tmp/reliable-execution-XXXXXX";
 require(::mkdtemp(directory)!=nullptr,"temporary directory failed");
 struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);} } cleanup{directory};
 trading::DurableExecutionReceiver receiver(cleanup.path/"feedback.bin",initial);
 std::uint64_t packet_id = 1;
 std::size_t requests = 0, executions = 0, rejected = 0, lost = 0;
 constexpr std::uint32_t strategy_host = 3;

 auto register_order = [&](const ExecutionOrder& order) { receiver.register_order(order); };
 auto attempt = [&](const ExecutionOrder& order, bool reject, bool suppress, bool duplicate) {
  ++requests;
  fabric.send({packet_id++, 30'000 + order.client_order_id, strategy_host, order.venue - 1, 48},
   [&, order, reject, suppress, duplicate](const network::Packet&) {
    const auto outcome=venue_session.submit(order,reject);
    if(!outcome.replayed) {
     if(!outcome.response.accepted) ++rejected;
     bool filled=false;
     for(const auto& notice:outcome.response.notices) if(notice.kind==trading::FeedbackKind::fill) {
      actual_position += order.side==ExecutionSide::buy?notice.quantity:-notice.quantity;
      filled=true;
     }
     if(filled) ++executions;
    }
    simulator.schedule_after(100, [&, order, notices=outcome.response.notices, suppress, duplicate] {
     const auto copies = duplicate ? 2 : 1;
     for (int copy = 0; copy < copies; ++copy) {
      for(const auto& notice:notices) {
       const auto size=notice.kind==trading::FeedbackKind::acknowledgement?32u:48u;
       fabric.send({packet_id++,40'000+order.client_order_id,order.venue-1,strategy_host,size},
        [&,notice,suppress](const network::Packet& packet) {
         if(suppress) { ++lost; return; }
         receiver.receive(notice,packet.trace.back().time);
        });
      }
     }
    });
   });
  simulator.run();
 };

 auto primary = trading::residual_hedge(2001, 1, 7, target_position, receiver.tracker().position(7), 99);
 register_order(primary);
 bool exhausted = false;
 if (config.schedule == Schedule::lost_then_recovered) {
  attempt(primary, false, true, false);
  attempt(primary, false, false, false);
 } else if (config.schedule == Schedule::duplicate_feedback) {
  attempt(primary, false, false, true);
 } else if (config.schedule == Schedule::rejected_then_fallback) {
  attempt(primary, true, false, false);
  auto fallback = trading::residual_hedge(2002, 2, 7, target_position, receiver.tracker().position(7), 98);
  register_order(fallback);
  attempt(fallback, false, false, false);
 } else {
  constexpr std::size_t max_attempts = 3;
  for (std::size_t attempt_index = 0; attempt_index < max_attempts; ++attempt_index)
   attempt(primary, false, true, false);
  exhausted = receiver.tracker().position(7) != target_position;
 }
 const auto recovered = receiver.tracker().position(7) == target_position;
 return {config, fabric.stats(), requests, requests ? requests - 1 : 0, executions, rejected,
         lost, receiver.duplicates(), receiver.accepted(), receiver.tracker().position(7), actual_position,
         recovered, exhausted, simulator.now()};
}

std::array<CaseResult, 4> run() {
 return {run_case({"lost_then_recovered", Schedule::lost_then_recovered}),
         run_case({"duplicate_feedback", Schedule::duplicate_feedback}),
         run_case({"rejected_then_fallback", Schedule::rejected_then_fallback}),
         run_case({"loss_exhausted", Schedule::loss_exhausted})};
}

void verify(const std::array<CaseResult, 4>& results) {
 for (const auto& result : results) require(result.fabric.dropped == 0, "unexpected fabric loss");
 require(results[0].requests == 2 && results[0].venue_executions == 1 && results[0].recovered,
         "lost feedback recovery mismatch");
 require(results[1].requests == 1 && results[1].duplicate_feedback == 2 && results[1].recovered,
         "duplicate suppression mismatch");
 require(results[2].requests == 2 && results[2].rejected_orders == 1 && results[2].recovered,
         "fallback mismatch");
 require(results[3].requests == 3 && results[3].venue_executions == 1 && results[3].exhausted &&
         results[3].observed_position == 14 && results[3].actual_position == 4,
         "exhaustion uncertainty mismatch");
}

void write_json(const std::array<CaseResult, 4>& results) {
 std::cout << "{\n  \"schema\": \"execution-recovery-v1\",\n  \"max_attempts\": 3,\n  \"cases\": [\n";
 for (std::size_t index = 0; index < results.size(); ++index) {
  const auto& result = results[index];
  if (index) std::cout << ",\n";
  std::cout << "    {\"name\": \"" << result.config.name << "\", \"fabric\": {\"offered\": "
            << result.fabric.offered << ", \"delivered\": " << result.fabric.delivered
            << ", \"dropped\": " << result.fabric.dropped << "}, \"requests\": " << result.requests
            << ", \"retries\": " << result.retries << ", \"venue_executions\": "
            << result.venue_executions << ", \"rejected_orders\": " << result.rejected_orders
            << ", \"feedback_lost\": " << result.feedback_lost << ", \"duplicate_feedback\": "
            << result.duplicate_feedback << ", \"accepted_feedback\": " << result.accepted_feedback
            << ", \"observed_position\": " << result.observed_position << ", \"actual_position\": "
            << result.actual_position << ", \"recovered\": " << (result.recovered ? "true" : "false")
            << ", \"exhausted\": " << (result.exhausted ? "true" : "false")
            << ", \"completion_ns\": " << result.completion_ns << "}";
 }
 std::cout << "\n  ]\n}\n";
}
}

int main(int argc, char** argv) {
 try {
  const auto results = run();
  if (argc == 2 && std::string_view(argv[1]) == "--verify") verify(results);
  else if (argc != 1) throw std::invalid_argument("usage: execution_recovery [--verify]");
  write_json(results);
 } catch (const std::exception& error) {
  std::cerr << "execution_recovery: " << error.what() << '\n';
  return 1;
 }
}
