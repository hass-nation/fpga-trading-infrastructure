#include "execution.hpp"
#include "execution_session.hpp"
#include <stdexcept>
using namespace trading;
void check(bool value) { if (!value) throw std::runtime_error("test failed"); }
int main() {
 ExecutionTracker tracker;
 tracker.set_position(7, 4);
 tracker.register_order({11, 3, 7, ExecutionSide::buy, 103, 10});
 tracker.acknowledge(11, true, 100);
 check(tracker.fill(11, 103, 4, 120).resulting_position == 8);
 check(tracker.fill(11, 103, 6, 130).resulting_position == 14 && tracker.remaining(11) == 0);
 tracker.register_order({12, 2, 7, ExecutionSide::sell, 104, 10});
 tracker.acknowledge(12, true, 140);
 check(tracker.fill(12, 104, 10, 150).resulting_position == 4);
 check(tracker.acknowledgements().size() == 2 && tracker.fills().size() == 3);
 const auto hedge = residual_hedge(13, 1, 7, 4, 10, 99);
 check(hedge.side == ExecutionSide::sell && hedge.quantity == 6);
 check(residual_hedge(14, 1, 7, 4, 4, 99).quantity == 0);
 FeedbackDeduplicator deduplicator;
 check(deduplicator.accept(101) && !deduplicator.accept(101));
 check(deduplicator.accepted() == 1 && deduplicator.duplicates() == 1);
 const std::vector<SequencedFeedback> records{{1, 201, FeedbackKind::acknowledgement, 12, true, 0, 0, 200}};
 const auto bytes = encode_feedback_journal(records);
 check(decode_feedback_journal(bytes) == records);
 bool bad = false;
 try { tracker.fill(12, 104, 1, 160); } catch (const std::logic_error&) { bad = true; }
 check(bad);
}
