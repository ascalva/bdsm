#pragma once
// -- Output / MicPlan: a long response cut into blocks that grow, the later the longer ----------------------
// OBJECT:    MicPlan, how the microphones' filters cut a response of three seconds: into four layers of
//            blocks, each layer's blocks longer than those of the layer before it; how high in frequency each
//            block must reach, and how many of the bridges' patterns it needs; and where the numbers of such
//            a filter lie in memory (a table).
// INVARIANT: the parts hold every sample of the response from start() to end() once, but where a layer whose
//            bands are cut meets the next one: there the last part of the first and the first part of the
//            second hold the same stretch, and fade into each other. No part of a layer has more bins than
//            the part before it, and no layer more patterns than the layer before it. The first layer's
//            sound is due when its block of input is complete, a later layer's a whole block after that at
//            the earliest.
// ENFORCED:  test: test_mic_plan.cpp's "the parts hold the whole response, each sample once" and "a later
//            layer has a whole block of time for its work".
// SEE:       ADR-0007 4.4 and 13 (why in blocks, and what is left out); real_fft.hpp (the transforms);
//            mic_filters.hpp (who runs such a table); W. G. Gardner, "Efficient convolution without
//            input-output delay", J. Audio Eng. Soc. 43 (1995), for blocks that grow.
//
// What a microphone's filter is. A microphone hears the board, and the board is moved by the forces of the
// strings on its bridges. The bridges move in a few hundred ways, their patterns, and with f_q the force in
// pattern q [N] the sound pressure at the microphone is
//
//   p(t) = sum_q sum_a h_q(a) f_q(t - a)                 [Pa], a in samples
//
// h_q is the response of pattern q: what the microphone hears after a push of one sample. It lasts about
// three seconds. Summed as it stands that would be 25 million products for each sample of sound.
//
// In blocks. Take a stretch of the response, h_q(a) for a = s .. s + H - 1, a part. Its share of the sound
// follows from the frequencies: transform the last N samples of f_q, multiply every frequency (every bin) by
// the part's transform, transform back. The sum over the patterns is made between the two transforms, so
// there is one way back for all of them. With N = 2 H + 2 G, the H numbers from H + G on are right, and the
// rest is thrown away: the response's end comes round there. G is a guard on both sides of the part, whose
// use comes below. Then the same again H samples later.
//
//   a block of input    |<------------ N = 2 H + 2 G ------------>|  now
//   what comes out      |  thrown away      |  H good ones |  G  |
//
// The parts of one layer have the same H, so they share the transforms of the input: part i needs the input
// of i blocks ago, whose spectrum is still there. What each part costs is the products, and those are fewer
// for each sample the longer the block. But a block can only be worked out when all of its input is there,
// and its first sample is due s samples after the first force: H + G samples of input, and as many again to
// spread the work over the time until the next block. So a layer begins at s = 2 H + G or later, and what
// comes before that is a shorter block's. The first layer alone works without that room: its sound is due
// when its input is complete.
//
// High tones need no long blocks. Every motion of the board loses a certain share of its energy in each
// period, so a tone of frequency f falls as e^(-pi eta f a) with a loss factor eta of 0.02 at least, and is
// quiet_db down when a = quiet_db / (8.686 pi eta f) seconds have passed. At 21 ms that is all above 8.8 kHz
// and at 0.16 s all above 1.1 kHz. The bins above that are left out, in every part by itself. Cut off
// sharply, a spectrum rings in time far beyond its part; so the bands end in smooth edges, which ring for G
// samples only, and that is what the guard is for. Its edges are kEdge / G of the sample rate wide.
//
// Nor many patterns. High up the bridges move in many ways, low down in few (ADR-0007 13), and the patterns
// are in order: the first so many are enough for whatever is low. So a later layer takes only the first ones.
//
// The four layers at 48 kHz, for the piano's patterns:
//
//   layer   N      H      G     from                 parts   bins, first to last   patterns
//   0       128    64     0     64 (1.3 ms)          3       65                    176
//   1       256    128    0     256 (5.3 ms)         6       129                   144
//   2       1024   448    64    1024 (21 ms)         16      513, 419 .. 80        96
//   3       8192   3584   512   7744 (0.16 s)        39      247 .. 63             48
//
// The first two are not cut in frequency: an edge would ring longer than their blocks. At 96 kHz every length
// is twice as long, in samples.
//
// A table is one filter, for one microphone and all patterns: for each layer, bin, part and group of eight
// patterns, eight real parts and then eight imaginary ones. That is the order in which the products need
// them, which are worked out bin after bin, each with all parts that hold it: so whoever does a stretch of
// bins reads one unbroken stretch of the table. at() says where.
//
// Not here: how a table's numbers are made (the responses, the smooth edges); the filters that use it.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::output {

