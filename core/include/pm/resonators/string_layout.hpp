#pragma once
// StringLayout: the modes of many Craig-Bampton strings in one contiguous struct-of-arrays
// store, so that a Cluster advances them with one segmented pass per phase instead of one
// bank call per string (PROGRESS.md open question 10; DESIGN.md "Struct-of-arrays layout,
// float32, contiguous mode coefficients").
//
// Layout. Each string is a segment of slots [offset, offset + slots): its modes, padded with inert
// modes (every coefficient, weight and state zero; the negated coefficients -0) up to a whole
// number of its kernels' chunks, block_modes(P) slots (8 for one or two ports, 4 for three or four:
// ADR-0003 6.3), so that the fused kernels run over whole lane chunks without a scalar tail. The
// runs' sums are those of the segment padded to a multiple of kSegmentAlign = 8 slots: where a
// three- or four-port segment's slots are an odd multiple of four, the kernels take the missing
// inert chunk's exact zeros (mode_kernels.hpp, "Padding"; inert_chunk_zero). The columns the fused
// step reads are stored in blocks (ADR-0003 6.3: one memory stream): each chunk of L =
// block_modes(P) slots of a P-port segment (the fused kernels' chunk: 8 for one or two ports, 4 for
// three or four) is one block of block_stride(P) = L (5 + P) elements, q[L] v[L] ndk[L] ncq[L]
// y0[L] w_0[L] ... w_{P-1}[L] (the Column order; ndk = -delta and ncq = -c_q, the negated columns
// ModalBank stores, mode_kernels.hpp's "Signs"), the segment's blocks consecutive from its first,
// which starts on a 64-byte boundary (Arena::kAlign; every column chunk is then aligned to its
// size, and no vector of a chunk crosses a cache line). A block is a kernel chunk so that a bank's
// scalar tail (its last modes, fewer than L) lies in one block and runs the contiguous tail's loop
// (mode_kernels.hpp, "Addressing"). dv, mass, stiff and diss, which the fused step does not read,
// are contiguous columns at slots [offset, offset + slots). Per segment, the port quantities
// (flows, efforts, quiet thresholds) sit in rows of stride ports(), Y0 in a block of ports()^2, the
// interior arrays (psi, G, ftilde) in rows of stride max(ports() - 1, 1), and the boundary and
// dashpot records (CBBoundary, CBDashpot) in arrays indexed by segment. A string carved here
// (CBString::init(StringLayout&, ...)) is a view of this storage: its ModalBank addresses its modes
// through ModeColumns with the segment's block stride (mode_column.hpp: ADR-0003 6.3's strided
// per-string accessors), and its kernels with Blocked addressing (mode_kernels.hpp), so the bank
// and its CBString work exactly as an arena string's, and every per-bank API, the per-bank Cluster
// path included, still applies to it.
//
// Run kernels. free_run and apply_run advance `count` consecutive segments that all have P
// ports, one segment after another with no per-bank call: per segment the port rows, the mode
// kernels over the padded slots (mode_kernels.hpp, the kernels ModalBank runs), and in
// free_run the string's hybrid terms (CBString::hybrid_terms). With one to three ports (kFused)
// apply_run makes one fused pass that also precomputes the next free pass, so each sample
// passes over those modes once. A Cluster calls them for every run of consecutive layout
// strings it holds (Cluster::prepare() finds the runs).
//
// Bit-identity with the per-bank path. Per mode the arithmetic is the same function. Per
// port, the flow sums use the same lanes in the same order: a segment starts at lane 0 as a
// bank does, a bank's scalar tail puts mode chunk_end + l on lane l as the padded chunk does,
// and each inert slot adds an exact zero to its lane (0 * dv with dv = +-0.0: an inert slot's
// state stays zero, see below; a lane that starts at +0.0 becomes -0.0 only through a negative
// product too small for a subnormal, so short of that a zero of either sign leaves it as it is).
// The hybrid terms, the beta effort and the audit use
// the same functions as the per-bank path (CBString::hybrid_terms, CBString::beta_effort,
// ModalBank::step_audit), and an audited apply is the one out-of-line
// kernels::apply_modes_audited both paths call. Equal expressions round equally wherever they
// are inlined because the source, not the compiler, decides every rounding (pm/fp.hpp):
// implicit contraction is off on every compiler (pm_fp_rules), and each multiply-add that
// fuses is an explicit pm::fmadd, fused where the target has fast FMA and unfused elsewhere,
// in every caller alike (a contracted llvm.fmuladd was not: the loop vectorizer could split
// it in one caller and not in another). So a cluster stepped through its runs is bit-identical
// to one stepped string by string, its audit included; no summation order changes, and
// tests/cpp/test_string_layout.cpp checks it bitwise on every build, and checks the rules.
//
// Flush-to-zero. The above holds with IEEE subnormals. Under flush-to-zero (DenormalGuard,
// with which pmcore renders) the two paths agree up to the sign of zero: a lane sum flushed to
// -0.0 becomes +0.0 when an inert slot adds its +0.0. A zero's sign changes no nonzero value in
// these kernels (they add and multiply), so their values agree; tests/cpp/test_string_layout.cpp
// compares whole clusters bitwise with flush-to-zero off and up to the sign of zero with it on.
// A mode the bank runs in its scalar tail runs in a padded vector chunk here; the free increment's
// sign is the source's in both (mode_kernels.hpp, "Signs"), from any state, one with negative
// zeros included (set_state can write them; before the negated columns an exactly zero increment
// from zeros of opposite signs was -0.0 in the padded chunk and +0.0 in the bank's folded tail).
//
// Non-finite efforts. In an inert slot 0 * inf and 0 * NaN are NaN: a kernel that applied a
// non-finite effort over the padded segment would leave NaN in the padding, which no reset of
// the string's bank reaches (clear, set_state and go_to_sleep set its own modes), and every
// later pass would add it to the lane sums, so the string's flows would stay NaN after the
// reset. A step whose efforts are not all finite in T (a double effort beyond float's range
// included) therefore runs the kernel on the segment's own modes with the scalar tail, the
// bank's form, out of line. The padding never meets such an effort: through the non-finite
// steps the flows are the per-bank path's (bit for bit, or NaN where it has NaN), and after a
// reset of the bank they are bit-identical again.
//
// Anticipated M3 work (not implemented here; ADR-0002 designs it):
// - String sleep: a sleeping string's segment is skipped. Both kernels take a per-segment
//   `asleep` mask (nullable) and treat a flagged segment exactly as ModalBank treats a
//   sleeping bank: no mode work, zero flows, and a nonzero effort wakes it (the mask byte is
//   cleared and the bank woken) and runs the step from its state at rest. The Cluster passes
//   no mask in M2, where string banks never sleep.
// - Two-axis bridge: a string's polarizations attach to two different host degrees of
//   freedom (a 32-row segment system). The layout does not care which host port a string
//   attaches to; the host elimination and its cost are the Cluster's.
// - Sub-stepped strings (2x or 4x inside a host-rate cluster): a segment carries its own
//   coefficients and half step h (from its own sample rate), and a run is a range of
//   segments with one port count; a sub-stepped run would be a run whose segments share the
//   rate multiplier k, advanced k times per host step by a kernel variant, with the coupling
//   ADR-0002 defines. The mode columns are carved in one place (init, required_bytes), so a
//   variant that needs extra per-mode columns (a k-step response, say) adds them there.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "pm/config.hpp"
#include "pm/resonators/cb_string.hpp"
#include "pm/resonators/modal_bank.hpp"
#include "pm/resonators/mode_kernels.hpp"
#include "pm/rt/arena.hpp"

