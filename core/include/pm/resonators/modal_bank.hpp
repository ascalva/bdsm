#pragma once
// ModalBank: a resonator made of independent damped modes with weighted ports.
// ADR-0001 sections 1, 2 and 8.
//
// Per step:  free_pass(ext)  -> flow_now(p), flow_free(p)
//            apply(e)         -> state advances, flow_end(p)
// with f+ = flow_free + Y0 e exactly. State is physical (q, v) per mode, advanced in
// the decay-separated delta form of mode_design.hpp.
//
// Sleep and wake (ADR-0001 section 8): a bank with sleep enabled zeroes its state and
// sleeps once, for at least the hold time, its energy has stayed below the sleep energy
// and every port effort at or below that port's quiet threshold. The discarded energy
// is reported. A sleeping bank reports zero flows, keeps its Y0, and wakes on any
// nonzero effort (a known external effort in free_pass or a solved one in apply); that
// step is computed exactly like a step of an awake bank at rest, so no effort is ever
// dropped. A Cluster locks sleep on banks whose sleep its audit cannot follow exactly.
//
// Memory is struct-of-arrays from an Arena, or storage the caller provides (init(Storage):
// StringLayout lays many strings' banks out in one contiguous store); the per-sample functions
// never allocate. Each per-mode column is a ModeColumn (mode_column.hpp): every per-mode access
// outside the mode kernels goes through its strided addressing (ADR-0003 6.3), so a StringLayout
// string, whose q, v, ndk, ncq, y0 and weights are stored in blocks, keeps every per-bank function
// below working; the kernels take the columns' base pointers and the blocks' addressing
// (mode_kernels.hpp: contiguous on an arena bank, Blocked on a layout string's). Two sums over a
// layout string's modes outside the kernels read its blocks chunk-wise, in the contiguous forms'
// order: prepare()'s Y0 run by run (with_mode_runs) and recompute_flows' dots lane vector by lane
// vector (column_dot). The others read mode by mode through the addressing, among them energy()
// and port_displacement() (AnyModes), CBString::prepare()'s coupled mass (mass(n), weight(b, n))
// and the A6 group's sums in cluster_substep.hpp (with_modes; its fused_idle pass takes the
// blocks' addressing, as the kernels do).
//
// One-port elements (ADR-0002 5.3, 5.7): an arena bank may also hold a sparse list of
// synthetic modes, each with weight 1 on one port and 0 on every other (the bridge's high-band
// Kelvin-Voigt elements). An element is a mode like any other, advanced by the same delta-form
// update with the port's effort, so it adds its y0 to Y0(g, g), its velocity to port g's flows
// and its q to the port's displacement, its energy to energy() and its losses to the audit.
// Its losses are booked through its drive u = sqrt(c) vbar (c its realized damping, vbar its
// step-mean velocity, in double): D = T u^2, so the audit's element_dissipated and whatever
// consumes the drives (the FDN, ADR-0002 5.5) see the same numbers to the bit. The list costs
// O(elements) per step instead of the dense kernels' O(elements x ports).
//
// The decay coefficients are stored negated, ncq = -c_q and ndk = -delta (the elements' too), so
// that every kernel computes the free increment as fmadd(ncq, q + h v, ndk v) with no negation
// of a result for a compiler to fold, and the sign of an exactly zero increment is the source's in
// every build (mode_kernels.hpp, "Signs"). A mode or element whose coefficients are zero, set so or
// never set, holds -0 there. c_q(n) and delta(n) read them back as set.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "pm/config.hpp"
#include "pm/fp.hpp"
#include "pm/resonators/mode_column.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/mode_kernels.hpp"
#include "pm/rt/arena.hpp"
#include "pm/simd/simd.hpp"

namespace pm {

/// Per-step energy bookkeeping of one bank (filled by apply<true>).
struct BankStepAudit {
  double dissipated = 0.0;  ///< T * sum damping * vbar^2 over modes, plus element_dissipated
  double port_work = 0.0;   ///< T * sum_p e_p * fbar_p, all efforts (external + solved)
  double ext_work = 0.0;    ///< the external-effort part of port_work
  /// T * sum_p |e_p| * max|f_p|, plus T |e_g| max(|v|, |v_free|, |v+|) per one-port element:
  /// the scale rounding acts on
  double gross_work = 0.0;
  double discarded = 0.0;  ///< energy zeroed by going to sleep this step
  /// The one-port elements' part of `dissipated`: T * sum_i u_i^2 over the element drives
  /// u_i = sqrt(c_i) vbar_i, summed in element order as s = fmadd(u_i, u_i, s), then times T.
  double element_dissipated = 0.0;
};

template <class T>
class StringLayout;
template <class T>
class Cluster;

template <class T>
class ModalBank {
 public:
  static constexpr int kMaxPorts = 32;  // a two-axis bridge: 16 segments x (vertical, horizontal)

  ModalBank() noexcept = default;
  ModalBank(const ModalBank&) = delete;
  ModalBank& operator=(const ModalBank&) = delete;

  /// Most one-port elements an arena bank takes.
  static constexpr int kMaxElements = 256;

  static std::size_t required_bytes(int modes, int ports, int elements = 0) noexcept {
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    const auto e = static_cast<std::size_t>(elements > 0 ? elements : 0);
    std::size_t b = 9 * Arena::bytes_for<T>(n) + p * Arena::bytes_for<T>(n) +
                    Arena::bytes_for<double>(p * p) + 6 * Arena::bytes_for<double>(p);
    if (e > 0) b += 8 * Arena::bytes_for<T>(e) + 2 * Arena::bytes_for<double>(e) + Arena::bytes_for<int>(e);
    return b;
  }

  /// Ports a bank whose columns are stored in blocks takes at most (Storage::block_stride): the
  /// fused kernels' range (mode_kernels.hpp); the generic path past it reads contiguous columns.
  static constexpr int kMaxBlockPorts = 4;
  /// Modes per block of a bank with `ports` ports (1 to kMaxBlockPorts) in blocks: the fused
  /// kernels' chunk (kernels::lanes_for), so that a block is a chunk and the kernels' scalar tail
  /// lies in one block.
  static constexpr std::size_t block_modes(int ports) noexcept { return ports <= 2 ? 8 : 4; }

  /// Storage a caller provides for init(const Storage&, ...) instead of an arena. With
  /// block_stride 0 (the default) every mode span is contiguous. Otherwise the block columns q, v,
  /// ndk, ncq, y0 and w[a] (for every port a) hold their modes in chunks of block_modes(ports),
  /// block_stride elements apart (mode_column.hpp), each span covering ModeColumn<T>::extent(modes,
  /// block_stride, block_modes(ports)) elements at least, and the bank has at most
  /// kMaxBlockPorts ports (StringLayout carves one per string from its blocks, ADR-0003 6.3).
  /// dv, mass, stiff and diss are contiguous, at least `modes` elements each; Y0 holds at least
  /// ports^2 and each port span at least `ports`. The bank uses those elements and never touches
  /// the others (a block's other columns, its padding).
  /// `fresh` (nullable): a flag the bank clears whenever its state, coefficients or weights
  /// change through any of its own functions (StringLayout keeps there whether the next free
  /// pass it precomputed still holds).
  struct Storage {
    std::span<T> q, v, dv, ndk, ncq, y0, mass, stiff, diss;  // ndk, ncq: -delta, -c_q
    std::span<T> w[kMaxPorts];
    std::span<double> Y0, flow_now, flow_free, flow_end, ext, eff, quiet;
    std::uint8_t* fresh = nullptr;
    std::size_t block_stride = 0;
  };