/// Patterns that lie side by side everywhere in the microphones' filters: a group.
inline constexpr int kMicLanes = 8;

/// One layer of blocks (the overview). Its arrays belong to its MicPlan.
struct MicLayer {
  int size = 0;                 ///< N, the samples of a transform, a power of two
  int hop = 0;                  ///< H, the samples of the response in a part, and from one block to the next
  int guard = 0;                ///< G, the samples that a band's smooth edges may ring to both sides
  int start = 0;                ///< the sample of the response at which its first part begins
  int parts = 0;                ///< how many parts it has
  int patterns = 0;             ///< how many patterns it takes, the first ones
  int groups = 0;               ///< the same in groups of kMicLanes
  bool meets = false;           ///< its last part holds the same stretch as the next layer's first
  std::span<const int> bins;    ///< [parts]: how many bins each part has, from 0 Hz on
  std::span<const int> before;  ///< [parts + 1]: the bins of all the parts before each one
  std::span<const int> first;  ///< [most_bins() + 1]: in how many parts all the bins before each one are held
  std::size_t place = 0;       ///< where its numbers begin in a table

  /// Bins of a whole spectrum, 0 Hz to half the sample rate.
  [[nodiscard]] int all_bins() const noexcept { return size / 2 + 1; }
  /// The most bins that any part has: the first one's.
  [[nodiscard]] int most_bins() const noexcept { return bins.empty() ? 0 : bins[0]; }
  /// How many parts hold bin k: the first ones.
  [[nodiscard]] int parts_with(int k) const noexcept {
    return first[static_cast<std::size_t>(k + 1)] - first[static_cast<std::size_t>(k)];
  }
  /// The sample of the response after its last part.
  [[nodiscard]] int end() const noexcept { return start + parts * hop; }
};

/// How the microphones' filters are cut, for one sample rate (the overview). Made once at plan time, in the
/// arena that init() is given; read by any number of threads after that.
class MicPlan {
 public:
  static constexpr int kLayers = 4;     ///< layers of blocks
  static constexpr double kEdge = 3.2;  ///< the width of a band's edge, in sample rates over G: 100 dB down

  /// What a plan is made from.
  struct Spec {
    double sample_rate = 48000.0;         ///< [Hz], 32 kHz to 256 kHz
    std::array<int, kLayers> patterns{};  ///< what each layer takes, 1 or more, never more than before
    double seconds = 3.0;                 ///< how long the response is [s], 0.3 to 20
    double quiet_db = 100.0;              ///< how far down a tone is left out [dB]
    double least_loss = 0.02;             ///< eta, the least loss factor of any motion
    double air_s = 0.02;                  ///< how much longer the air holds a tone than the board [s]
  };

  // -- Plan time --------------------------------------------------------------------------------------------

  /// The name of the first number in `s` that init() would refuse; null if there is none.
  [[nodiscard]] static const char* invalid_field(const Spec& s) noexcept {
    if (!(s.sample_rate >= kLeastRate && s.sample_rate <= kMostRate)) return "sample_rate";
    if (!(s.seconds >= kShortest && s.seconds <= kLongest)) return "seconds";
    if (!(s.quiet_db > 0.0)) return "quiet_db";
    if (!(s.least_loss > 0.0)) return "least_loss";
    if (!(s.air_s >= 0.0)) return "air_s";
    int before = kMostPatterns;
    for (const int n : s.patterns) {
      if (n < 1 || n > before) return "patterns";
      before = n;
    }
    return nullptr;
  }

  /// The bytes of arena that init() takes; 0 for a spec that it would refuse.
  [[nodiscard]] static std::size_t required_bytes(const Spec& s) noexcept {
    if (invalid_field(s) != nullptr) return 0;
    const std::array<MicLayer, kLayers> layers = cut(s);
    const auto parts = static_cast<std::size_t>(all_parts(layers));
    return Arena::bytes_for<int>(parts) + Arena::bytes_for<int>(parts + kLayers) +
           Arena::bytes_for<int>(static_cast<std::size_t>(all_bins(s, layers)) + kLayers);
  }

