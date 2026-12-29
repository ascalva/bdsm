#pragma once
// -- Output / MicTables: from a microphone's responses to the numbers that the filters read -----------------
// OBJECT:    MicTables, which cuts the responses of the bridges' patterns at one place into the parts of a
//            MicPlan, limits each part to its band of frequencies, and writes their spectra where MicFilters
//            looks for them.
// INVARIANT: MicFilters, run with the table, gives the forces convolved with the responses, up to the tones
//            that the plan leaves out because they are quiet_db down where they are cut. Every number is
//            written, each by one piece, and none depends on the order of the pieces.
// ENFORCED:  test: test_mic_tables.cpp's "the filters give back the response", at four sample rates, "a part
//            ends smoothly above the next one's band" and "parts in any order".
// SEE:       mic_plan.hpp (the layers, the parts, and why high tones may be left out of the late ones);
//            mic_filters.hpp (who reads the table); mic_low.hpp (the modes' last ringing); ADR-0007 4.4.
//
// What comes in. The builder works out, at 48 kHz, the responses h_q(t) of all patterns from the first sound
// on until all layers but the last have what they need, 0.17 s. After that nothing rings but the board's
// lower modes, each as A e^(s t) + its conjugate, and the last layer is made from those numbers alone.
//
// A part. Its spectrum is that of the stretch h(a) .. h(a + H - 1), with zeros behind it up to the block's
// length N. Where a layer's bands are cut, part p holds tones up to an edge that lies lower for each later
// part. Two things follow:
//
//   - A tone must not stop between two parts. Between the edge of part p + 1 and that of part p it is still
//     heard in part p and no longer in the next one, so there part p fades it out over its whole length.
//   - An edge that is sharp in frequency rings for ever in time. So each edge is a low pass that lasts for G
//     samples to both sides, and G is what the plan leaves free round every part.
//
// With X the part's spectrum, Y that of the part times a falling half cosine, and L(p) the low pass of its
// edge:
//
//   table = L(p+1) X + (L(p) - L(p+1)) Y
//
// Where one cut layer hands over to the next, both hold the same stretch: one falls, the other rises.
//
// The last layer. A mode that rings as e^(s t) gives in the part at a the spectrum e^(s a) W(k), with
//
//   W(k) = sum_{t=0}^{H-1} q^t = (1 - q^H) / (1 - q),   q = e^(s / fs - 2 pi i k / N)
//
// the same for every place. A half cosine is a sum of three exponentials, so times a falling or a rising one
// it is a few more such sums. So W, whole and falling, is worked out once for each mode when the engine
// starts, and a table is a sum over some hundred modes, fewer for each later part.
//
// Other sample rates. The responses are worked out at 48 kHz whatever the engine's rate, because the board's
// file ends at 14 kHz anyway. Here they are read between their samples (gliding_delay.hpp's BetweenSamples),
// and a response for one newton during one sample is shorter when the samples are.
//
// Pieces: one for each part of each layer.
//
// Two kinds of patterns. If the microphones hear the pulls along the strings too, the responses of the
// patterns for these stand behind all the others, as the builder works them out; in the filters' row each
// layer has the first ones of both kinds. MicOrder (mic_pulls.hpp) says for each group of the row which one
// it is.
//
// Not here: the responses (mic_band.hpp, mic_low.hpp, mic_builder.hpp).

#include <complex>
#include <cstddef>
#include <span>

#include "bdsm/config.hpp"
#include "bdsm/output/gliding_delay.hpp"
#include "bdsm/output/mic_kernels.hpp"
#include "bdsm/output/mic_low.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/output/mic_pulls.hpp"
#include "bdsm/output/real_fft.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsm::output {

/// Responses at kMicRate, for one newton during one of its samples [Pa]: h[t + kBefore][group][8], sample t
/// counted from the first sound.
struct MicResponse {
  static constexpr int kBefore = 16;  ///< samples kept before the first sound
  static constexpr int kBehind = 16;  ///< zeros behind the last sample, for reads between two samples
  const float* h = nullptr;           ///< [samples + kBefore + kBehind][groups][8]
  int samples = 0;                    ///< from the first sound on
  int groups = 0;                     ///< groups of eight patterns
  const std::complex<double>* ringing = nullptr;  ///< [modes]: A of each, MicLow::ringing()
  int along = 0;  ///< how many of the groups, the last ones, are for the pulls along the strings
};

