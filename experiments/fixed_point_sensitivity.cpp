#include <algorithm>
#include <array>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Wide = __int128_t;

struct Candidate {
  std::uint32_t id{};
  std::int64_t gross{}, fees{}, quantity{}, position{}, age{}, latency{};
};

struct Weights {
  std::int64_t gross{3}, fees{5}, liquidity{7}, inventory{1}, age{2}, latency{3};
};

struct Ranked {
  std::uint32_t id{};
  Wide score{};
  bool saturated{};
};

struct Saturating {
  unsigned width{};
  bool saturated{};

  Wide minimum() const { return -(Wide{1} << (width - 1)); }
  Wide maximum() const { return (Wide{1} << (width - 1)) - 1; }
  Wide clamp(Wide value) {
    if (value > maximum()) { saturated = true; return maximum(); }
    if (value < minimum()) { saturated = true; return minimum(); }
    return value;
  }
  Wide add(Wide a, Wide b) { return clamp(a + b); }
  Wide sub(Wide a, Wide b) { return clamp(a - b); }
  Wide mul(Wide a, Wide b) { return clamp(a * b); }
};

Wide exact_score(const Candidate& c, const Weights& w) {
  const Wide absolute_position = c.position < 0 ? -Wide(c.position) : Wide(c.position);
  return Wide(c.gross) * w.gross - Wide(c.fees) * w.fees +
         Wide(c.quantity) * w.liquidity - absolute_position * c.quantity * w.inventory -
         Wide(c.age) * w.age - Wide(c.latency) * w.latency;
}

Ranked fixed_score(const Candidate& c, const Weights& w, unsigned width) {
  Saturating a{width};
  const auto gross = a.clamp(c.gross), fees = a.clamp(c.fees);
  const auto quantity = a.clamp(c.quantity), position = a.clamp(c.position);
  const auto age = a.clamp(c.age), latency = a.clamp(c.latency);
  const auto wg = a.clamp(w.gross), wf = a.clamp(w.fees), wq = a.clamp(w.liquidity);
  const auto wp = a.clamp(w.inventory), wa = a.clamp(w.age), wl = a.clamp(w.latency);
  Wide score = a.mul(gross, wg);
  score = a.sub(score, a.mul(fees, wf));
  score = a.add(score, a.mul(quantity, wq));
  const Wide absolute_position = position < 0 ? (position == a.minimum() ? a.maximum() : -position) : position;
  const Wide exposure = a.mul(absolute_position, quantity);
  score = a.sub(score, a.mul(exposure, wp));
  score = a.sub(score, a.mul(age, wa));
  score = a.sub(score, a.mul(latency, wl));
  return {c.id, score, a.saturated};
}

template <typename Scorer>
std::vector<Ranked> rank(const std::vector<Candidate>& candidates, Scorer scorer) {
  std::vector<Ranked> ranked;
  ranked.reserve(candidates.size());
  for (const auto& candidate : candidates) ranked.push_back(scorer(candidate));
  std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
    return a.score != b.score ? a.score > b.score : a.id < b.id;
  });
  return ranked;
}

struct Metrics {
  unsigned width{};
  std::uint64_t top1_agreements{}, top5_intersection{}, concordant_pairs{}, total_pairs{};
  std::uint64_t saturated_candidates{}, tied_pairs{};
};

