// -- Benchmarks / FDN: the network of delay lines that stands for the soundboard above 1.5 kHz --------------
// OBJECT:    what one FdnTail (fdn_tail.hpp) costs on one thread: per sample, with its two microphone
//            outputs, for 16 and 32 delay lines, with and without the loss filters, at 48 and 96 kHz
//            (BM_FdnTail); and its design, which is computed before any sound (BM_FdnConfigure).
// INVARIANT: the network's drive is shaped as the bridge shapes it: noise through HighBandDrive, the one
//            high-pass on that path. The lines are full of signal before the timing starts. Every iteration
//            plays the same 128 samples of drive, made ahead of the timing, so the time is the network's
//            alone.
// ENFORCED:  structural (the drive is made once, above the timed loop; the 8192 samples that run untimed are
//            more than the longest line holds). That the network is right is test_fdn_tail.cpp's.
// SEE:       fdn_tail.hpp (the network: its model, its loop, its design); fdn_drive.hpp (the high-pass);
//            bench_core.cpp (BM_HighBandDrive, the high-pass alone; BM_BridgeKey, a whole key with this
//            network); ADR-0002 5.7 (its size and its parameters); ADR-0004 8 (the full modal board, which
//            has no such network; amended 2026-12-22: the simplified board keeps this one, for live playing).
//
// What is timed. Above about 1.5 kHz a soundboard's modes lie so close together that the board answers like a
// room: with a diffuse field, known by its density of modes and its decay. FdnTail stands for that field with
// a feedback delay network: 16 or 32 delay lines, whose outputs are damped, mixed with one another and fed
// back into the lines with the drive added. Each sample costs, per line, one read and one write in the line's
// store, its loss filter (a gain and K first-order sections), and its share of the mixing (a fast Hadamard
// transform) and of the two microphone sums. A line's length takes memory, not work: a sample touches one
// value of the line, however long it is.
//
//   entry, arguments fs / lossless / lines  one iteration  the network
//   BM_FdnTail<T>/48000/0/16                128 samples    16 lines, 6,326 samples long in all; K = 5
//   BM_FdnTail<T>/48000/1/16                128 samples    the same lines without loss filters; K = 0
//   BM_FdnTail<T>/96000/0/16                128 samples    16 lines at 96 kHz, 12,654 samples; K = 8
//   BM_FdnTail<T>/48000/0/32                128 samples    32 lines, as the piano's: 2,932 samples; K = 3
//   BM_FdnTail<T>/48000/1/32                128 samples    the same lines without loss filters; K = 0
//   BM_FdnTail<T>/96000/0/32                128 samples    32 lines at 96 kHz, 5,866 samples; K = 3
//   BM_FdnConfigure/48000 and /96000        one design     the 16 lines, designed for that rate
//
// fs is the sample rate [Hz]. lossless = 1 leaves out the loss filters' sections, so an entry less its
// lossless twin is what they cost. lines = 16 is FdnTail's default, sized for the soundboard of ADR-0002's
// draft; 32 is the network of the piano's bridge, with a line for each of its 32 high-band elements, the
// parts of the bridge that absorb what the missing modes would. (The density of modes is rounded here, so the
// lines hold 2 samples fewer than the piano's own, 2,934 at 48 kHz.) The design chooses the lengths and K;
// those above are for the board's data of 2026-12-23. T is the audio path's number type, bdsm::sample_t:
// double, or float in a build with BDSM_FLOAT=1.
//
//   counter           what it says
//   items_per_second  samples per second, a sample being one value for every line
//   core_share_48k    at fs = 48000: the share of one core the network needs there, its CPU time over the
//                     time the samples last
//   core_share_96k    the same at fs = 96000, for a stream at 96 kHz
//   sections          K, the sections of each line's loss filter: the fewest that keep its loss within the
//                     design's tolerance (5%, FdnTailParams::fit_tolerance)
//   total_delay       the lengths of all lines together [samples]

#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/fdn_drive.hpp"
#include "bdsm/config.hpp"
#include "bdsm/resonators/fdn_tail.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