/// Makes tables for one plan (the overview). init() at plan time; piece() is const and may run on several
/// threads at once, each with a scratch of its own.
class MicTables {
 public:
  /// The first sound comes so many samples after the first one that a table can hold, at 48 kHz: the edges of
  /// the bands ring a little before it. More at higher rates.
  static constexpr int kOnset = 8;

  /// The bytes of arena that init() takes; for a plan that is ready and modes without anything missing.
  [[nodiscard]] static std::size_t required_bytes(const MicPlan& plan, const MicModes& modes) noexcept;
  /// Ready for tables of `plan`, which must outlive it, with the patterns in the row that `order` says. The
  /// modes are read now and not again. invalid_argument if the plan is not ready, something of the modes is
  /// missing, or they do not move all patterns that the plan's last layer takes; out_of_memory if the arena
  /// is too small.
  Status init(Arena& arena, const MicPlan& plan, const MicModes& modes, const MicOrder& order = {}) noexcept;

  /// Bytes of scratch, at a multiple of 64, that a thread needs for any piece.
  [[nodiscard]] std::size_t scratch() const noexcept { return scratch_; }
  /// The sample of a table's response at which the first sound comes.
  [[nodiscard]] int onset() const noexcept { return onset_; }
  /// How many samples of the responses, from the first sound on, it wants at kMicRate.
  [[nodiscard]] static int samples(const MicPlan& plan) noexcept;

  /// Pieces: the parts of all layers.
  [[nodiscard]] int pieces() const noexcept { return parts_[MicPlan::kLayers]; }
  /// Writes one part into `table`, MicPlan::numbers() of them.
  void piece(int i, const MicResponse& r, std::span<double> table, std::byte* scratch) const noexcept;

 private:
  /// How many there are of everything, and the tables that init() fills in.
  struct Shape;
  struct Tables;
  /// Finds room for them.
  Tables lay_out(Taker& taker, const MicPlan& plan, const Shape& s) noexcept;
  /// init()'s first step: falls and edges, for the layers whose bands are cut.
  void take_edges(const MicPlan& plan, const Tables& t) noexcept;
  /// Its second: W of the overview, for every mode and bin of the last layer.
  void take_modes(const MicPlan& plan, const MicModes& modes, const Tables& t) noexcept;
  /// Where the parts of a thread's scratch lie.
  struct Scratch;

  /// How much later the sample `n` of a table's response comes than the first sound, in samples at kMicRate.
  [[nodiscard]] double after(int n) const noexcept { return (n - onset_) * slower_; }
  /// Part p of layer j from the responses.
  void from_response(int j, int p, const MicResponse& r, std::span<double> table, Scratch& s) const noexcept;
  /// Part p of the last layer from the modes.
  void from_modes(int p, const MicResponse& r, std::span<double> table, Scratch& s) const noexcept;

  // The cut:
  const MicPlan* plan_ = nullptr;         ///< layers and parts
  MicOrder order_;                        ///< which patterns stand where in the row
  int parts_[MicPlan::kLayers + 1] = {};  ///< the parts of all layers before each one
  int onset_ = 0;                         ///< onset()
  std::size_t scratch_ = 0;               ///< scratch()

  // From the responses to the layers before the last:
  double slower_ = 1.0;                          ///< samples at kMicRate for each of the plan's
  BetweenSamples between_;                       ///< the weights for reads between two samples
  RealFft<float> fft_[MicPlan::kLayers - 1];     ///< of each such layer
  const float* falling_[MicPlan::kLayers] = {};  ///< for each layer whose bands are cut, [hop]: a half cosine
  const float* edge_[MicPlan::kLayers] = {};     ///< [bins of all parts before, and bin][2]: L(p+1), and
                                                 ///< L(p) - L(p+1); for the last layer too

  // From the modes to the last layer:
  int modes_ = 0;                               ///< modes that are still heard in it
  int groups_ = 0;                              ///< groups of patterns in it
  int bins_ = 0;                                ///< bins of its first part, which has the most
  const std::complex<double>* pole_ = nullptr;  ///< [mode]: s
  const float* moves_ = nullptr;                ///< [mode][pattern of the row]: g
  const float* ring_ = nullptr;                 ///< [first part, others][whole, falling][bin][mode][4]: W for
                                                ///< the mode and for its conjugate, real and imaginary part
};

}  // namespace bdsm::output