  /// Cuts the response as `s` says. invalid_argument for a number outside its range (invalid_field() names
  /// it), out_of_memory for an arena too small; either leaves the plan as it was.
  Status init(Arena& arena, const Spec& s) noexcept {
    if (invalid_field(s) != nullptr) return Status::invalid_argument;
    std::array<MicLayer, kLayers> layers = cut(s);
    const auto parts = static_cast<std::size_t>(all_parts(layers));
    const std::span<int> bins = arena.alloc<int>(parts), before = arena.alloc<int>(parts + kLayers);
    const std::span<int> held = arena.alloc<int>(static_cast<std::size_t>(all_bins(s, layers)) + kLayers);
    if (arena.failed()) return Status::out_of_memory;
    std::size_t place = 0;           // where the layer's numbers begin in a table,
    std::size_t first = 0, bin = 0;  // its parts in `bins`, and its bins in `held`
    for (std::size_t j = 0; j < layers.size(); ++j) {
      MicLayer& layer = layers[j];
      const auto n = static_cast<std::size_t>(layer.parts);
      const std::span<int> its_bins = bins.subspan(first, n), its_before = before.subspan(first + j, n + 1);
      for (std::size_t p = 0; p < n; ++p) {
        its_bins[p] =
            bins_up_to(top_hz(s, layers, static_cast<int>(j), static_cast<int>(p)), layer, s.sample_rate);
        its_before[p + 1] = its_before[p] + its_bins[p];
      }
      // The parts hold fewer and fewer bins, so the ones that hold bin k are the first.
      const std::span<int> its_held = held.subspan(bin, static_cast<std::size_t>(its_bins[0]) + 1);
      for (std::size_t k = 0; k + 1 < its_held.size(); ++k) {
        std::size_t p = 0;
        while (p < n && its_bins[p] > static_cast<int>(k)) ++p;
        its_held[k + 1] = its_held[k] + static_cast<int>(p);
      }
      bin += its_held.size();
      layer.bins = its_bins, layer.before = its_before, layer.first = its_held, layer.place = place;
      place += static_cast<std::size_t>(its_before[n] * layer.groups) * kPair;
      first += n;
    }
    spec_ = s;
    layers_ = layers;
    numbers_ = place;
    return Status::ok;
  }

  // -- What it says -----------------------------------------------------------------------------------------

  /// init() has succeeded.
  [[nodiscard]] bool ready() const noexcept { return numbers_ > 0; }
  /// What it was made from.
  [[nodiscard]] const Spec& spec() const noexcept { return spec_; }
  /// Layer j, 0 to kLayers - 1.
  [[nodiscard]] const MicLayer& layer(int j) const noexcept { return layers_[static_cast<std::size_t>(j)]; }
  /// The samples between two blocks of the first layer. All other layers' blocks begin and end at multiples
  /// of it, so everything the filters do is done once a tick.
  [[nodiscard]] int tick() const noexcept { return layers_[0].hop; }
  /// The same for whoever has no plan yet: what tick() says of every plan at this rate [Hz].
  [[nodiscard]] static int tick_at(double sample_rate) noexcept {
    return lengths_of(0, longer_at(sample_rate)).hop;
  }
  /// The first sample of the response that a filter can hold, tick(): no sound leaves the filters earlier.
  [[nodiscard]] int start() const noexcept { return layers_[0].start; }
  /// The sample after the last one that a filter holds.
  [[nodiscard]] int end() const noexcept { return layers_[kLayers - 1].end(); }
  /// How many patterns the filters take in, a multiple of kMicLanes: the first layer's, filled up.
  [[nodiscard]] int patterns() const noexcept { return layers_[0].groups * kMicLanes; }

  /// The numbers in a table.
  [[nodiscard]] std::size_t numbers() const noexcept { return numbers_; }
  /// Where in a table the 2 kMicLanes numbers of layer j, part p, bin k and group g begin: the real parts,
  /// then the imaginary ones.
  [[nodiscard]] std::size_t at(int j, int p, int k, int g) const noexcept {
    const MicLayer& its = layer(j);
    const auto row = static_cast<std::size_t>(its.first[static_cast<std::size_t>(k)] + p);
    return its.place + (row * static_cast<std::size_t>(its.groups) + static_cast<std::size_t>(g)) * kPair;
  }

  /// The frequency up to which part p of layer j holds everything [Hz]; its band ends an edge above that. The
  /// sample rate where the part is not cut at all.
  [[nodiscard]] double top_hz(int j, int p) const noexcept { return top_hz(spec_, layers_, j, p); }

 private:
  static constexpr std::size_t kPair = 2 * static_cast<std::size_t>(kMicLanes);  ///< numbers of a group's bin

  // The ranges of a spec's numbers. Chosen: every rate that an instrument is played at, and responses from
  // that of a dry stick to longer than any string rings.
  static constexpr double kLeastRate = 32000.0, kMostRate = 256000.0;  ///< [Hz]
  static constexpr double kShortest = 0.3, kLongest = 20.0;            ///< the response [s]
  static constexpr int kMostPatterns = 4096;                           ///< of the first layer
  /// Nobody hears more than this [Hz]: no part that is cut at all reaches higher.
  static constexpr double kHighest = 22500.0;

  /// The parts of all layers together.
  static int all_parts(const std::array<MicLayer, kLayers>& layers) noexcept {
    int n = 0;
    for (const MicLayer& layer : layers) n += layer.parts;
    return n;
  }