  /// Carve the bank from the arena. Also resets every sleep setting and state (sleep
  /// disabled, unlocked, awake), so a re-initialized bank starts fresh. The sample rate
  /// fs_hz must be finite and positive.
  ///
  /// The bank is initialized() only once init has returned ok. Every failure
  /// (invalid_argument, returned before the arena is touched, or out_of_memory) leaves it
  /// uninitialized, also when an earlier init had succeeded: no modes, no ports, no
  /// storage. set_sleep and set_quiet_effort then return not_ready, Cluster::add_bank
  /// refuses the bank, a Cluster that already holds it returns not_ready from its next
  /// prepare(), prepare() does nothing, and free_pass, apply and control_tick touch no
  /// memory.
  ///
  /// `elements` (0 to kMaxElements) one-port elements follow the modes (set_element); each
  /// starts as a unit mass on port 0 with no spring, no damping, no y0 and no state, which
  /// adds nothing to any flow or to Y0 until set_element configures it.
  Status init(Arena& arena, int modes, int ports, double fs_hz, int elements = 0) noexcept {
    reset_uninitialized();
    if (!init_args_ok(modes, ports, fs_hz) || elements < 0 || elements > kMaxElements)
      return Status::invalid_argument;
    set_rate(fs_hz);
    if (elements > 0) {
      const auto e = static_cast<std::size_t>(elements);
      eq_ = arena.alloc<T>(e);
      ev_ = arena.alloc<T>(e);
      edv_ = arena.alloc<T>(e);
      endk_ = arena.alloc<T>(e);
      encq_ = arena.alloc<T>(e);
      ey0_ = arena.alloc<T>(e);
      emass_ = arena.alloc<T>(e);
      estiff_ = arena.alloc<T>(e);
      egain_ = arena.alloc<double>(e);
      eu_ = arena.alloc<double>(e);
      eport_ = arena.alloc<int>(e);
    }
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    ModeColumn<T>* const columns[] = {&q_, &v_, &dv_, &ndk_, &ncq_, &y0_, &mass_, &stiff_, &diss_};
    for (ModeColumn<T>* c : columns) *c = ModeColumn<T>(arena.alloc<T>(n));
    for (std::size_t i = 0; i < p; ++i) w_[i] = ModeColumn<T>(arena.alloc<T>(n));
    contiguous_ = true;
    Y0_ = arena.alloc<double>(p * p);
    flow_now_ = arena.alloc<double>(p);
    flow_free_ = arena.alloc<double>(p);
    flow_end_ = arena.alloc<double>(p);
    ext_ = arena.alloc<double>(p);
    eff_ = arena.alloc<double>(p);
    quiet_ = arena.alloc<double>(p);
    if (arena.failed()) {
      reset_uninitialized();
      return Status::out_of_memory;
    }
    ne_ = elements;
    for (T& m : emass_) m = T(1);
    for (T& x : endk_) x = -T(0);  // the negation of zero coefficients
    for (T& x : encq_) x = -T(0);
    finish_init(modes, ports);
    return Status::ok;
  }

  /// Bind the bank to caller-provided storage (Storage) and initialize it there: the same
  /// bank as init(Arena&, ...) gives, with every array zeroed, the modal masses 1 and the negated
  /// coefficient columns -0, so it runs bit for bit as an arena bank. Fails with invalid_argument,
  /// touching nothing, for the arguments init(Arena&, ...) refuses or a span shorter than Storage
  /// asks for; every failure leaves the bank uninitialized.
  Status init(const Storage& s, int modes, int ports, double fs_hz) noexcept {
    reset_uninitialized();
    if (!init_args_ok(modes, ports, fs_hz)) return Status::invalid_argument;
    const auto n = static_cast<std::size_t>(modes);
    const auto p = static_cast<std::size_t>(ports);
    // In blocks: at most kMaxBlockPorts ports, a block of a chunk at least, and a gap a column
    // takes (so n modes' extent is within std::size_t).
    const bool blocked = s.block_stride != 0;
    const std::size_t chunk = blocked ? block_modes(ports) : kModeChunk;
    const std::size_t bs = blocked ? s.block_stride : chunk;
    if (blocked && (ports > kMaxBlockPorts || bs < chunk || bs - chunk > ModeColumn<T>::kMaxGap ||
                    (n - 1) / chunk > (std::numeric_limits<std::size_t>::max() - chunk) / bs))
      return Status::invalid_argument;
    const std::size_t extent = ModeColumn<T>::extent(n, bs, chunk);
    const std::span<T> mode_spans[] = {s.q, s.v, s.dv, s.ndk, s.ncq, s.y0, s.mass, s.stiff, s.diss};
    constexpr bool kBlockColumn[] = {true, true, false, true, true, true, false, false, false};
    for (std::size_t c = 0; c < std::size(mode_spans); ++c)
      if (mode_spans[c].size() < (kBlockColumn[c] ? extent : n)) return Status::invalid_argument;
    for (std::size_t a = 0; a < p; ++a)
      if (s.w[a].size() < extent) return Status::invalid_argument;
    const std::span<double> port_spans[] = {s.flow_now, s.flow_free, s.flow_end, s.ext, s.eff, s.quiet};
    for (const std::span<double>& r : port_spans)
      if (r.size() < p) return Status::invalid_argument;
    if (s.Y0.size() < p * p) return Status::invalid_argument;
    set_rate(fs_hz);
    ModeColumn<T>* const columns[] = {&q_, &v_, &dv_, &ndk_, &ncq_, &y0_, &mass_, &stiff_, &diss_};
    for (std::size_t c = 0; c < std::size(columns); ++c)
      *columns[c] = kBlockColumn[c] ? ModeColumn<T>(mode_spans[c].data(), bs, chunk)
                                    : ModeColumn<T>(mode_spans[c].first(n));
    for (std::size_t a = 0; a < p; ++a) w_[a] = ModeColumn<T>(s.w[a].data(), bs, chunk);
    contiguous_ = true;
    for (const ModeColumn<T>* c : columns) contiguous_ = contiguous_ && c->contiguous();
    for (std::size_t a = 0; a < p; ++a) contiguous_ = contiguous_ && w_[a].contiguous();
    Y0_ = s.Y0.first(p * p);
    flow_now_ = s.flow_now.first(p);
    flow_free_ = s.flow_free.first(p);
    flow_end_ = s.flow_end.first(p);
    ext_ = s.ext.first(p);
    eff_ = s.eff.first(p);
    quiet_ = s.quiet.first(p);
    // What an arena hands out zeroed.
    for (ModeColumn<T>* c : columns)
      for (std::size_t i = 0; i < n; ++i) (*c)[i] = T(0);
    for (std::size_t a = 0; a < p; ++a)
      for (std::size_t i = 0; i < n; ++i) w_[a][i] = T(0);
    std::span<double>* const doubles_used[] = {&Y0_,  &flow_now_, &flow_free_, &flow_end_,
                                               &ext_, &eff_,      &quiet_};
    for (std::span<double>* r : doubles_used)
      for (double& x : *r) x = 0.0;
    fresh_ = s.fresh;
    touch();
    finish_init(modes, ports);
    return Status::ok;
  }

  /// init() has succeeded: the bank has its modes, ports and storage.
  [[nodiscard]] bool initialized() const noexcept { return p_ > 0; }

  // ---------------------------------------------------------------- configuration

  /// Set mode n's coefficients (from mode_design). Call prepare() afterwards.
  void set_mode(int n, const ModeCoeffs& c) noexcept {
    const auto i = static_cast<std::size_t>(n);
    ndk_[i] = -static_cast<T>(c.delta);
    ncq_[i] = -static_cast<T>(c.c_q);
    y0_[i] = static_cast<T>(c.y0);
    mass_[i] = static_cast<T>(c.mass);
    stiff_[i] = static_cast<T>(c.stiffness);
    diss_[i] = static_cast<T>(c.damping * T_);
    prepared_ = false;
    ++coeffs_;
    edit();
  }

  /// Mode shape of mode n at port p (dimensionless for points; kg for Craig-Bampton beta ports).
  void set_weight(int port, int n, double w) noexcept {
    w_[static_cast<std::size_t>(port)][static_cast<std::size_t>(n)] = static_cast<T>(w);
    prepared_ = false;
    ++coeffs_;
    edit();
  }