namespace pm {

template <class T>
class StringLayout {
 public:
  /// The padding the runs' sums are those of: a segment's modes and inert slots up to a multiple of
  /// this, the widest lane count of the fused kernels (8 for one or two ports, 4 above). A segment
  /// is stored padded to its kernels' chunk, block_modes(P) slots, so every segment starts at a
  /// multiple of four, and a three- or four-port segment whose slots are an odd multiple of four
  /// holds one inert chunk fewer than this padding (inert_chunk_zero).
  static constexpr int kSegmentAlign = kernels::lanes_for<1>();
  /// Ports per string at most: three interior ports and beta, the fused kernels' range.
  /// Strings with more interior ports use arena storage and the per-bank path.
  static constexpr int kMaxPorts = 4;
  /// Whether runs of P-port segments use the fused pass (kernels::step_modes: one pass over
  /// the modes per sample, the next free pass precomputed): one to three ports, a damped
  /// string's hammer, damper and beta ports included (mode_kernels.hpp says why three had run
  /// slower than two passes before). Four ports make the free pass and the apply pass of the
  /// bank kernels.
  template <int P>
  static constexpr bool kFused = P <= 3;

  /// The columns of a block, in their order (each a chunk of block_modes(P) modes): q, v, ndk
  /// (-delta), ncq (-c_q), y0, then the weights of ports 0 to P - 1.
  enum Column : int { kQ = 0, kV, kNdk, kNcq, kY0, kW0 };
  /// Columns per block of a segment with `ports` ports.
  static constexpr int block_columns(int ports) noexcept { return kW0 + ports; }
  /// Modes per block of a segment with `ports` ports: the fused kernels' chunk, 8 for one or two
  /// ports and 4 for three or four (ModalBank::block_modes).
  static constexpr std::size_t block_modes(int ports) noexcept { return ModalBank<T>::block_modes(ports); }
  /// Elements per block of a segment with `ports` ports: the stride of its block columns.
  static constexpr std::size_t block_stride(int ports) noexcept {
    return block_modes(ports) * static_cast<std::size_t>(block_columns(ports));
  }

  struct Capacity {
    int strings = 0;        ///< segments (one per string, polarizations counted separately)
    int modes = 0;          ///< modes over all strings, unpadded
    int ports = kMaxPorts;  ///< ports per string at most (interior ports + beta), 1..kMaxPorts
  };

  StringLayout() noexcept = default;
  StringLayout(const StringLayout&) = delete;
  StringLayout& operator=(const StringLayout&) = delete;

  /// Whether init takes capacity c on a target whose std::size_t holds at most size_max:
  /// counts non-negative, ports in [1, kMaxPorts], the padded slot count (at most
  /// modes + strings (kSegmentAlign - 1)) within int, and every element and byte count, and
  /// their sum, within size_max.
  static constexpr bool capacity_fits(
      const Capacity& c, std::size_t size_max = std::numeric_limits<std::size_t>::max()) noexcept {
    return storage_bytes(c, size_max).ok;
  }

  /// Arena bytes init needs for capacity c (exactly what it uses), or SIZE_MAX for a capacity
  /// it refuses.
  static constexpr std::size_t required_bytes(const Capacity& c) noexcept {
    const ByteSum s = storage_bytes(c, std::numeric_limits<std::size_t>::max());
    return s.ok ? s.total : std::numeric_limits<std::size_t>::max();
  }