std::vector<Candidate> make_batch(std::mt19937_64& rng, std::uint32_t batch, std::size_t count) {
  std::vector<Candidate> out;
  out.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    // Deliberately include close decisions and intermediates that stress 16/32-bit arithmetic.
    const auto centre = std::int64_t(1'200'000 + (batch % 11) * 3'700);
    out.push_back({batch * 1000 + i,
      centre + std::int64_t(rng() % 800'001) - 400'000,
      std::int64_t(rng() % 150'001), 1'000 + std::int64_t(rng() % 9'001),
      std::int64_t(rng() % 600'001) - 300'000,
      std::int64_t(rng() % 500'001), 5'000 + std::int64_t(rng() % 195'001)});
  }
  return out;
}

void compare_batch(Metrics& m, const std::vector<Ranked>& oracle, const std::vector<Ranked>& fixed) {
  if (oracle.front().id == fixed.front().id) ++m.top1_agreements;
  for (std::size_t i = 0; i < 5; ++i)
    for (std::size_t j = 0; j < 5; ++j) if (oracle[i].id == fixed[j].id) ++m.top5_intersection;
  std::vector<std::size_t> oracle_position(oracle.size()), fixed_position(fixed.size());
  const auto base = oracle.front().id - std::uint32_t(oracle.front().id % 1000);
  for (std::size_t i = 0; i < oracle.size(); ++i) oracle_position[oracle[i].id - base] = i;
  for (std::size_t i = 0; i < fixed.size(); ++i) fixed_position[fixed[i].id - base] = i;
  for (std::size_t a = 0; a < oracle.size(); ++a) for (std::size_t b = a + 1; b < oracle.size(); ++b) {
    ++m.total_pairs;
    const bool oracle_order = oracle_position[a] < oracle_position[b];
    const bool fixed_order = fixed_position[a] < fixed_position[b];
    if (oracle_order == fixed_order) ++m.concordant_pairs;
  }
  for (const auto& candidate : fixed) if (candidate.saturated) ++m.saturated_candidates;
  for (std::size_t i = 1; i < fixed.size(); ++i) if (fixed[i - 1].score == fixed[i].score) ++m.tied_pairs;
}

double ratio(std::uint64_t numerator, std::uint64_t denominator) {
  return denominator ? double(numerator) / double(denominator) : 0.0;
}
}

int main(int argc, char** argv) {
  const bool verify = argc == 2 && std::string(argv[1]) == "--verify";
  if (argc > 1 && !verify) throw std::invalid_argument("usage: fixed_point_sensitivity [--verify]");
  constexpr std::uint32_t seed = 0x51a7e123U;
  constexpr std::size_t batches = 256, candidates_per_batch = 32, top_k = 5;
  const Weights weights;
  std::mt19937_64 rng(seed);
  std::array<Metrics, 3> metrics{{{16}, {32}, {64}}};
  for (std::uint32_t batch = 0; batch < batches; ++batch) {
    const auto candidates = make_batch(rng, batch + 1, candidates_per_batch);
    const auto oracle = rank(candidates, [&](const Candidate& c) { return Ranked{c.id, exact_score(c, weights), false}; });
    for (auto& m : metrics) {
      const auto fixed = rank(candidates, [&](const Candidate& c) { return fixed_score(c, weights, m.width); });
      compare_batch(m, oracle, fixed);
    }
  }
  if (verify) {
    if (metrics[0].saturated_candidates == 0 || metrics[2].saturated_candidates != 0 ||
        metrics[2].top1_agreements != batches || metrics[2].concordant_pairs != metrics[2].total_pairs)
      throw std::runtime_error("fixed-point sensitivity invariants failed");
  }
  std::cout << std::fixed << std::setprecision(6)
            << "{\n  \"schema\": \"fixed-point-sensitivity-v1\",\n  \"seed\": " << seed
            << ",\n  \"batches\": " << batches << ",\n  \"candidates_per_batch\": " << candidates_per_batch
            << ",\n  \"top_k\": " << top_k
            << ",\n  \"oracle\": \"signed_128_bit_no_saturation\",\n  \"arithmetic\": \"integer_fixed_point_stage_saturation\",\n  \"configurations\": [\n";
  for (std::size_t i = 0; i < metrics.size(); ++i) {
    const auto& m = metrics[i];
    const auto candidates = batches * candidates_per_batch;
    std::cout << "    {\"width\": " << m.width
              << ", \"top1_agreement\": " << ratio(m.top1_agreements, batches)
              << ", \"mean_top5_overlap\": " << ratio(m.top5_intersection, batches * top_k)
              << ", \"pairwise_concordance\": " << ratio(m.concordant_pairs, m.total_pairs)
              << ", \"saturation_rate\": " << ratio(m.saturated_candidates, candidates)
              << ", \"adjacent_ties\": " << m.tied_pairs << "}"
              << (i + 1 == metrics.size() ? "\n" : ",\n");
  }
  std::cout << "  ]\n}\n";
}