  /// Configure one-port element i (0 <= i < elements()) on `port` with coefficients c (for
  /// the bridge's high band, design_bilinear_mode). Its state (q, v) is kept: a change of mass
  /// or stiffness changes its stored energy by element_energy() after minus before, which a
  /// caller books as parametric work (ADR-0002 5.5). Call prepare() afterwards (Y0 changes),
  /// and on a Cluster host Cluster::refresh_hosts() before the next step. invalid_argument,
  /// changing nothing, for a bad index or port, a mass that is not positive and finite, or a
  /// negative damping, stiffness or y0.
  Status set_element(int i, int port, const ModeCoeffs& c) noexcept {
    if (i < 0 || i >= ne_ || port < 0 || port >= p_) return Status::invalid_argument;
    if (!(c.mass > 0.0) || !std::isfinite(c.mass) || !(c.damping >= 0.0) || !std::isfinite(c.damping) ||
        !(c.stiffness >= 0.0) || !std::isfinite(c.stiffness) || !(c.y0 >= 0.0) || !std::isfinite(c.y0))
      return Status::invalid_argument;
    const auto k = static_cast<std::size_t>(i);
    eport_[k] = port;
    endk_[k] = -static_cast<T>(c.delta);
    encq_[k] = -static_cast<T>(c.c_q);
    ey0_[k] = static_cast<T>(c.y0);
    emass_[k] = static_cast<T>(c.mass);
    estiff_[k] = static_cast<T>(c.stiffness);
    egain_[k] = std::sqrt(c.damping);
    prepared_ = false;
    ++coeffs_;
    edit();
    return Status::ok;
  }

  /// Recompute Y0 and the cached start-of-step flows after configuration changes. Does
  /// nothing on a bank that is not initialized() (prepared() stays false).
  void prepare() noexcept {
    if (!initialized()) return;
    edit();
    const auto P = static_cast<std::size_t>(p_);
    const auto N = static_cast<std::size_t>(n_);
    for (std::size_t a = 0; a < P; ++a) {
      for (std::size_t b = a; b < P; ++b) {
        double s = 0.0;  // in mode order, run by run (with_mode_runs)
        with_mode_runs(N, [&](auto m, std::size_t i0, std::size_t i1) noexcept {
          for (std::size_t i = i0; i < i1; ++i)
            s = fmadd(static_cast<double>(m(w_[a], i)) * static_cast<double>(m(w_[b], i)),
                      static_cast<double>(m(y0_, i)), s);
        });
        Y0_[a * P + b] = s;
        Y0_[b * P + a] = s;
      }
    }
    // One-port elements: Y0(g, g) += y0_E, in element order after the dense sum.
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto g = static_cast<std::size_t>(eport_[k]);
      Y0_[g * P + g] += static_cast<double>(ey0_[k]);
    }
    recompute_flows();
    update_quiet_thresholds();
    prepared_ = true;
  }

  // ---------------------------------------------------------------- sleep and wake

  static constexpr double kDefaultHoldS = 0.05;  ///< DESIGN.md: quiet for 50 ms
  /// Longest hold set_sleep accepts: one hour. Below 19 MHz its tick count stays under
  /// kMaxHoldTicks, so every accepted hold is counted exactly at any audio rate.
  static constexpr double kMaxHoldS = 3600.0;
  /// Largest hold in control ticks, INT_MAX - 1, so the quiet-tick count (at most one
  /// more) never overflows. The tick count is capped here before it is converted to int;
  /// the default 50 ms hold reaches the cap only at a sample rate above 1.37e12 Hz.
  static constexpr int kMaxHoldTicks = std::numeric_limits<int>::max() - 1;

  /// Enable sleep (ADR-0001 section 8). The bank zeroes its state and sleeps once it has
  /// been observed quiet for at least hold_s: its energy below energy_j at every control
  /// tick of that span, and every port effort at or below the port's quiet threshold at
  /// every step of it. The hold is counted in control ticks at the bank's own fs,
  /// ceil(hold_s fs / kControlPeriod), capped at kMaxHoldTicks. energy_j <= 0 disables
  /// sleep (the default after init) and wakes a sleeping bank.
  /// Returns not_ready unless initialized(), invalid_argument for a non-finite energy_j or
  /// a hold_s outside [0, kMaxHoldS] (NaN included), and invalid_argument when sleep is
  /// locked and energy_j > 0: Cluster::prepare() locks it on banks whose sleep the
  /// cluster's energy audit cannot follow exactly (Craig-Bampton string banks, hosts of
  /// strings, banks with a rigid-junction port). A refused call changes nothing.
  Status set_sleep(double energy_j, double hold_s = kDefaultHoldS) noexcept {
    if (!initialized()) return Status::not_ready;
    if (!std::isfinite(energy_j) || !(hold_s >= 0.0) || !(hold_s <= kMaxHoldS))
      return Status::invalid_argument;
    const bool enable = energy_j > 0.0;
    if (enable && sleep_locked_) return Status::invalid_argument;
    sleep_energy_ = enable ? energy_j : 0.0;
    hold_s_ = hold_s;
    hold_ticks_ = hold_ticks_for(hold_s);
    quiet_ticks_ = 0;
    active_ = false;
    if (!enable) asleep_ = false;  // a sleeping bank is at rest: waking it changes nothing
    update_quiet_thresholds();
    return Status::ok;
  }

  /// Override port p's quiet threshold (in the port's effort unit; ADR-0001 section 8's
  /// e_wake,p). The default, sqrt(2 E_sleep / (T Y0_pp)), is the effort that puts at most
  /// E_sleep into the port's driving point in one step from rest. A negative threshold
  /// restores the default. Returns not_ready unless initialized(), invalid_argument for a
  /// bad port or a NaN threshold.
  Status set_quiet_effort(int port, double threshold) noexcept {
    if (!initialized()) return Status::not_ready;
    if (port < 0 || port >= p_ || std::isnan(threshold)) return Status::invalid_argument;
    const auto bit = static_cast<std::uint32_t>(1u << static_cast<unsigned>(port));
    if (threshold < 0.0) {
      quiet_override_ &= ~bit;
    } else {
      quiet_override_ |= bit;
      quiet_[static_cast<std::size_t>(port)] = threshold;
    }
    update_quiet_thresholds();
    return Status::ok;
  }

  /// Lock (or unlock) sleep. A locked bank never sleeps, and set_sleep() refuses to
  /// enable it. Cluster::prepare() sets the lock from the cluster's topology; other
  /// callers should not need it. Locking a sleeping bank wakes it (its state is zero).
  void set_sleep_locked(bool locked) noexcept {
    sleep_locked_ = locked;
    if (locked) {
      asleep_ = false;
      quiet_ticks_ = 0;
    }
  }

  [[nodiscard]] bool sleep_enabled() const noexcept { return sleep_energy_ > 0.0; }
  [[nodiscard]] bool sleep_locked() const noexcept { return sleep_locked_; }
  [[nodiscard]] double sleep_energy() const noexcept { return sleep_energy_; }
  [[nodiscard]] double sleep_hold() const noexcept { return hold_s_; }
  /// The hold in control periods, ceil(hold_s fs / kControlPeriod) capped at kMaxHoldTicks:
  /// the bank sleeps on the quiet tick that follows this many consecutive quiet ticks.
  [[nodiscard]] int sleep_hold_ticks() const noexcept { return hold_ticks_; }
  /// Effective quiet threshold of port p. A port on the default is infinite while sleep
  /// is disabled or its Y0_pp is zero (it cannot move the bank).
  [[nodiscard]] double quiet_effort(int port) const noexcept {
    return quiet_[static_cast<std::size_t>(port)];
  }

  // ---------------------------------------------------------------- per sample