  /// Carve the store from the arena: room for c.strings segments holding c.modes modes in
  /// all, each with at most c.ports ports, every slot zeroed. initialized() only once init has
  /// returned ok; every failure (invalid_argument for a capacity capacity_fits refuses,
  /// before the arena is touched; out_of_memory) leaves it uninitialized and empty. A layout
  /// re-initialized while strings still view it leaves those strings dangling: re-initialize
  /// them (and prepare their clusters) too.
  Status init(Arena& arena, const Capacity& c) noexcept {
    reset_uninitialized();
    if (!capacity_fits(c)) return Status::invalid_argument;
    const auto slots = static_cast<std::size_t>(slot_capacity(c));
    const auto S = static_cast<std::size_t>(c.strings);
    const auto pw = static_cast<std::size_t>(c.ports);
    const auto iw = static_cast<std::size_t>(interior_width(c.ports));
    hot_ = arena.alloc<T>(static_cast<std::size_t>(hot_capacity(c)));
    std::span<T>* const columns[] = {&dv_, &mass_, &stiff_, &diss_};
    for (std::span<T>* col : columns) *col = arena.alloc<T>(slots);
    Y0_ = arena.alloc<double>(S * pw * pw);
    std::span<double>* const rows[] = {&flow_now_, &flow_free_, &flow_end_, &ext_,
                                       &eff_,      &quiet_,     &next_free_};
    for (std::span<double>* r : rows) *r = arena.alloc<double>(S * pw);
    fresh_ = arena.alloc<std::uint8_t>(S);
    psi_ = arena.alloc<double>(S * iw);
    G_ = arena.alloc<double>(S * iw);
    ftilde_ = arena.alloc<double>(S * iw);
    bd_ = arena.alloc<CBBoundary>(S);
    offset_ = arena.alloc<int>(S + 1);
    modes_ = arena.alloc<int>(S);
    ports_ = arena.alloc<int>(S);
    hot_off_ = arena.alloc<std::size_t>(S);
    h_ = arena.alloc<T>(S);
    bank_ = arena.alloc<ModalBank<T>*>(S);
    dash_ = arena.alloc<CBDashpot>(S);
    if (arena.failed()) {
      reset_uninitialized();
      return Status::out_of_memory;
    }
    cap_ = c;  // initialized from here on
    pw_ = c.ports;
    iw_ = interior_width(c.ports);
    initialized_ = true;
    return Status::ok;
  }

  [[nodiscard]] bool initialized() const noexcept { return initialized_; }
  [[nodiscard]] const Capacity& capacity() const noexcept { return cap_; }
  /// Ports per string at most (the stride of the port rows).
  [[nodiscard]] int ports() const noexcept { return pw_; }
  /// Segments carved so far.
  [[nodiscard]] int strings() const noexcept { return n_seg_; }
  /// Modes carved so far (unpadded), and slots used (padded).
  [[nodiscard]] int modes_used() const noexcept { return modes_used_; }
  [[nodiscard]] int slots_used() const noexcept {
    return n_seg_ > 0 ? offset_[static_cast<std::size_t>(n_seg_)] : 0;
  }

  /// Segment g's first slot (a multiple of four), its padded slot count (a multiple of
  /// block_modes(ports), at least its modes and fewer than its modes plus block_modes(ports)), its
  /// modes and its ports.
  [[nodiscard]] int segment_offset(int g) const noexcept { return offset_[static_cast<std::size_t>(g)]; }
  [[nodiscard]] int segment_slots(int g) const noexcept {
    return offset_[static_cast<std::size_t>(g) + 1] - offset_[static_cast<std::size_t>(g)];
  }
  [[nodiscard]] int segment_modes(int g) const noexcept { return modes_[static_cast<std::size_t>(g)]; }
  [[nodiscard]] int segment_ports(int g) const noexcept { return ports_[static_cast<std::size_t>(g)]; }
  /// Segment g's first block, for tests of the alignment: q of its first mode.
  [[nodiscard]] const T* segment_q(int g) const noexcept {
    return hot_.data() + hot_off_[static_cast<std::size_t>(g)];
  }
  /// Column c of segment g's blocks (Column: kW0 + a for port a's weights) over its slots, for
  /// tests: slot k (mode k, or padding from segment_modes(g) on) at [k].
  [[nodiscard]] ModeColumn<const T> segment_column(int g, int c) const noexcept {
    const int P = segment_ports(g);
    return ModeColumn<const T>(segment_q(g) + column_at(P, c), block_stride(P), block_modes(P));
  }

  /// Whether string s's storage is still this layout's segment: carved here, and its bank not
  /// re-initialized elsewhere since (str.bank().init(...) rebinds the bank alone). A Cluster
  /// runs only such strings through the run kernels.
  [[nodiscard]] bool holds(const CBString<T>& s) const noexcept {
    const int g = s.layout_segment();
    if (s.layout() != this || g < 0 || g >= n_seg_) return false;
    const auto gu = static_cast<std::size_t>(g);
    return bank_[gu] == &s.bank() && s.bank().fresh_ == &fresh_[gu] && s.bank().modes() == modes_[gu] &&
           s.bank().ports() == ports_[gu];
  }

  // ---------------------------------------------------------------- run kernels

  /// The default per-segment callback of free_run: nothing.
  struct NoCallback {
    void operator()(int, const CBBoundary&) const noexcept PM_NONBLOCKING {}
  };
  /// The default dashpot choice of free_run: no segment's dashpot runs.
  struct NoDashpot {
    int operator()(int) const noexcept PM_NONBLOCKING { return -1; }
  };

