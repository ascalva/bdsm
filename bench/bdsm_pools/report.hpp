#pragma once
// -- Bench / Report: a live measurement's values, by configuration, quantity and round ---------------------
// OBJECT:    Report, which keeps every round's value of every quantity of every configuration, writes all of
//            them to a CSV file after each configuration, and prints them as medians with their range; and
//            what the measuring programs' command lines share: the blocks of a time, the workers a machine
//            can run, a list of numbers.
// INVARIANT: no value is dropped or averaged before it is written; each carries its round and the 1-minute
//            load at its configuration's start; a run that stops half way leaves what it had in the file.
// ENFORCED:  test: ctest's smoke runs of the programs; review: the numbers are report-only.
// SEE:       bdsm_pools_live.cpp and live_host.hpp; ADR-0003 7.5 (what a number of record carries:
//            interleaved rounds, the load, minimum and median).

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdlib.h>  // getloadavg
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "live_host.hpp"

namespace bdsmbench {

/// The machine's 1-minute load now; -1 if the system does not say.
inline double load_now() {
  double load[1] = {-1.0};
  return getloadavg(load, 1) == 1 ? load[0] : -1.0;
}

/// Per configuration and quantity, one value per round; printed as median, least and largest.
class Report {
 public:
  /// Its values go to the file `csv` as they come; null: to none.
  explicit Report(const char* csv = nullptr) : csv_(csv != nullptr ? csv : "") {}
  /// A round begins.
  void begin_round() { ++round_; }
  /// A configuration begins: the load now goes with its values.
  void begin() { load_ = load_now(); }
  /// The load at the last begin().
  [[nodiscard]] double load() const { return load_; }
  /// This round's value of `quantity` for `config`.
  void add(const std::string& config, const std::string& quantity, double value) {
    if (rows_.find(config) == rows_.end()) configs_.push_back(config);
    if (std::find(quantities_.begin(), quantities_.end(), quantity) == quantities_.end())
      quantities_.push_back(quantity);
    rows_[config][quantity].push_back(Value{round_, load_, value});
  }
  /// One table per quantity. The range is that of the rounds' values, in percent of their median; "-" for a
  /// single round, and for a median of zero.
  void print() const {
    for (const std::string& q : quantities_) {
      std::printf("\n%-44s %10s %10s %10s %8s %6s  %s\n", q.c_str(), "median", "least", "largest", "range",
                  "rounds", "load");
      for (const std::string& c : configs_) {
        const auto row = rows_.at(c).find(q);
        if (row == rows_.at(c).end()) continue;
        std::vector<double> v;
        double calm = row->second.front().load;
        double busy = calm;
        for (const Value& one : row->second) {
          v.push_back(one.value);
          calm = std::min(calm, one.load);
          busy = std::max(busy, one.load);
        }
        std::sort(v.begin(), v.end());
        const double mid = 0.5 * (v[(v.size() - 1) / 2] + v[v.size() / 2]);
        std::printf("  %-42s %10.2f %10.2f %10.2f", c.c_str(), mid, v.front(), v.back());
        if (v.size() > 1 && mid != 0.0) {
          std::printf(" %7.1f%%", 100.0 * (v.back() - v.front()) / mid);
        } else {
          std::printf(" %8s", "-");
        }
        std::printf(" %6zu  %.1f-%.1f\n", v.size(), calm, busy);
      }
    }
  }
  /// Every value so far, a line each: configuration, quantity, round, load, value. After each configuration,
  /// so that a run which ends early leaves them; the file is replaced whole. False if it cannot be written.
  bool save() const {
    if (csv_.empty()) return true;
    const std::string next = csv_ + ".new";
    std::FILE* const f = std::fopen(next.c_str(), "w");
    if (f == nullptr) return false;
    std::fprintf(f, "configuration,quantity,round,load,value\n");
    for (const std::string& c : configs_) {
      for (const std::string& q : quantities_) {
        const auto row = rows_.at(c).find(q);
        if (row == rows_.at(c).end()) continue;
        for (const Value& v : row->second) {
          std::fprintf(f, "\"%s\",\"%s\",%d,%.2f,%.4f\n", c.c_str(), q.c_str(), v.round, v.load, v.value);
        }
      }
    }
    return std::fclose(f) == 0 && std::rename(next.c_str(), csv_.c_str()) == 0;
  }

 private:
  /// One round's value.
  struct Value {
    int round;     ///< which
    double load;   ///< the 1-minute load as its configuration began
    double value;  ///< it
  };
  std::string csv_;                                                        ///< the file; empty: none
  int round_ = 0;                                                          ///< the running round, from 1
  double load_ = -1.0;                                                     ///< load()
  std::vector<std::string> configs_;                                       ///< in the order first added
  std::vector<std::string> quantities_;                                    ///< likewise
  std::map<std::string, std::map<std::string, std::vector<Value>>> rows_;  ///< the values
};

/// The blocks of `seconds` at this length.
inline std::uint64_t blocks_in(double seconds, int samples) {
  return std::max<std::uint64_t>(1, static_cast<std::uint64_t>(seconds * kRateHz / samples));
}

/// Whether `workers` may run here beside the host's thread: this machine has a core for each of them, and
/// they are not more than a program of ours may have in real time (run_guard.hpp).
inline bool fits(int workers) {
  return workers + 1 <=
         std::min(static_cast<int>(std::thread::hardware_concurrency()), bdsmtest::kMostRealtimeThreads);
}

/// Whole numbers of 0 .. 8192 from a comma-separated list; empty for a bad one.
inline std::vector<int> numbers(const char* text) {
  std::vector<int> out;
  const std::string list(text);
  for (std::size_t from = 0; from <= list.size();) {
    const std::size_t comma = std::min(list.find(',', from), list.size());
    const std::string one = list.substr(from, comma - from);
    if (one.empty() || one.size() > 4 || one.find_first_not_of("0123456789") != std::string::npos) return {};
    out.push_back(std::atoi(one.c_str()));
    from = comma + 1;
  }
  return out;
}

}  // namespace bdsmbench