  /// Phase 2: free response. ext (nullable, one per port) are known efforts for this
  /// step (injections, test impulses); they are folded into flow_free. A sleeping bank
  /// wakes on any nonzero ext and runs the step from rest.
  void free_pass(const double* ext) noexcept PM_NONBLOCKING {
    touch();
    const auto P = static_cast<std::size_t>(p_);
    bool has_ext = false;
    for (std::size_t a = 0; a < P; ++a) {
      flow_now_[a] = flow_end_[a];
      const double x = ext != nullptr ? ext[a] : 0.0;
      ext_[a] = x;
      has_ext = has_ext || x != 0.0;
    }
    if (asleep_) {
      if (!has_ext) {
        for (std::size_t a = 0; a < P; ++a) flow_free_[a] = 0.0;
        return;
      }
      wake();  // state, dv and flows are zero: the step runs from rest
    }
    switch (p_) {
      case 1:
        has_ext ? free_loop<1, true>() : free_loop<1, false>();
        break;
      case 2:
        has_ext ? free_loop<2, true>() : free_loop<2, false>();
        break;
      case 3:
        has_ext ? free_loop<3, true>() : free_loop<3, false>();
        break;
      case 4:
        has_ext ? free_loop<4, true>() : free_loop<4, false>();
        break;
      default:
        free_generic(has_ext);
        break;
    }
    if (ne_ > 0) free_elements(has_ext);
  }

  /// Phase 4: apply the solved efforts (nullable, one per port) and advance the state.
  /// A sleeping bank wakes on any nonzero effort and integrates it from rest (its free
  /// pass then had no external effort, so its flow_free of zero was exact).
  template <bool Audit = false>
  void apply(const double* e) noexcept PM_NONBLOCKING {
    touch();
    const auto P = static_cast<std::size_t>(p_);
    bool has_e = false;
    for (std::size_t a = 0; a < P; ++a) {
      const double x = e != nullptr ? e[a] : 0.0;
      eff_[a] = x;
      has_e = has_e || x != 0.0;
    }
    if (asleep_) {
      if (!has_e) {
        if constexpr (Audit) audit_ = BankStepAudit{};
        return;
      }
      wake();
    }
    [[maybe_unused]] double diss = 0.0;  // read only by the audit
    switch (p_) {
      case 1:
        diss = has_e ? apply_loop<1, true, Audit>() : apply_loop<1, false, Audit>();
        break;
      case 2:
        diss = has_e ? apply_loop<2, true, Audit>() : apply_loop<2, false, Audit>();
        break;
      case 3:
        diss = has_e ? apply_loop<3, true, Audit>() : apply_loop<3, false, Audit>();
        break;
      case 4:
        diss = has_e ? apply_loop<4, true, Audit>() : apply_loop<4, false, Audit>();
        break;
      default:
        diss = apply_generic<Audit>(has_e);
        break;
    }
    [[maybe_unused]] ElementAudit ea;  // read only by the audit
    if (ne_ > 0) ea = apply_elements<Audit>(has_e);
    // Quiet test, once per step and outside the mode loops: the net effort on each port
    // against that port's threshold.
    if (sleep_energy_ > 0.0)
      for (std::size_t a = 0; a < P; ++a) active_ = active_ || std::fabs(ext_[a] + eff_[a]) > quiet_[a];
    if constexpr (Audit) {
      audit_ = step_audit(p_, T_, ext_.data(), eff_.data(), flow_now_.data(), flow_free_.data(),
                          flow_end_.data(), diss);
      audit_.dissipated += ea.dissipated;
      audit_.element_dissipated = ea.dissipated;
      audit_.gross_work += ea.gross;
    }
  }

  /// A step's audit from its port rows (ports entries each) and its dissipation sum diss (in
  /// T sum damping vbar^2 units already, as the apply kernels return it): what apply<true>
  /// records. StringLayout's run kernels use it too.
  [[nodiscard]] static BankStepAudit step_audit(int ports, double step_s, const double* ext,
                                                const double* eff, const double* flow_now,
                                                const double* flow_free, const double* flow_end,
                                                double diss) noexcept PM_NONBLOCKING {
    BankStepAudit au;
    au.dissipated = diss;
    for (std::size_t a = 0; a < static_cast<std::size_t>(ports); ++a) {
      const double fbar = 0.5 * (flow_now[a] + flow_end[a]);
      au.port_work = fmadd(step_s * (ext[a] + eff[a]), fbar, au.port_work);
      au.ext_work = fmadd(step_s * ext[a], fbar, au.ext_work);
      const double fmax =
          std::fmax(std::fabs(flow_now[a]), std::fmax(std::fabs(flow_free[a]), std::fabs(flow_end[a])));
      au.gross_work = fmadd(step_s * (std::fabs(ext[a]) + std::fabs(eff[a])), fmax, au.gross_work);
    }
    return au;
  }

  /// Control-rate housekeeping, after the apply of every kControlPeriod-th step: the sleep
  /// decision. A tick is quiet if the energy is below the sleep energy now and no port
  /// effort exceeded its quiet threshold since the previous tick. The bank sleeps on the
  /// quiet tick that follows hold_ticks consecutive quiet ticks, so the energy has been
  /// observed below the threshold over at least hold_ticks control periods (>= hold_s)
  /// and the efforts over one period more. Returns the energy discarded (the bank's whole
  /// energy, also left in last_audit().discarded) if the bank went to sleep, else 0.
  double control_tick() noexcept PM_NONBLOCKING {
    const bool was_active = active_;
    active_ = false;
    if (asleep_ || sleep_locked_ || !(sleep_energy_ > 0.0)) return 0.0;
    const double e = energy();
    if (was_active || !(e < sleep_energy_)) {
      quiet_ticks_ = 0;
      return 0.0;
    }
    if (++quiet_ticks_ <= hold_ticks_) return 0.0;
    go_to_sleep();
    audit_.discarded = e;
    return e;
  }

  // ---------------------------------------------------------------- queries

  [[nodiscard]] int modes() const noexcept { return n_; }
  [[nodiscard]] int ports() const noexcept { return p_; }
  [[nodiscard]] double fs() const noexcept { return fs_; }
  [[nodiscard]] double step() const noexcept { return T_; }
  [[nodiscard]] bool prepared() const noexcept { return prepared_; }
  [[nodiscard]] bool asleep() const noexcept { return asleep_; }