  /// Free pass of the segments [first, first + count), each with P ports (P - 1 interior
  /// ports, beta last), then each string's free hybrid terms: what ModalBank::free_pass and
  /// CBString::hybrid_free do for each of them, bit for bit (under flush-to-zero, up to the
  /// sign of zero: "Flush-to-zero" above). Known efforts on the interior
  /// ports: row i at ext + i ext_stride (P - 1 values; nullptr: none; beta's is zero). After
  /// segment first + i is done, done(i, its boundary record) runs (a Cluster adds R0 to its
  /// host there, in string order).
  ///
  /// With Dash, dash_of(i) names the port of the dashpot of segment first + i whose free terms
  /// the caller's step runs, or -1 for none, and free_run adds those terms after the segment's
  /// hybrid terms, asleep or not, as hybrid_free does for an engaged dashpot (CBString::
  /// dashpot_free, on the layout's rows and the segment's dashpot record). free_run never reads
  /// a record's c or port to decide: whether a dashpot runs is the caller's one decision, for
  /// its free terms here and for its effort before apply_run (a Cluster: StringSlot::dash_port,
  /// so that a change of c outside the commit hook cannot run one without the other). Without
  /// Dash, dash_of is not called and no dashpot record is read.
  ///
  /// A segment whose last apply_run precomputed this pass (kFused, Audit false, no bank call
  /// since: its `fresh` flag) and that has no external effort now takes the precomputed free
  /// sums and does no mode work; otherwise the free kernel runs and stores dv (on the padded
  /// segment, or on its own modes if an external effort is not finite in T: "Non-finite
  /// efforts" above). Full (an audited step: apply_run<P, true> reads dv) runs the kernel on
  /// every segment.
  ///
  /// asleep (nullable, indexed by segment): the segments whose banks sleep, treated as
  /// ModalBank::free_pass treats a sleeping bank: no mode work and zero free flows, or woken
  /// by a nonzero effort, which clears the byte and runs the step from the state at rest.
  template <int P, bool Full, bool Dash = false, class Done = NoCallback, class DashOf = NoDashpot>
  void free_run(int first, int count, const double* ext, std::size_t ext_stride, std::uint8_t* asleep,
                Done&& done = Done{}, DashOf&& dash_of = DashOf{}) noexcept PM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    static_assert(!Dash || P >= 2, "a dashpot is on an interior port");
    constexpr int PI = P - 1;  // interior ports; beta is port PI
    const auto pw = static_cast<std::size_t>(pw_);
    const auto iw = static_cast<std::size_t>(iw_);
    for (int i = 0; i < count; ++i) {
      const auto g = static_cast<std::size_t>(first) + static_cast<std::size_t>(i);
      double* const fn = flow_now_.data() + g * pw;
      double* const ff = flow_free_.data() + g * pw;
      const double* const fe = flow_end_.data() + g * pw;
      double* const ex = ext_.data() + g * pw;
      const double* const xr = ext != nullptr ? ext + static_cast<std::size_t>(i) * ext_stride : nullptr;
      bool has_ext = false;
      for (int a = 0; a < P; ++a) {
        fn[a] = fe[a];
        const double x = (xr != nullptr && a < PI) ? xr[a] : 0.0;
        ex[a] = x;
        has_ext = has_ext || x != 0.0;
      }
      if (asleep != nullptr && asleep[g] != 0) {
        if (has_ext) {
          wake(g, asleep);  // the state is at rest: the step runs from it
        } else {
          for (int a = 0; a < P; ++a) ff[a] = 0.0;
          fresh_[g] = 0;
          CBString<T>::hybrid_terms(bd_[g], PI, psi_.data() + g * iw, ex, ff, fn, ftilde_.data() + g * iw);
          if constexpr (Dash) {
            const int d = dash_of(i);
            if (d >= 0) dashpot_terms<P>(g, d);
          }
          done(i, bd_[g]);
          continue;
        }
      }
      if (kFused<P> && !Full && !has_ext && fresh_[g] != 0) {
        const double* const pre = next_free_.data() + g * pw;
        for (int a = 0; a < P; ++a) ff[a] = fn[a] + pre[a];
      } else {
        const auto off = static_cast<std::size_t>(offset_[g]);
        const auto n = static_cast<std::size_t>(offset_[g + 1]) - off;
        const T* const b = block(g);
        const T* wp[P];
        T e[P];
        double out[P];
        for (int a = 0; a < P; ++a) {
          wp[a] = b + column_at(P, kW0 + a);
          e[a] = static_cast<T>(ex[a]);
        }
        if (!has_ext)
          kernels::free_modes<T, P, false, false>(
              n, dv_.data() + off, b + column_at(P, kQ), b + column_at(P, kV), b + column_at(P, kNdk),
              b + column_at(P, kNcq), b + column_at(P, kY0), wp, e, h_[g], out, Blocks<P>{});
        else if (finite_efforts<P>(e)) [[likely]]
          kernels::free_modes<T, P, true, false>(n, dv_.data() + off, b + column_at(P, kQ),
                                                 b + column_at(P, kV), b + column_at(P, kNdk),
                                                 b + column_at(P, kNcq), b + column_at(P, kY0), wp, e, h_[g],
                                                 out, Blocks<P>{}, inert_chunk_zero<P>(g));
        else
          free_own_modes<P>(g, wp, e, out);  // the bank's form: the padding never meets the effort
        for (int a = 0; a < P; ++a) ff[a] = fn[a] + out[a];
      }
      CBString<T>::hybrid_terms(bd_[g], PI, psi_.data() + g * iw, ex, ff, fn, ftilde_.data() + g * iw);
      if constexpr (Dash) {
        const int d = dash_of(i);
        if (d >= 0) dashpot_terms<P>(g, d);
      }
      done(i, bd_[g]);
    }
  }