namespace {

constexpr int kBlock = 128;  ///< samples per iteration

/// The share of one core that a stream at rate_hz [Hz] needs: the CPU time of an iteration over the time that
/// its samples_per_iteration samples last. (Google Benchmark divides the samples' time by the CPU time, and
/// kInvert turns the quotient over.)
benchmark::Counter core_share(const benchmark::State& state, double samples_per_iteration, double rate_hz) {
  return benchmark::Counter(static_cast<double>(state.iterations()) * samples_per_iteration / rate_hz,
                            benchmark::Counter::kIsRate | benchmark::Counter::kInvert);
}

/// 128 samples of drive for `lines` lines, shaped as the bridge shapes it, sample by sample (every line of
/// sample 0 first). A line's drive is u = sqrt(R) vbar [sqrt(W)], R the resistance [kg/s] of its high-band
/// element and vbar the element's velocity [m/s], averaged over the sample, so u^2 is the power the element
/// absorbs. Here R = 377 kg/s on every line, the vertical elements' value on ADR-0002's draft board, and vbar
/// is noise between -1 and 1 mm/s, different on each line. HighBandDrive then takes away what lies below 1.5
/// kHz, the band that the board's own modes carry. Not timed.
template <class T>
std::vector<T> drive_block(double fs, int lines) {
  bdsm::HeapArena arena(bdsm::HighBandDrive<T>::required_bytes(lines));
  bdsm::HighBandDrive<T> hp;
  (void)hp.init(arena, lines, 1500.0, fs);
  std::vector<T> d(static_cast<std::size_t>(kBlock) * static_cast<std::size_t>(lines));
  std::uint64_t s = 1;
  for (int n = 0; n < kBlock; ++n) {
    double u[bdsm::fdn::kMaxLines];
    for (int i = 0; i < lines; ++i) {
      // A linear congruential generator, so every run plays the same noise. The top 53 bits of s make a
      // number in [-1, 1).
      s = s * 6364136223846793005ULL + 1442695040888963407ULL;
      u[i] = static_cast<double>(
          static_cast<T>(std::sqrt(377.0) * 1e-3 * (static_cast<double>(s >> 11) * 0x1.0p-52 - 1.0)));
    }
    bdsm::FrameDriveSink<T> sink{d.data() + static_cast<std::ptrdiff_t>(n) * lines, lines};
    hp.push(std::span<const double>(u, static_cast<std::size_t>(lines)), sink);
  }
  return d;
}

// -- Per sample ---------------------------------------------------------------------------------------------

/// 128 samples of the network: process() with a drive on every line and both microphone outputs, without the
/// energy audit. range(0) = fs [Hz], range(1) = lossless, range(2) = lines. Not timed: the design, the drive
/// and its high-pass, and the first 8192 samples, which fill the lines. A lossless network never rings down,
/// but the work is the same at every level.
template <class T>
void BM_FdnTail(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const auto fs = static_cast<double>(state.range(0));
  bdsm::FdnTailParams p;
  p.lossless = state.range(1) != 0;
  p.lines = static_cast<int>(state.range(2));
  if (p.lines ==
      32) {  // the bridge's network: the stand-in's n, BridgeKey's spread (bridge_key_fdn_defaults)
    // The density of modes n [1/Hz] sets the lines' lengths, which sum to n fs. The spread says how far a
    // line may lie from the mean length: half of it either way, and more where no set of different primes
    // fits into that. The 2,933 samples at 48 kHz need 0.73 of it.
    p.board.modal_density_per_hz = 0.0611;
    p.length_spread = 0.5;
    p.max_length_spread = bdsm::fdn::kMaxLengthSpread;
  }
  const int cap = bdsm::FdnTail<T>::capacity_for(p.board.modal_density_per_hz, fs);
  bdsm::HeapArena arena(bdsm::FdnTail<T>::required_bytes(cap));
  auto fdn = std::make_unique<bdsm::FdnTail<T>>();
  if (fdn->init(arena, cap, fs) != bdsm::Status::ok || fdn->configure(p) != bdsm::Status::ok) {
    state.SkipWithError("configure failed");
    return;
  }
  const std::vector<T> drive = drive_block<T>(fs, p.lines);
  std::vector<T> out0(kBlock), out1(kBlock);
  for (int b = 0; b < 64; ++b)
    fdn->process(drive.data(), out0.data(), out1.data(), kBlock);  // fill the lines, which start at zero
  for (auto _ : state) {
    fdn->process(drive.data(), out0.data(), out1.data(), kBlock);
    benchmark::DoNotOptimize(out0.data());
    benchmark::DoNotOptimize(out1.data());
    benchmark::ClobberMemory();
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kBlock);
  state.counters[fs > 60000.0 ? "core_share_96k" : "core_share_48k"] = core_share(state, kBlock, fs);
  state.counters["sections"] = fdn->sections();
  state.counters["total_delay"] = fdn->total_delay();
}
BENCHMARK(BM_FdnTail<bdsm::sample_t>)
    ->Args({48000, 0, 16})
    ->Args({48000, 1, 16})
    ->Args({96000, 0, 16})
    ->Args({48000, 0, 32})
    ->Args({48000, 1, 32})
    ->Args({96000, 0, 32});

// -- The design ---------------------------------------------------------------------------------------------

/// One configure() of the default network, 16 lines, at range(0) = fs [Hz]: the search for the lines' lengths
/// (distinct primes that sum to n fs), the fit of every line's loss filter to the board's decay, the
/// microphone taps, and the store set to zero. It runs when an instrument is built, never on the audio
/// thread. Not timed: init(), which carves the store, and the design of the bridge's 32 lines, which no entry
/// times on its own.
void BM_FdnConfigure(benchmark::State& state) {
  const auto fs = static_cast<double>(state.range(0));
  bdsm::FdnTailParams p;
  const int cap = bdsm::FdnTail<bdsm::sample_t>::capacity_for(p.board.modal_density_per_hz, fs);
  bdsm::HeapArena arena(bdsm::FdnTail<bdsm::sample_t>::required_bytes(cap));
  auto fdn = std::make_unique<bdsm::FdnTail<bdsm::sample_t>>();
  (void)fdn->init(arena, cap, fs);
  for (auto _ : state) benchmark::DoNotOptimize(fdn->configure(p));
}
BENCHMARK(BM_FdnConfigure)->Arg(48000)->Arg(96000)->Unit(benchmark::kMillisecond);

}  // namespace