  [[nodiscard]] double flow_now(int p) const noexcept { return flow_now_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double flow_free(int p) const noexcept { return flow_free_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double flow_end(int p) const noexcept { return flow_end_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double external_effort(int p) const noexcept { return ext_[static_cast<std::size_t>(p)]; }
  [[nodiscard]] double Y0(int p, int q) const noexcept {
    return Y0_[static_cast<std::size_t>(p) * static_cast<std::size_t>(p_) + static_cast<std::size_t>(q)];
  }
  /// Row p of Y0 (ports() entries): Y0_row(p)[q] == Y0(p, q).
  [[nodiscard]] const double* Y0_row(int p) const noexcept {
    return Y0_.data() + static_cast<std::size_t>(p) * static_cast<std::size_t>(p_);
  }
  [[nodiscard]] double weight(int p, int n) const noexcept {
    return static_cast<double>(w_[static_cast<std::size_t>(p)][static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double y0(int n) const noexcept {
    return static_cast<double>(y0_[static_cast<std::size_t>(n)]);
  }
  /// Mode n's c_q and delta as set (ModeCoeffs, rounded to T): the stored negations, negated.
  [[nodiscard]] double c_q(int n) const noexcept {
    return -static_cast<double>(ncq_[static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double delta(int n) const noexcept {
    return -static_cast<double>(ndk_[static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double mass(int n) const noexcept {
    return static_cast<double>(mass_[static_cast<std::size_t>(n)]);
  }
  /// Mapped stiffness m Omega^2 of mode n [N/m] (ModeCoeffs::stiffness, as stored).
  [[nodiscard]] double stiffness(int n) const noexcept {
    return static_cast<double>(stiff_[static_cast<std::size_t>(n)]);
  }
  /// Whole port rows (ports() entries each): flow_now, flow_free, flow_end and the external
  /// efforts of the current step.
  [[nodiscard]] std::span<const double> flow_now_row() const noexcept { return flow_now_; }
  [[nodiscard]] std::span<const double> flow_free_row() const noexcept { return flow_free_; }
  [[nodiscard]] std::span<const double> flow_end_row() const noexcept { return flow_end_; }
  [[nodiscard]] std::span<const double> external_effort_row() const noexcept { return ext_; }
  [[nodiscard]] const BankStepAudit& last_audit() const noexcept { return audit_; }

  /// Stored energy sum m/2 (v^2 + Omega^2 q^2), accumulated in double; the one-port elements'
  /// (element_energy) included, after the modes.
  [[nodiscard]] double energy() const noexcept PM_NONBLOCKING {
    if (!contiguous_) [[unlikely]]
      return energy_any();
    return energy_modes(ContiguousModes{});
  }

  // ---------------------------------------------------------------- one-port elements

  [[nodiscard]] int elements() const noexcept { return ne_; }
  [[nodiscard]] int element_port(int i) const noexcept { return eport_[static_cast<std::size_t>(i)]; }
  [[nodiscard]] double element_position(int i) const noexcept {
    return static_cast<double>(eq_[static_cast<std::size_t>(i)]);
  }
  [[nodiscard]] double element_velocity(int i) const noexcept {
    return static_cast<double>(ev_[static_cast<std::size_t>(i)]);
  }
  [[nodiscard]] double element_y0(int i) const noexcept {
    return static_cast<double>(ey0_[static_cast<std::size_t>(i)]);
  }
  [[nodiscard]] double element_mass(int i) const noexcept {
    return static_cast<double>(emass_[static_cast<std::size_t>(i)]);
  }
  [[nodiscard]] double element_stiffness(int i) const noexcept {
    return static_cast<double>(estiff_[static_cast<std::size_t>(i)]);
  }
  /// sqrt(c) of element i's realized damping c [sqrt(kg/s)]: its drive per unit step-mean
  /// velocity.
  [[nodiscard]] double element_drive_gain(int i) const noexcept {
    return egain_[static_cast<std::size_t>(i)];
  }
  /// Stored energy of element i, (m v^2 + k q^2) / 2 [J].
  [[nodiscard]] double element_energy(int i) const noexcept {
    const auto k = static_cast<std::size_t>(i);
    const auto vk = static_cast<double>(ev_[k]);
    const auto qk = static_cast<double>(eq_[k]);
    return 0.5 * fmadd(static_cast<double>(emass_[k]) * vk, vk, static_cast<double>(estiff_[k]) * qk * qk);
  }
  /// Element i's drive of the last apply, u = sqrt(c) vbar [sqrt(W)] with vbar = (v + v+) / 2
  /// in double: T u^2 is the energy it absorbed in that step (0 while the bank sleeps).
  [[nodiscard]] double element_drive(int i) const noexcept { return eu_[static_cast<std::size_t>(i)]; }
  /// Every element's drive of the last apply (elements() entries).
  [[nodiscard]] std::span<const double> element_drive_row() const noexcept { return eu_; }
  /// Set one element's state and the cached port flows; wakes a sleeping bank (as set_state).
  void set_element_state(int i, double q, double v) noexcept PM_NONBLOCKING {
    eq_[static_cast<std::size_t>(i)] = static_cast<T>(q);
    ev_[static_cast<std::size_t>(i)] = static_cast<T>(v);
    asleep_ = false;
    edit();
    recompute_flows();
  }

  [[nodiscard]] double position(int n) const noexcept {
    return static_cast<double>(q_[static_cast<std::size_t>(n)]);
  }
  [[nodiscard]] double velocity(int n) const noexcept {
    return static_cast<double>(v_[static_cast<std::size_t>(n)]);
  }
  /// position(n) and velocity(n) read with the access a with_modes loop was given.
  template <class M>
  [[nodiscard]] double position(int n, M m) const noexcept PM_NONBLOCKING {
    return static_cast<double>(m(q_, static_cast<std::size_t>(n)));
  }
  template <class M>
  [[nodiscard]] double velocity(int n, M m) const noexcept PM_NONBLOCKING {
    return static_cast<double>(m(v_, static_cast<std::size_t>(n)));
  }

  /// f(ContiguousModes{}) when every mode column is contiguous (an arena bank), else
  /// f(AnyModes{}) (a StringLayout string's, in blocks: mode_column.hpp): a loop over the modes
  /// written once with the access it is given compiles to plain array indexing on a contiguous
  /// bank, as it did before the columns could be strided, and stays right on a strided one. Both
  /// calls are inlined (flatten): a loop left in its lambda out of line, or a lambda handed to an
  /// out-of-line strided form, makes the captured locals live in memory, which the column stores
  /// may alias (measured: +5-17% on the idle sub-stepped key's and the board's loops).
  template <class F>
  [[gnu::flatten]] PM_ALWAYS_INLINE decltype(auto) with_modes(F&& f) const noexcept PM_NONBLOCKING {
    if (contiguous_) [[likely]]
      return f(ContiguousModes{});
    return f(AnyModes{});
  }

  /// The blocked form of with_modes, over modes [0, N) (N <= modes()): f(m, i0, i1) for each run
  /// of modes [i0, i1), in mode order, whose modes lie at consecutive elements of every column:
  /// [0, N) once with ContiguousModes on a contiguous bank; on a StringLayout string's, in blocks,
  /// each block's modes (block_modes(ports()), the last block's fewer) with RunModes
  /// (mode_column.hpp), which finds a column's run once where AnyModes finds every mode's block. A
  /// loop over [i0, i1) that reads mode n as m(column, n) visits the modes in the order of
  /// with_modes' loop over [0, N), so it makes the same operations on the same values (Level 0);
  /// written so, a loop over a bank's modes in blocks no longer computes each mode's block
  /// (decided on 2026-12-13: docs/PROGRESS.md, P5b's question 9).
  template <class F>
  [[gnu::flatten]] PM_ALWAYS_INLINE void with_mode_runs(std::size_t N, F&& f) const noexcept PM_NONBLOCKING {
    if (contiguous_) [[likely]] {
      f(ContiguousModes{}, std::size_t{0}, N);
      return;
    }
    if (q_.chunk() == block_modes(1))
      block_runs<block_modes(1)>(f, N);
    else
      block_runs<block_modes(kMaxBlockPorts)>(f, N);
  }

  /// Displacement at port p, sum_n w_pn q_n plus the q of the one-port elements on p,
  /// accumulated in double (the flow's integral: [m] for a point port).
  /// Cluster::sync_boundaries() reads it from host ports.
  [[nodiscard]] double port_displacement(int p) const noexcept PM_NONBLOCKING {
    const ModeColumn<T>& w = w_[static_cast<std::size_t>(p)];
    double x = 0.0;
    with_modes([&](auto m) noexcept PM_NONBLOCKING {
      for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i)
        x = fmadd(static_cast<double>(m(w, i)), static_cast<double>(m(q_, i)), x);
    });
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k)
      if (eport_[k] == p) x += static_cast<double>(eq_[k]);
    return x;
  }

  /// Set one mode's state and the cached port flows; wakes a sleeping bank. Real-time
  /// safe (no allocation, O(N P)): StringKey calls it on the audio thread to throw and to
  /// catch the hammer. On a bank that hosts Craig-Bampton strings, call
  /// Cluster::sync_boundaries() afterwards, or the next step snaps the strings'
  /// boundaries to the new host motion with energy no audit reports. The bank of a
  /// sub-stepped string (Cluster::add_substep_string) needs no call: its group takes the
  /// state at the next host step, relative to the string's held flow (edits_).
  void set_state(int n, double q, double v) noexcept PM_NONBLOCKING {
    q_[static_cast<std::size_t>(n)] = static_cast<T>(q);
    v_[static_cast<std::size_t>(n)] = static_cast<T>(v);
    asleep_ = false;
    edit();
    recompute_flows();
  }

  /// Zero every mode and element (and the cached flows and element drives). On a host, follow
  /// it with Cluster::sync_boundaries() (see set_state).
  void clear() noexcept PM_NONBLOCKING {
    for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i) q_[i] = v_[i] = dv_[i] = T(0);
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      eq_[k] = ev_[k] = edv_[k] = T(0);
      eu_[k] = 0.0;
    }
    edit();
    recompute_flows();
  }

 private:
  // StringLayout's run kernels write a string bank's audit and wake it, as apply() does.
  template <class U>
  friend class StringLayout;
  // A Cluster's sub-stepped path (ADR-0002 6.6) maps, jumps, snapshots and superposes the state of
  // its groups' banks in place (cluster_substep.hpp), then recomputes their flows.
  template <class U>
  friend class Cluster;

  // ---- fused kernels (mode_kernels.hpp): one pass over the modes for up to four ports ----
  // On contiguous columns (an arena bank) inline; on a StringLayout string's blocks (its own
  // bank: the per-bank path, direct calls) out of line, the kernels with the block stride.

  template <int P, bool HasE>
  void free_loop() noexcept PM_NONBLOCKING {
    if (!contiguous_) [[unlikely]] {
      free_loop_blocked<P, HasE>();
      return;
    }
    free_loop_at<P, HasE>(kernels::Contig{});
  }
  template <int P, bool HasE>
  PM_NOINLINE void free_loop_blocked() noexcept PM_NONBLOCKING {
    free_loop_at<P, HasE>(kernels::Blocked<>{q_.chunk_stride()});
  }
  template <int P, bool HasE, class A>
  PM_ALWAYS_INLINE void free_loop_at(A addr) noexcept PM_NONBLOCKING {
    const T* wp[P];
    T e[P];
    double out[P];
    for (int a = 0; a < P; ++a) {
      wp[a] = w_[static_cast<std::size_t>(a)].data();
      e[a] = static_cast<T>(ext_[static_cast<std::size_t>(a)]);
    }
    kernels::free_modes<T, P, HasE>(static_cast<std::size_t>(n_), dv_.data(), q_.data(), v_.data(),
                                    ndk_.data(), ncq_.data(), y0_.data(), wp, e, half_T_, out, addr);
    for (int a = 0; a < P; ++a)
      flow_free_[static_cast<std::size_t>(a)] = flow_now_[static_cast<std::size_t>(a)] + out[a];
  }

  template <int P, bool HasE, bool Audit>
  double apply_loop() noexcept PM_NONBLOCKING {
    if (!contiguous_) [[unlikely]]
      return apply_loop_blocked<P, HasE, Audit>();
    return apply_loop_at<P, HasE, Audit>(kernels::Contig{});
  }
  template <int P, bool HasE, bool Audit>
  PM_NOINLINE double apply_loop_blocked() noexcept PM_NONBLOCKING {
    return apply_loop_at<P, HasE, Audit>(kernels::Blocked<>{q_.chunk_stride()});
  }
  template <int P, bool HasE, bool Audit, class A>
  PM_ALWAYS_INLINE double apply_loop_at(A addr) noexcept PM_NONBLOCKING {
    const T* wp[P];
    T e[P];
    double out[P];
    for (int a = 0; a < P; ++a) {
      wp[a] = w_[static_cast<std::size_t>(a)].data();
      e[a] = static_cast<T>(eff_[static_cast<std::size_t>(a)]);
    }
    const auto n = static_cast<std::size_t>(n_);
    double diss = 0.0;
    if constexpr (Audit)
      diss = kernels::apply_modes_audited<T, P, HasE>(n, q_.data(), v_.data(), dv_.data(), y0_.data(),
                                                      diss_.data(), wp, e, half_T_, out, addr);
    else
      kernels::apply_modes<T, P, HasE, false>(n, q_.data(), v_.data(), dv_.data(), y0_.data(), diss_.data(),
                                              wp, e, half_T_, out, addr);
    for (int a = 0; a < P; ++a) flow_end_[static_cast<std::size_t>(a)] = out[a];
    return diss;
  }

  // ---- generic path (more than four ports, e.g. a 16-segment board) ----
  // Contiguous columns only: a bank in blocks has at most kMaxBlockPorts ports (init(Storage)).
  // Vectorized passes: one for the free increment, one per block of four effort ports,
  // one for the state update, one per block of eight flow ports (kernels::dot_block).

  // The free increment from the negated columns (mode_kernels.hpp, "Signs").
  static void increment_kernel(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT q,
                               const T* PM_RESTRICT v, const T* PM_RESTRICT ndk, const T* PM_RESTRICT ncq,
                               T h) noexcept PM_NONBLOCKING {
    for (std::size_t i = 0; i < N; ++i) dv[i] = fmadd(ncq[i], fmadd(h, v[i], q[i]), ndk[i] * v[i]);
  }

  template <int B>
  static void effort_block_kernel(std::size_t N, T* PM_RESTRICT dv, const T* PM_RESTRICT y0,
                                  const T* const* PM_RESTRICT wp,
                                  const T* PM_RESTRICT ep) noexcept PM_NONBLOCKING {
    const T* PM_RESTRICT w[B];
    T e[B];
    for (int b = 0; b < B; ++b) {
      w[b] = wp[b];
      e[b] = ep[b];
    }
    for (std::size_t i = 0; i < N; ++i) {
      T u = T(0);
      for (int b = 0; b < B; ++b) u = fmadd(w[b][i], e[b], u);
      dv[i] = fmadd(y0[i], u, dv[i]);
    }
  }

  template <bool Audit>
  static double update_kernel(std::size_t N, T* PM_RESTRICT q, T* PM_RESTRICT v, const T* PM_RESTRICT dv,
                              [[maybe_unused]] const T* PM_RESTRICT dsp, T h) noexcept PM_NONBLOCKING {
    double diss = 0.0;
    for (std::size_t i = 0; i < N; ++i) {
      const T v0 = v[i];
      const T v1 = v0 + dv[i];
      q[i] = fmadd(h, v0 + v1, q[i]);
      v[i] = v1;
      if constexpr (Audit) {
        const double vb = 0.5 * (static_cast<double>(v0) + static_cast<double>(v1));
        diss = fmadd(static_cast<double>(dsp[i]) * vb, vb, diss);
      }
    }
    return diss;
  }

  // A block of B ports' flow sums (kernels::dot_block: each port's four lanes, the same sums
  // whatever the block).
  template <int B>
  static void dot_block_kernel(std::size_t N, const T* const* PM_RESTRICT wp, const T* PM_RESTRICT x,
                               double* PM_RESTRICT out) noexcept PM_NONBLOCKING {
    kernels::dot_block<T, B>(N, wp, x, out);
  }

  void add_efforts_blocked(const double* e) noexcept PM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[4];
    T eb[4];
    int count = 0;
    auto flush = [&]() noexcept PM_NONBLOCKING {
      switch (count) {
        case 1:
          effort_block_kernel<1>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 2:
          effort_block_kernel<2>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 3:
          effort_block_kernel<3>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        case 4:
          effort_block_kernel<4>(N, dv_.data(), y0_.data(), wp, eb);
          break;
        default:
          break;
      }
      count = 0;
    };
    for (int a = 0; a < p_; ++a) {
      if (e[a] == 0.0) continue;
      wp[count] = w_[static_cast<std::size_t>(a)].data();
      eb[count] = static_cast<T>(e[a]);
      if (++count == 4) flush();
    }
    flush();
  }

  // The flow sums of every port, in blocks of kernels::kDotBlockPorts (eight) ports and one block
  // of the rest.
  void multi_dot(const T* PM_RESTRICT x, double* out) const noexcept PM_NONBLOCKING {
    constexpr int kBlock = kernels::kDotBlockPorts;
    const auto N = static_cast<std::size_t>(n_);
    const T* wp[kBlock];
    int a0 = 0;
    for (; a0 + kBlock <= p_; a0 += kBlock) {
      for (int b = 0; b < kBlock; ++b) wp[b] = w_[static_cast<std::size_t>(a0 + b)].data();
      dot_block_kernel<kBlock>(N, wp, x, out + a0);
    }
    const int rem = p_ - a0;
    for (int b = 0; b < rem; ++b) wp[b] = w_[static_cast<std::size_t>(a0 + b)].data();
    switch (rem) {
      case 1:
        dot_block_kernel<1>(N, wp, x, out + a0);
        break;
      case 2:
        dot_block_kernel<2>(N, wp, x, out + a0);
        break;
      case 3:
        dot_block_kernel<3>(N, wp, x, out + a0);
        break;
      case 4:
        dot_block_kernel<4>(N, wp, x, out + a0);
        break;
      case 5:
        dot_block_kernel<5>(N, wp, x, out + a0);
        break;
      case 6:
        dot_block_kernel<6>(N, wp, x, out + a0);
        break;
      case 7:
        dot_block_kernel<7>(N, wp, x, out + a0);
        break;
      default:
        break;
    }
  }

  void free_generic(bool has_ext) noexcept PM_NONBLOCKING {
    increment_kernel(static_cast<std::size_t>(n_), dv_.data(), q_.data(), v_.data(), ndk_.data(), ncq_.data(),
                     half_T_);
    if (has_ext) add_efforts_blocked(ext_.data());
    multi_dot(dv_.data(), flow_free_.data());
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) flow_free_[a] += flow_now_[a];
  }

  template <bool Audit>
  double apply_generic(bool has_e) noexcept PM_NONBLOCKING {
    if (has_e) add_efforts_blocked(eff_.data());
    const double diss = update_kernel<Audit>(static_cast<std::size_t>(n_), q_.data(), v_.data(), dv_.data(),
                                             diss_.data(), half_T_);
    multi_dot(v_.data(), flow_end_.data());
    return diss;
  }

  void add_efforts(const double* e) noexcept PM_NONBLOCKING {
    const auto N = static_cast<std::size_t>(n_);
    T* PM_RESTRICT dv = dv_.data();
    const T* PM_RESTRICT y0 = y0_.data();
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      if (e[a] == 0.0) continue;
      const T ea = static_cast<T>(e[a]);
      const T* PM_RESTRICT w = w_[a].data();
      for (std::size_t i = 0; i < N; ++i) dv[i] += y0[i] * (w[i] * ea);
    }
  }

  // ---- one-port elements: the sparse list after the dense modes (ADR-0002 5.7)

  struct ElementAudit {
    double dissipated = 0.0;  // T sum u^2
    double gross = 0.0;       // T sum (|ext_g| + |eff_g|) max(|v|, |v_free|, |v+|)
  };

  // Free increment of every element (the dense modes' increment_kernel with weight 1 on its
  // port, the external effort folded in as add_efforts does), added to its port's flow_free.
  // A pass over the states (vectorizable), then the gather and the scatter by port, each in
  // element order.
  void free_elements(bool has_ext) noexcept PM_NONBLOCKING {
    const auto E = static_cast<std::size_t>(ne_);
    T* PM_RESTRICT dv = edv_.data();
    const T* PM_RESTRICT q = eq_.data();
    const T* PM_RESTRICT v = ev_.data();
    const T* PM_RESTRICT ndk = endk_.data();
    const T* PM_RESTRICT ncq = encq_.data();
    for (std::size_t k = 0; k < E; ++k) dv[k] = fmadd(ncq[k], fmadd(half_T_, v[k], q[k]), ndk[k] * v[k]);
    if (has_ext)
      for (std::size_t k = 0; k < E; ++k)
        dv[k] = fmadd(ey0_[k], static_cast<T>(ext_[static_cast<std::size_t>(eport_[k])]), dv[k]);
    for (std::size_t k = 0; k < E; ++k)
      flow_free_[static_cast<std::size_t>(eport_[k])] += static_cast<double>(dv[k]);
  }

  // Apply the port efforts to every element, advance it (update_kernel's form), write its drive
  // u = sqrt(c) vbar and add its end velocity to its port's flow_end: the gather, a pass over
  // the states (vectorizable), then the scatter, each in element order.
  template <bool Audit>
  ElementAudit apply_elements(bool has_e) noexcept PM_NONBLOCKING {
    const auto E = static_cast<std::size_t>(ne_);
    ElementAudit au;
    if constexpr (Audit) {
      // T (|ext_g| + |eff_g|) max(|v|, |v_free|, |v+|), with v_free = v + the free increment.
      for (std::size_t k = 0; k < E; ++k) {
        const auto g = static_cast<std::size_t>(eport_[k]);
        const T vf = ev_[k] + edv_[k];
        const T v1 = has_e ? ev_[k] + fmadd(ey0_[k], static_cast<T>(eff_[g]), edv_[k]) : vf;
        const double vmax =
            std::fmax(std::fabs(static_cast<double>(ev_[k])),
                      std::fmax(std::fabs(static_cast<double>(vf)), std::fabs(static_cast<double>(v1))));
        au.gross = fmadd(T_ * (std::fabs(ext_[g]) + std::fabs(eff_[g])), vmax, au.gross);
      }
    }
    T* PM_RESTRICT dv = edv_.data();
    if (has_e)
      for (std::size_t k = 0; k < E; ++k)
        dv[k] = fmadd(ey0_[k], static_cast<T>(eff_[static_cast<std::size_t>(eport_[k])]), dv[k]);
    T* PM_RESTRICT q = eq_.data();
    T* PM_RESTRICT v = ev_.data();
    double* PM_RESTRICT u = eu_.data();
    const double* PM_RESTRICT gain = egain_.data();
    for (std::size_t k = 0; k < E; ++k) {
      const T v0 = v[k];
      const T v1 = v0 + dv[k];
      q[k] = fmadd(half_T_, v0 + v1, q[k]);
      v[k] = v1;
      u[k] = gain[k] * (0.5 * (static_cast<double>(v0) + static_cast<double>(v1)));
    }
    for (std::size_t k = 0; k < E; ++k)
      flow_end_[static_cast<std::size_t>(eport_[k])] += static_cast<double>(v[k]);
    if constexpr (Audit) {
      double s = 0.0;
      for (std::size_t k = 0; k < E; ++k) s = fmadd(u[k], u[k], s);
      au.dissipated = T_ * s;
    }
    return au;
  }

  // ---- strided columns (with_modes): the loops' AnyModes forms, out of line

  template <class M>
  PM_ALWAYS_INLINE double energy_modes(M m) const noexcept PM_NONBLOCKING {
    double e = 0.0;
    for (std::size_t i = 0; i < static_cast<std::size_t>(n_); ++i) {
      const auto vi = static_cast<double>(m(v_, i));
      const auto qi = static_cast<double>(m(q_, i));
      e += fmadd(static_cast<double>(m(mass_, i)) * vi, vi, static_cast<double>(m(stiff_, i)) * qi * qi);
    }
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto vk = static_cast<double>(ev_[k]);
      const auto qk = static_cast<double>(eq_[k]);
      e += fmadd(static_cast<double>(emass_[k]) * vk, vk, static_cast<double>(estiff_[k]) * qk * qk);
    }
    return 0.5 * e;
  }
  PM_NOINLINE double energy_any() const noexcept PM_NONBLOCKING { return energy_modes(AnyModes{}); }

  /// with_mode_runs in blocks of L modes: each whole block as a run whose length the compiler
  /// knows (its loop unrolled), then the last block's modes, if fewer.
  template <std::size_t L, class F>
  PM_ALWAYS_INLINE void block_runs(F& f, std::size_t N) const noexcept PM_NONBLOCKING {
    std::size_t i0 = 0;
    for (; N - i0 >= L; i0 += L) f(RunModes{i0}, i0, i0 + L);
    if (i0 < N) f(RunModes{i0}, i0, N);
  }

  /// recompute_flows on strided columns: column_dot (chunk-wise), simd::dot's lanes and bits, a NaN
  /// compared as a NaN (mode_column.hpp).
  PM_NOINLINE void recompute_flows_any() noexcept PM_NONBLOCKING {
    for (int a = 0; a < p_; ++a) {
      const auto au = static_cast<std::size_t>(a);
      const auto f = static_cast<double>(column_dot(w_[au], v_, static_cast<std::size_t>(n_)));
      flow_end_[au] = f;
      flow_now_[au] = f;
    }
    recompute_element_flows();
  }
  void recompute_element_flows() noexcept PM_NONBLOCKING {
    for (std::size_t k = 0; k < static_cast<std::size_t>(ne_); ++k) {
      const auto g = static_cast<std::size_t>(eport_[k]);
      flow_end_[g] += static_cast<double>(ev_[k]);
      flow_now_[g] = flow_end_[g];
    }
  }

  // The flows sum_n w_an v_n (simd::dot; recompute_flows_any on strided columns).
  void recompute_flows() noexcept PM_NONBLOCKING {
    if (!contiguous_) [[unlikely]] {
      recompute_flows_any();
      return;
    }
    for (std::size_t a = 0; a < static_cast<std::size_t>(p_); ++a) {
      const double f = static_cast<double>(simd::dot(w_[a].data(), v_.data(), static_cast<std::size_t>(n_)));
      flow_end_[a] = f;
      flow_now_[a] = f;
    }
    recompute_element_flows();
  }

  /// Mark a StringLayout's precomputed free pass for this bank void (Storage::fresh).
  void touch() noexcept PM_NONBLOCKING {
    if (fresh_ != nullptr) *fresh_ = 0;
  }
  /// A change made through one of the bank's setters (state, coefficients, weights, prepare(),
  /// init()): touch() and count it (edits_). The step functions (free_pass, apply) only touch().
  void edit() noexcept PM_NONBLOCKING {
    ++edits_;
    touch();
  }

  // ---- init helpers

  static bool init_args_ok(int modes, int ports, double fs_hz) noexcept {
    return modes >= 1 && ports >= 1 && ports <= kMaxPorts && fs_hz > 0.0 && std::isfinite(fs_hz);
  }

  /// The sample rate and what depends on it; init sets it before carving storage.
  void set_rate(double fs_hz) noexcept {
    fs_ = fs_hz;
    T_ = 1.0 / fs_hz;
    half_T_ = static_cast<T>(0.5 * T_);
    hold_ticks_ = hold_ticks_for(kDefaultHoldS);
  }

  /// The last step of both inits, once the storage is in place (and zeroed).
  void finish_init(int modes, int ports) noexcept {
    n_ = modes;  // initialized from here on
    p_ = ports;
    for (int i = 0; i < modes; ++i) {
      const auto k = static_cast<std::size_t>(i);
      mass_[k] = T(1);
      ndk_[k] = -T(0);  // the negation of zero coefficients
      ncq_[k] = -T(0);
    }
    update_quiet_thresholds();
  }

  // ---- sleep helpers

  /// ceil(hold_s fs / kControlPeriod), computed in double and capped at kMaxHoldTicks
  /// before the conversion: a larger count (a long hold at a high fs, or any hold at an
  /// absurd one) is not representable as int, and converting it is undefined behaviour
  /// (x86-64 yields INT_MIN, which made the bank sleep at its first quiet tick).
  [[nodiscard]] int hold_ticks_for(double hold_s) const noexcept {
    const double ticks = std::ceil(hold_s * fs_ / static_cast<double>(kControlPeriod));
    if (!(ticks < static_cast<double>(kMaxHoldTicks))) return kMaxHoldTicks;  // also inf and NaN
    return ticks > 0.0 ? static_cast<int>(ticks) : 0;
  }

  /// The uninitialized state (init's starting point and its failure result): no modes,
  /// no ports, no storage, not prepared, sleep disabled, unlocked and awake.
  void reset_uninitialized() noexcept {
    n_ = 0;
    p_ = 0;
    prepared_ = false;
    ModeColumn<T>* const mode_arrays[] = {&q_, &v_, &dv_, &ndk_, &ncq_, &y0_, &mass_, &stiff_, &diss_};
    for (ModeColumn<T>* s : mode_arrays) *s = {};
    for (ModeColumn<T>& w : w_) w = {};
    contiguous_ = true;
    std::span<double>* const port_arrays[] = {&Y0_,  &flow_now_, &flow_free_, &flow_end_,
                                              &ext_, &eff_,      &quiet_};
    for (std::span<double>* s : port_arrays) *s = {};
    ne_ = 0;
    std::span<T>* const element_arrays[] = {&eq_, &ev_, &edv_, &endk_, &encq_, &ey0_, &emass_, &estiff_};
    for (std::span<T>* s : element_arrays) *s = {};
    egain_ = {};
    eu_ = {};
    eport_ = {};
    audit_ = BankStepAudit{};
    fresh_ = nullptr;
    ++edits_;  // a new bank: neither count restarts, so no value taken before an init recurs
    ++coeffs_;
    quiet_override_ = 0;
    asleep_ = false;
    sleep_locked_ = false;
    active_ = false;
    sleep_energy_ = 0.0;
    hold_s_ = kDefaultHoldS;
    hold_ticks_ = hold_ticks_for(kDefaultHoldS);
    quiet_ticks_ = 0;
  }

  /// Default quiet thresholds sqrt(2 E_sleep / (T Y0_pp)) on every port not overridden.
  void update_quiet_thresholds() noexcept {
    const auto P = static_cast<std::size_t>(p_);
    for (std::size_t a = 0; a < P; ++a) {
      if ((quiet_override_ >> a) & 1u) continue;
      const double ypp = Y0_[a * P + a];
      quiet_[a] = sleep_energy_ > 0.0 && ypp > 0.0 ? std::sqrt(2.0 * sleep_energy_ / (T_ * ypp))
                                                   : std::numeric_limits<double>::infinity();
    }
  }

  void wake() noexcept PM_NONBLOCKING {
    asleep_ = false;
    quiet_ticks_ = 0;
  }

  void go_to_sleep() noexcept PM_NONBLOCKING {
    clear();
    asleep_ = true;
    quiet_ticks_ = 0;
    active_ = false;
  }

  int n_ = 0;
  int p_ = 0;
  double fs_ = 48000.0;
  double T_ = 1.0 / 48000.0;
  T half_T_ = T(0.5 / 48000.0);
  // Per-mode columns (ndk = -delta, ncq = -c_q): contiguous in an arena bank; in a StringLayout
  // string's, q, v, ndk, ncq, y0 and the weights are strided by its blocks (Storage::block_stride),
  // the rest contiguous.
  ModeColumn<T> q_, v_, dv_, ndk_, ncq_, y0_, mass_, stiff_, diss_;
  ModeColumn<T> w_[kMaxPorts];
  std::span<double> Y0_, flow_now_, flow_free_, flow_end_, ext_, eff_;
  // one-port elements (ADR-0002 5.3): state, coefficients, drive gain sqrt(c), last drive, port
  int ne_ = 0;
  std::uint32_t coeffs_ = 0;  ///< the coefficient change count (edits_, below)
  std::span<T> eq_, ev_, edv_, endk_, encq_, ey0_, emass_, estiff_;
  std::span<double> egain_, eu_;
  std::span<int> eport_;
  BankStepAudit audit_;
  std::uint8_t* fresh_ = nullptr;  ///< Storage::fresh: cleared on every change (touch)
  bool prepared_ = false;
  // Change counts, never reset (an init counts as a change of both), so that a reader can tell
  // whether the bank was changed from outside its steps since it last looked (Cluster's
  // sub-stepped groups: cluster_substep.hpp): edits_, every change through the bank's setters
  // (set_state, set_element_state, clear() and so go_to_sleep(), set_mode, set_weight,
  // set_element, prepare(), init()), not its step functions (free_pass and apply, which the
  // per-sample path calls, change no count); coeffs_, every change of the coefficients or weights
  // (set_mode, set_weight, set_element). Unsigned, so they wrap: a reader compares for equality
  // between two looks, which 2^32 changes would have to separate. (In the padding after prepared_
  // and after ne_: the bank's size and layout stay.)
  std::uint32_t edits_ = 0;
  // sleep and wake (ADR-0001 section 8)
  std::span<double> quiet_;           ///< per-port quiet thresholds
  std::uint32_t quiet_override_ = 0;  ///< bit p: port p's threshold was set explicitly
  bool asleep_ = false;
  bool sleep_locked_ = false;
  bool active_ = false;  ///< a port effort exceeded its quiet threshold since the last tick
  /// Every mode column is contiguous (with_modes, and the kernels' addressing: else the block
  /// columns share q_'s chunk stride); set by init. (In the padding after active_.)
  bool contiguous_ = true;
  double sleep_energy_ = 0.0;
  double hold_s_ = kDefaultHoldS;
  int hold_ticks_ = 75;  ///< set by init from the bank's fs (75 is 50 ms at 48 kHz)
  int quiet_ticks_ = 0;
};

}  // namespace pm