  /// Apply pass of the segments [first, first + count), each with P ports: the interior
  /// efforts of segment first + i at eff + i eff_stride (P - 1 values; nullptr: none) and its
  /// boundary velocity change delta_of(i) (beta effort CBString::beta_effort; delta_of is
  /// called once per segment, in order, before the segment's update: a Cluster computes the
  /// string's reaction there), then the mode update: what CBString::apply_modes<Audit> does
  /// for each of them, bit for bit (under flush-to-zero, up to the sign of zero), with the
  /// bank's audit written as apply<true> writes it.
  /// The boundary itself is not advanced (the Cluster moves it onto the host's end-of-step
  /// velocity).
  ///
  /// Without Audit and with one to three ports (kFused), one fused pass per segment
  /// (kernels::step_modes) also computes the next step's free sums, which the next free_run
  /// takes if nothing touched the bank in between; with four ports the bank's apply
  /// kernel runs on the padded segment, reading the dv this step's free_run stored. A segment
  /// whose efforts (or, fused, external efforts) are not all finite in T runs on its own modes
  /// instead ("Non-finite efforts" above).
  /// With Audit it makes exactly the bank's call on the unpadded modes, reading the dv that
  /// this step's free_run<P, true> stored: the dissipation is one double sum over the modes in
  /// order, which a vectorized loop may evaluate unfused (llvm.fmuladd may or may not fuse)
  /// where a bank's scalar tail fuses, so the modes a bank puts in its tail stay there. Per
  /// mode and per lane the forms agree (tests/cpp/test_string_layout.cpp checks bitwise).
  ///
  /// asleep as in free_run. The banks must have sleep disabled (a Cluster locks string banks):
  /// the quiet test of a bank with sleep enabled is not run here.
  template <int P, bool Audit, class Delta>
  void apply_run(int first, int count, const double* eff, std::size_t eff_stride, Delta&& delta_of,
                 std::uint8_t* asleep) noexcept PM_NONBLOCKING {
    static_assert(P >= 1 && P <= kMaxPorts, "the fused kernels take up to four ports");
    constexpr int PI = P - 1;
    const auto pw = static_cast<std::size_t>(pw_);
    for (int i = 0; i < count; ++i) {
      const auto g = static_cast<std::size_t>(first) + static_cast<std::size_t>(i);
      const CBBoundary& bd = bd_[g];
      double* const ef = eff_.data() + g * pw;
      double* const fe = flow_end_.data() + g * pw;
      const double* const ex = ext_.data() + g * pw;
      const double* const er = eff != nullptr ? eff + static_cast<std::size_t>(i) * eff_stride : nullptr;
      const double delta = delta_of(i);
      bool has_e = false;
      for (int a = 0; a < P; ++a) {
        const double x = a < PI ? (er != nullptr ? er[a] : 0.0) : CBString<T>::beta_effort(bd, delta);
        ef[a] = x;
        has_e = has_e || x != 0.0;
      }
      if (asleep != nullptr && asleep[g] != 0) {
        if (!has_e) {
          if constexpr (Audit) bank_[g]->audit_ = BankStepAudit{};
          fresh_[g] = 0;
          continue;
        }
        wake(g, asleep);
      }
      const auto off = static_cast<std::size_t>(offset_[g]);
      T* const b = block(g);
      const T* wp[P];
      T e[P];
      for (int a = 0; a < P; ++a) {
        wp[a] = b + column_at(P, kW0 + a);
        e[a] = static_cast<T>(ef[a]);
      }
      if constexpr (Audit) {
        // The bank's audited kernel on blocked columns (its stride given at run time): the one
        // copy the bank's own apply<true> calls too.
        const auto n = static_cast<std::size_t>(modes_[g]);
        double out[P];
        const kernels::Blocked<> blocked{block_stride(P)};
        const double diss =
            has_e ? kernels::apply_modes_audited<T, P, true>(n, b + column_at(P, kQ), b + column_at(P, kV),
                                                             dv_.data() + off, b + column_at(P, kY0),
                                                             diss_.data() + off, wp, e, h_[g], out, blocked)
                  : kernels::apply_modes_audited<T, P, false>(n, b + column_at(P, kQ), b + column_at(P, kV),
                                                              dv_.data() + off, b + column_at(P, kY0),
                                                              diss_.data() + off, wp, e, h_[g], out, blocked);
        for (int a = 0; a < P; ++a) fe[a] = out[a];
        bank_[g]->audit_ = ModalBank<T>::step_audit(P, bd.T, ex, ef, flow_now_.data() + g * pw,
                                                    flow_free_.data() + g * pw, fe, diss);
        fresh_[g] = 0;
      } else if constexpr (!kFused<P>) {
        // Four ports: the bank's apply kernel on the padded segment, reading the dv
        // this step's free_run stored.
        const auto n = static_cast<std::size_t>(offset_[g + 1]) - off;
        double out[P];
        if (!has_e)
          kernels::apply_modes<T, P, false, false, false>(
              n, b + column_at(P, kQ), b + column_at(P, kV), dv_.data() + off, b + column_at(P, kY0),
              diss_.data() + off, wp, e, h_[g], out, Blocks<P>{}, inert_chunk_zero<P>(g));
        else if (finite_efforts<P>(e)) [[likely]]
          kernels::apply_modes<T, P, true, false, false>(
              n, b + column_at(P, kQ), b + column_at(P, kV), dv_.data() + off, b + column_at(P, kY0),
              diss_.data() + off, wp, e, h_[g], out, Blocks<P>{}, inert_chunk_zero<P>(g));
        else
          apply_own_modes<P>(g, wp, e, out);  // the bank's form: the padding never meets the effort
        for (int a = 0; a < P; ++a) fe[a] = out[a];
        fresh_[g] = 0;
      } else {
        const auto n = static_cast<std::size_t>(offset_[g + 1]) - off;
        T x[P];
        bool has_x = false;
        for (int a = 0; a < P; ++a) {
          x[a] = static_cast<T>(ex[a]);
          has_x = has_x || ex[a] != 0.0;
        }
        double* const pre = next_free_.data() + g * pw;
        T* const qs = b + column_at(P, kQ);
        T* const vs = b + column_at(P, kV);
        const T* const ndks = b + column_at(P, kNdk);
        const T* const ncqs = b + column_at(P, kNcq);
        const T* const y0s = b + column_at(P, kY0);
        constexpr Blocks<P> blocks{};
        // x and e are zero where there is no effort, so they are checked whole. Both halves
        // are needed: this kernel applies x as well as e, and a non-finite x need not reach e
        // (on a string with no host the beta effort stays finite, its boundary velocity change
        // being zero: tests/cpp/test_string_layout.cpp, [nonfinite], Hosts::even).
        if (!finite_efforts<P>(x) || !finite_efforts<P>(e)) [[unlikely]] {
          step_own_modes<P>(g, has_x, has_e, wp, x, e, fe, pre);  // the bank's form, as in free_run
        } else {
          const T z = inert_chunk_zero<P>(g);
          if (has_x) {
            if (has_e)
              kernels::step_modes<T, P, true, true, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                           pre, blocks, z);
            else
              kernels::step_modes<T, P, true, false, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                            pre, blocks, z);
          } else {
            if (has_e)
              kernels::step_modes<T, P, false, true, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                            pre, blocks, z);
            else
              kernels::step_modes<T, P, false, false, false>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], fe,
                                                             pre, blocks, z);
          }
        }
        fresh_[g] = 1;
      }
    }
  }

 private:
  friend class CBString<T>;

  // A sum of arena byte counts that stops (ok false) once a count, a product of counts, a
  // byte count or the sum would pass the limit (as Cluster's).
  struct ByteSum {
    std::size_t limit = 0;
    std::size_t total = 0;
    bool ok = true;
    template <class U>
    constexpr void add(std::size_t a, std::size_t b = 1, std::size_t times = 1) noexcept {
      if (!ok || (b != 0 && a > limit / b) || a * b > (limit - (Arena::kAlign - 1)) / sizeof(U)) {
        ok = false;
        return;
      }
      const std::size_t block = Arena::bytes_for<U>(a * b);
      if (block != 0 && times > (limit - total) / block) {
        ok = false;
        return;
      }
      total += times * block;
    }
  };

  static constexpr int interior_width(int ports) noexcept { return ports > 1 ? ports - 1 : 1; }

  /// Elements every segment's first block is aligned to: Arena::kAlign bytes.
  static constexpr std::size_t kBlockAlign = Arena::kAlign / sizeof(T);
  /// P-port segments' block addressing in the kernels (mode_kernels.hpp), the stride known.
  template <int P>
  using Blocks = kernels::Blocked<block_stride(P)>;
  /// Column c's offset in a block of a segment with `ports` ports.
  static constexpr std::size_t column_at(int ports, int c) noexcept {
    return block_modes(ports) * static_cast<std::size_t>(c);
  }
  /// Segment g's first block.
  [[nodiscard]] T* block(std::size_t g) const noexcept { return hot_.data() + hot_off_[g]; }

  /// The zero the padded kernels add to every lane of the sums an inert chunk's +0 products reach
  /// (mode_kernels.hpp, "Padding"): +0 where segment g's slots are an odd multiple of four (a three-
  /// or four-port segment stored one inert chunk short of kSegmentAlign's padding), else -0, which
  /// changes nothing (a constant for one or two ports, whose chunk is kSegmentAlign slots).
  template <int P>
  [[nodiscard]] T inert_chunk_zero(std::size_t g) const noexcept {
    if constexpr (block_modes(P) == static_cast<std::size_t>(kSegmentAlign))
      return -T(0);
    else
      return (offset_[g + 1] - offset_[g]) % kSegmentAlign != 0 ? T(0) : -T(0);
  }

  /// Slots the capacity needs at most: every segment padded by up to kSegmentAlign - 1. In
  /// 64 bits; capacity_fits keeps it within int.
  static constexpr long long slot_capacity(const Capacity& c) noexcept {
    return static_cast<long long>(c.modes) + static_cast<long long>(c.strings) * (kSegmentAlign - 1);
  }

  /// Elements of the block store the capacity needs at most (for a capacity whose slot count
  /// capacity_fits keeps within int): block_columns(c.ports) per slot (a segment's padded slots
  /// are whole blocks, block_columns(ports) elements per slot, fewer for fewer ports), and every
  /// segment's first block aligned to kBlockAlign. In 64 bits.
  static constexpr std::uint64_t hot_capacity(const Capacity& c) noexcept {
    return static_cast<std::uint64_t>(slot_capacity(c)) * static_cast<std::uint64_t>(block_columns(c.ports)) +
           static_cast<std::uint64_t>(c.strings) * (kBlockAlign - 1);
  }

  // Everything init carves for capacity c, in its order, counted against size_max.
  static constexpr ByteSum storage_bytes(const Capacity& c, std::size_t size_max) noexcept {
    ByteSum s{size_max, 0, size_max >= Arena::kAlign};
    if (c.strings < 0 || c.modes < 0 || c.ports < 1 || c.ports > kMaxPorts ||
        slot_capacity(c) > std::numeric_limits<int>::max() - kSegmentAlign) {
      s.ok = false;
      return s;
    }
    if (hot_capacity(c) > size_max) {
      s.ok = false;
      return s;
    }
    const auto slots = static_cast<std::size_t>(slot_capacity(c));
    const auto S = static_cast<std::size_t>(c.strings);
    const auto pw = static_cast<std::size_t>(c.ports);
    const auto iw = static_cast<std::size_t>(interior_width(c.ports));
    s.template add<T>(static_cast<std::size_t>(hot_capacity(c)));  // the blocks
    s.template add<T>(slots, 1, 4);                                // dv, mass, stiff, diss
    s.template add<double>(S, pw * pw);                            // Y0 (pw^2 cannot overflow: pw <= 4)
    s.template add<double>(S, pw, 7);  // flow_now, flow_free, flow_end, ext, eff, quiet, next_free
    s.template add<std::uint8_t>(S);   // fresh
    s.template add<double>(S, iw, 3);  // psi, G, ftilde
    s.template add<CBBoundary>(S);
    s.template add<int>(S + 1);      // offsets
    s.template add<int>(S, 1, 2);    // modes, ports
    s.template add<std::size_t>(S);  // block offsets
    s.template add<T>(S);            // h
    s.template add<ModalBank<T>*>(S);
    s.template add<CBDashpot>(S);
    return s;
  }

  /// A new segment for `modes` modes with `ports` ports (the next slots, padded, and the next
  /// blocks): its index, or -1 if the layout is not initialized, full (segments or modes), or
  /// ports is outside [1, ports()].
  int carve(int modes, int ports) noexcept {
    if (!initialized_ || modes < 1 || ports < 1 || ports > pw_ || n_seg_ >= cap_.strings ||
        modes > cap_.modes - modes_used_)
      return -1;
    const auto g = static_cast<std::size_t>(n_seg_);
    const int chunk = static_cast<int>(block_modes(ports));
    const int padded = (modes + chunk - 1) / chunk * chunk;
    // The blocks: within the store by hot_capacity's count (a check that cannot fail).
    const std::size_t first = (hot_used_ + kBlockAlign - 1) / kBlockAlign * kBlockAlign;
    const std::size_t size = static_cast<std::size_t>(padded) / block_modes(ports) * block_stride(ports);
    if (first > hot_.size() || size > hot_.size() - first) return -1;
    hot_off_[g] = first;
    hot_used_ = first + size;
    // Every slot's negated coefficients -0, the negation of an inert slot's zero coefficients
    // (mode_kernels.hpp, "Signs"; ndk and ncq are adjacent in a block); the bank's init writes its
    // modes' own.
    const std::size_t L = block_modes(ports);
    for (std::size_t b = first; b < first + size; b += block_stride(ports))
      for (std::size_t k = 0; k < 2 * L; ++k) hot_[b + column_at(ports, kNdk) + k] = -T(0);
    offset_[g + 1] = offset_[g] + padded;
    modes_[g] = modes;
    ports_[g] = ports;
    modes_used_ += modes;
    return n_seg_++;
  }

  /// The bank storage of segment g: its block columns (over its blocks, with their stride), its
  /// modes' slots of the other columns (unpadded) and its port rows.
  typename ModalBank<T>::Storage bank_storage(int seg) noexcept {
    const auto g = static_cast<std::size_t>(seg);
    const auto off = static_cast<std::size_t>(offset_[g]);
    const auto n = static_cast<std::size_t>(modes_[g]);
    const auto pw = static_cast<std::size_t>(pw_);
    const std::size_t stride = block_stride(ports_[g]);
    const std::span<T> blocks(block(g),
                              static_cast<std::size_t>(segment_slots(seg)) / block_modes(ports_[g]) * stride);
    typename ModalBank<T>::Storage s;
    s.block_stride = stride;
    const int P = ports_[g];
    s.q = blocks.subspan(column_at(P, kQ));
    s.v = blocks.subspan(column_at(P, kV));
    s.ndk = blocks.subspan(column_at(P, kNdk));
    s.ncq = blocks.subspan(column_at(P, kNcq));
    s.y0 = blocks.subspan(column_at(P, kY0));
    for (int a = 0; a < P; ++a) s.w[a] = blocks.subspan(column_at(P, kW0 + a));
    s.dv = dv_.subspan(off, n);
    s.mass = mass_.subspan(off, n);
    s.stiff = stiff_.subspan(off, n);
    s.diss = diss_.subspan(off, n);
    s.Y0 = Y0_.subspan(g * pw * pw, pw * pw);
    s.flow_now = flow_now_.subspan(g * pw, pw);
    s.flow_free = flow_free_.subspan(g * pw, pw);
    s.flow_end = flow_end_.subspan(g * pw, pw);
    s.ext = ext_.subspan(g * pw, pw);
    s.eff = eff_.subspan(g * pw, pw);
    s.quiet = quiet_.subspan(g * pw, pw);
    s.fresh = &fresh_[g];
    return s;
  }

  /// Wake segment g's sleeping bank on an effort, as ModalBank does.
  void wake(std::size_t g, std::uint8_t* asleep) noexcept PM_NONBLOCKING {
    asleep[g] = 0;
    if (bank_[g] != nullptr) bank_[g]->wake();
  }

  /// The free terms of segment g's dashpot on port d (0 <= d < P - 1, the port free_run's caller
  /// names), after the segment's hybrid terms: what CBString::hybrid_free adds for an engaged
  /// dashpot (CBString::dashpot_free), from the layout's rows (psi, ftilde, the start flow at d,
  /// and the bank's Y0 row d, whose stride is the segment's port count P, as the bank's:
  /// ModalBank::Y0_row) and the segment's dashpot record, whose c and port it does not read.
  template <int P>
  void dashpot_terms(std::size_t g, int d) noexcept PM_NONBLOCKING {
    const auto pw = static_cast<std::size_t>(pw_);
    const auto iw = static_cast<std::size_t>(iw_);
    const auto du = static_cast<std::size_t>(d);
    const double* const y_d = Y0_.data() + g * pw * pw + du * static_cast<std::size_t>(P);
    CBString<T>::dashpot_free(bd_[g], dash_[g], d, P - 1, psi_.data() + g * iw, y_d, flow_now_[g * pw + du],
                              ftilde_.data() + g * iw);
  }

  // ---- a step with a non-finite effort ("Non-finite efforts" above): the kernel on the
  // segment's own modes with the scalar tail, as the bank runs it (same function, same lanes),
  // so the padding never meets the effort. Out of line: a finite step never runs it.

  /// Whether every effort a kernel would apply is finite in T (a double effort beyond T's
  /// range is infinite once cast).
  template <int P>
  static bool finite_efforts(const T (&e)[P]) noexcept PM_NONBLOCKING {
    bool finite = true;
    for (int a = 0; a < P; ++a) finite = finite && std::isfinite(e[a]);
    return finite;
  }

  /// free_run's kernel for segment g with external efforts e not all finite.
  template <int P>
  PM_NOINLINE void free_own_modes(std::size_t g, const T* const* wp, const T* e,
                                  double* out) noexcept PM_NONBLOCKING {
    const auto off = static_cast<std::size_t>(offset_[g]);
    const T* const b = block(g);
    kernels::free_modes<T, P, true, true>(static_cast<std::size_t>(modes_[g]), dv_.data() + off,
                                          b + column_at(P, kQ), b + column_at(P, kV), b + column_at(P, kNdk),
                                          b + column_at(P, kNcq), b + column_at(P, kY0), wp, e, h_[g], out,
                                          Blocks<P>{});
  }

  /// apply_run's two-pass kernel (four ports) for segment g with efforts e not all
  /// finite.
  template <int P>
  PM_NOINLINE void apply_own_modes(std::size_t g, const T* const* wp, const T* e,
                                   double* out) noexcept PM_NONBLOCKING {
    const auto off = static_cast<std::size_t>(offset_[g]);
    T* const b = block(g);
    kernels::apply_modes<T, P, true, false, true>(
        static_cast<std::size_t>(modes_[g]), b + column_at(P, kQ), b + column_at(P, kV), dv_.data() + off,
        b + column_at(P, kY0), diss_.data() + off, wp, e, h_[g], out, Blocks<P>{});
  }

  /// apply_run's fused kernel (one to three ports) for segment g when its external efforts x or
  /// its efforts e are not all finite; out_next over the own modes equals the padded sums
  /// (each inert slot adds an exact zero; under flush-to-zero, up to the sign of zero), so
  /// the next free_run may take it.
  template <int P>
  PM_NOINLINE void step_own_modes(std::size_t g, bool has_x, bool has_e, const T* const* wp, const T* x,
                                  const T* e, double* out_end, double* out_next) noexcept PM_NONBLOCKING {
    const auto n = static_cast<std::size_t>(modes_[g]);
    T* const b = block(g);
    T* const qs = b + column_at(P, kQ);
    T* const vs = b + column_at(P, kV);
    const T* const ndks = b + column_at(P, kNdk);
    const T* const ncqs = b + column_at(P, kNcq);
    const T* const y0s = b + column_at(P, kY0);
    constexpr Blocks<P> blocks{};
    // A non-finite effort is nonzero, so has_x or has_e holds.
    if (has_x && has_e)
      kernels::step_modes<T, P, true, true, true>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], out_end,
                                                  out_next, blocks);
    else if (has_x)
      kernels::step_modes<T, P, true, false, true>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], out_end,
                                                   out_next, blocks);
    else
      kernels::step_modes<T, P, false, true, true>(n, qs, vs, ndks, ncqs, y0s, wp, x, e, h_[g], out_end,
                                                   out_next, blocks);
  }

  void reset_uninitialized() noexcept {
    initialized_ = false;
    cap_ = Capacity{0, 0, 1};
    pw_ = 1;
    iw_ = 1;
    n_seg_ = 0;
    modes_used_ = 0;
    hot_used_ = 0;
    std::span<T>* const columns[] = {&hot_, &dv_, &mass_, &stiff_, &diss_, &h_};
    for (std::span<T>* col : columns) *col = {};
    hot_off_ = {};
    std::span<double>* const doubles[] = {&Y0_,    &flow_now_,  &flow_free_, &flow_end_, &ext_,   &eff_,
                                          &quiet_, &next_free_, &psi_,       &G_,        &ftilde_};
    for (std::span<double>* d : doubles) *d = {};
    fresh_ = {};
    bd_ = {};
    dash_ = {};
    offset_ = {};
    modes_ = {};
    ports_ = {};
    bank_ = {};
  }

  bool initialized_ = false;
  Capacity cap_{0, 0, 1};
  int pw_ = 1;  // port row stride
  int iw_ = 1;  // interior row stride
  int n_seg_ = 0;
  int modes_used_ = 0;
  /// The blocks (q, v, ndk, ncq, y0 and the weights of each chunk of block_modes(P) slots), segment g's
  /// from hot_off_[g], and the elements carved so far.
  std::span<T> hot_;
  std::span<std::size_t> hot_off_;
  std::size_t hot_used_ = 0;
  /// The columns outside the blocks, at the segments' slots.
  std::span<T> dv_, mass_, stiff_, diss_;
  std::span<double> Y0_, flow_now_, flow_free_, flow_end_, ext_, eff_, quiet_;
  /// Per segment: the next step's free sums from the last fused apply, and whether they still
  /// hold (cleared by any change through the bank: ModalBank::Storage::fresh).
  std::span<double> next_free_;
  std::span<std::uint8_t> fresh_;
  std::span<double> psi_, G_, ftilde_;
  std::span<CBBoundary> bd_;
  std::span<int> offset_, modes_, ports_;
  std::span<T> h_;
  std::span<ModalBank<T>*> bank_;
  /// Per segment: the string's dashpot record (CBString::dash_ points here), so that a run's
  /// dashpot terms read neighbouring records rather than every string object. Last, here and
  /// in the arena, so that it moves none of the members the runs without a dashpot read.
  std::span<CBDashpot> dash_;
};