  /// The bins of all layers together, each counted once. In every layer the first part has the most.
  static int all_bins(const Spec& s, const std::array<MicLayer, kLayers>& layers) noexcept {
    int n = 0;
    for (std::size_t j = 0; j < layers.size(); ++j)
      n += bins_up_to(top_hz(s, layers, static_cast<int>(j), 0), layers[j], s.sample_rate);
    return n;
  }

  /// How many bins a part of `layer` has that holds everything up to `top` [Hz]: those up to the end of the
  /// edge above it, and one for good measure.
  static int bins_up_to(double top, const MicLayer& layer, double sample_rate) noexcept {
    const double edge = layer.guard > 0 ? kEdge * sample_rate / layer.guard : 0.0;
    const double n = std::ceil((top + edge) / sample_rate * layer.size) + 1.0;
    return n < layer.all_bins() ? static_cast<int>(n) : layer.all_bins();
  }

  /// The layers' lengths, without their bins.
  static std::array<MicLayer, kLayers> cut(const Spec& s) noexcept {
    const int longer = longer_at(s.sample_rate);
    std::array<MicLayer, kLayers> layers;
    int start = kFirstStart * longer;
    for (std::size_t j = 0; j < layers.size(); ++j) {
      MicLayer& layer = layers[j];
      layer = lengths_of(j, longer);
      layer.start = start;
      layer.patterns = s.patterns[j];
      layer.groups = (layer.patterns + kMicLanes - 1) / kMicLanes;
      if (j + 1 < layers.size()) {
        // As many parts as it takes to reach the place where the next layer can begin, and one more if they
        // fade into each other.
        const MicLayer next = lengths_of(j + 1, longer);
        const int reach = 2 * next.hop + next.guard - start;
        layer.meets = layer.guard > 0;
        layer.parts = std::max(1, (reach + layer.hop - 1) / layer.hop) + (layer.meets ? 1 : 0);
      } else {
        layer.parts =
            std::max(1, static_cast<int>(std::ceil((s.seconds * s.sample_rate - start) / layer.hop)));
      }
      start = layer.end() - (layer.meets ? layer.hop : 0);
    }
    return layers;
  }

  /// By what factor all lengths are those at 48 kHz: the same times at every rate, as nearly as powers of two
  /// allow.
  static int longer_at(double sample_rate) noexcept {
    return sample_rate > 128000.0 ? 4 : sample_rate > 64000.0 ? 2 : 1;
  }
  /// The size, guard and hop of layer j, at a rate where every length is `longer` times that at 48 kHz.
  static MicLayer lengths_of(std::size_t j, int longer) noexcept {
    MicLayer layer;
    layer.size = kSize[j] * longer;
    layer.guard = j < kUncut ? 0 : layer.size / kGuard;
    layer.hop = layer.size / 2 - layer.guard;
    return layer;
  }
  static constexpr std::array<int, kLayers> kSize{128, 256, 1024, 8192};  ///< the transforms, at 48 kHz
  static constexpr int kFirstStart = 64;    ///< where the first layer begins, at 48 kHz: its block's length
  static constexpr std::size_t kUncut = 2;  ///< the layers before this one are not cut in frequency
  static constexpr int kGuard = 16;         ///< a guard is this part of a transform
  // Who takes the sound a tick ahead of its forces relies on it (mic_filters.hpp, "Ahead").
  static_assert(kFirstStart == kSize[0] / 2, "a round would not finish the tick behind its forces");

  /// top_hz() for layers that are not in a plan yet.
  static double top_hz(const Spec& s, const std::array<MicLayer, kLayers>& layers, int j, int p) noexcept {
    const MicLayer& layer = layers[static_cast<std::size_t>(j)];
    // Not cut: the short blocks, and the first part after them, which cannot fade into its neighbor.
    const bool uncut = layer.guard == 0 || (p == 0 && !layers[static_cast<std::size_t>(j - 1)].meets);
    if (uncut) return s.sample_rate;
    // How old the response is there, for the tone that the air holds longest [s]. In the last layer that time
    // would move the band's top by less than its edge is wide, so there it is left out.
    const double held = j + 1 < kLayers ? s.air_s : 0.0;
    const double age = static_cast<double>(layer.start + p * layer.hop) / s.sample_rate - held;
    if (age <= 0.0) return kHighest;
    // The overview's a = quiet_db / (8.686 pi eta f), solved for f. 8.686 is 20 / ln 10.
    constexpr double kPi = 3.14159265358979323846, kDecibels = 8.685889638065035;
    return std::min(kHighest, s.quiet_db / (kDecibels * kPi * s.least_loss * age));
  }

  Spec spec_{};                             ///< as init() was given it
  std::array<MicLayer, kLayers> layers_{};  ///< the layers, in their order in time
  std::size_t numbers_ = 0;                 ///< the numbers of a table; 0 before init()
};

}  // namespace bdsm::output