template <class T>
Status CBString<T>::init(StringLayout<T>& layout, int modes, int interior_ports, double fs_hz) noexcept {
  reset_storage();
  // Validate everything before carving, so a refused init consumes no segment. The bank's
  // init with no ports leaves it uninitialized without touching any storage.
  const bool interior_ok = interior_ports >= 0 && interior_ports <= kMaxInterior;
  if (!interior_ok || modes < 1 || !(fs_hz > 0.0) || !std::isfinite(fs_hz) || !layout.initialized() ||
      interior_ports + 1 > layout.ports()) {
    (void)bank_.init(typename ModalBank<T>::Storage{}, 0, 0, fs_hz);
    return Status::invalid_argument;
  }
  const int g = layout.carve(modes, interior_ports + 1);
  if (g < 0) {
    (void)bank_.init(typename ModalBank<T>::Storage{}, 0, 0, fs_hz);
    return Status::out_of_memory;
  }
  if (Status s = bank_.init(layout.bank_storage(g), modes, interior_ports + 1, fs_hz); s != Status::ok)
    return s;
  const auto gu = static_cast<std::size_t>(g);
  const auto iw = static_cast<std::size_t>(layout.iw_);
  psi_ = layout.psi_.subspan(gu * iw, iw);
  G_ = layout.G_.subspan(gu * iw, iw);
  ftilde_ = layout.ftilde_.subspan(gu * iw, iw);
  for (double* row : {psi_.data(), G_.data(), ftilde_.data()})
    for (std::size_t i = 0; i < iw; ++i) row[i] = 0.0;
  bd_ = &layout.bd_[gu];
  dash_ = &layout.dash_[gu];                           // no dashpot (finish_init)
  layout.h_[gu] = static_cast<T>(0.5 * bank_.step());  // the bank's own half step, rounded alike
  layout.bank_[gu] = &bank_;
  layout_ = &layout;
  segment_ = g;
  finish_init(interior_ports, fs_hz);
  return Status::ok;
}

}  // namespace pm
