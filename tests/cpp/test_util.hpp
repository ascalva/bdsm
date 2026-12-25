#pragma once
// -- Tests / Shared helpers: parts that own their memory, a mode's measured frequency, audited steps --------
// OBJECT:    what many of the core's tests share: a bank, a string and a cluster that each come with their
//            memory (OwnedBank, OwnedString, OwnedCluster); the frequency and decay that one simulated mode
//            really has (ModeTracker); a cluster stepped with its energy balance checked (AuditRun); pi, and
//            the interval between two frequencies in cents.
// INVARIANT: a part's memory is exactly as large as the part asks for, and outlives it; ModeTracker measures
//            the states it is shown and nothing else, so its result is the update's, rounding included;
//            AuditRun's errors are relative to each step's own energy scale, never to the run's total.
// ENFORCED:  structural (each part is declared after its arena, so it is destroyed first;
//            ModeTracker::observe takes q and v alone); test: test_modal_bank.cpp's "T1 modal bank accuracy,
//            double" (a tracker that misread a mode by 0.1 cent, or its decay by 1%, would fail it), and the
//            energy checks of test_cluster.cpp, test_contact.cpp and test_string_layout.cpp, which read
//            AuditRun.
// SEE:       rt/arena.hpp (what an arena is); mode_design.hpp (the coefficients and the update ModeTracker
//            inverts); cluster.hpp's ClusterAudit (the balance's terms); ADR-0001 2 (the update) and 7 (the
//            energy bookkeeping).
//
// Parts that own their memory. The engine's parts never allocate: at init each carves its arrays from an
// arena, a block of memory that its caller owns. A test wants one bank, or one string, without that work, so
// these three structs pair a part with a heap arena of the size the part itself reports (required_bytes). A
// part that carved more than it reports would be refused its memory here.
//
// Measuring a mode (ModeTracker). One step of a free mode multiplies its state by a 2 x 2 matrix,
//
//   [q+; v+] = A [q; v],   A = [[1 - h c_q, h (2 - h c_q - delta)],     h = 1 / (2 fs),
//                               [     -c_q,      1 - h c_q - delta]]
//
// with q the modal position, v the modal velocity, fs the sample rate [Hz], and c_q and delta the mode's
// coefficients (mode_design.hpp). For a resonance A has the eigenvalues r e^(+-i theta): each step the mode
// turns by theta = 2 pi f / fs and shrinks by r = exp(-sigma / fs), f its frequency [Hz] and sigma its decay
// rate [1/s]. Take lambda = r e^(i theta) and the left eigenvector that goes with it, (a21, lambda - a11).
// Then the complex number
//
//   z = a21 q + (lambda - a11) v      satisfies      z+ = lambda z
//
// so q and v, which each oscillate, are replaced by one number that turns at a constant rate and shrinks at a
// constant rate. The frequency is the angle z turned through, over the time; the decay is the logarithm of
// how much it shrank, over the time.
//
// Auditing a run (AuditRun). A cluster can report what each step did with the energy: the work put in, the
// energy lost, and the size of the numbers it was computed from. Stored energy after minus before must equal
// the work put in minus the losses, to rounding (T3, the per-step energy balance test, asks for 1e-9 of the
// step's scale in double). AuditRun takes the steps and keeps the worst error.
//
// Not here: the tolerances (each test's own); the shared scenes (t4_scenes.hpp, cluster_job_fixture.hpp).

#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/modal_bank.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/rt/arena.hpp"

namespace bdsmtest {

constexpr double kPi = 3.14159265358979323846;  ///< pi, in double

/// The interval from the frequency `ref` up to `f`, in cents (100 to a semitone, 1200 to an octave); negative
/// when f is below ref. Both positive, in the same unit.
inline double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

// ===========================================================================================================
// Parts that own their memory
// ===========================================================================================================
// In each struct the arena is declared before the part, so it is destroyed after it. The part's arrays are
// views into the arena. And a cluster whose jobs run on threads waits, as it is destroyed, until no worker
// reads its job plan any more, which lies in the arena too.

/// A modal bank (one vibrating body as a sum of modes, with ports) and the arena it lives in. Its modes are
/// inert until the test sets them. init's status is dropped: sizes it refuses leave an uninitialized bank.
template <class T>
struct OwnedBank {
  std::unique_ptr<bdsm::HeapArena> arena;  ///< the bank's memory, exactly required_bytes
  bdsm::ModalBank<T> bank;                 ///< the bank
  /// A bank of `modes` modes and `ports` ports at `fs` [Hz], with room for `elements` one-port elements (the
  /// bridge's high band; none by default).
  OwnedBank(int modes, int ports, double fs, int elements = 0) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<T>::required_bytes(modes, ports, elements));
    (void)bank.init(*arena, modes, ports, fs, elements);
  }
};

/// A string (its modes between two fixed ends, plus its moving bridge end) and the arena it lives in. init's
/// status is dropped, as OwnedBank's is.
template <class T>
struct OwnedString {
  std::unique_ptr<bdsm::HeapArena> arena;  ///< the string's memory, exactly required_bytes
  bdsm::CBString<T> str;                   ///< the string
  /// A string of `modes` modes at `fs` [Hz] with `interior` ports along it (where a hammer or a damper
  /// touches), besides the bridge end that every string has.
  OwnedString(int modes, int interior, double fs) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(modes, interior));
    (void)str.init(*arena, modes, interior, fs);
  }
};

/// A cluster (banks and strings joined at their ports, solved together each sample) and the arena it lives
/// in. A failed init aborts with a message (the test fails at its construction, not at a later call on an
/// uninitialized cluster); abort, not throw, so the header also builds without exceptions.
template <class T>
struct OwnedCluster {
  std::unique_ptr<bdsm::HeapArena> arena;  ///< the cluster's memory, exactly required_bytes
  bdsm::Cluster<T> cluster;                ///< the cluster; the banks and strings it joins are the test's own
  /// An empty cluster with room for `cap` (the most banks, strings, ports and joins it can take), at `fs`
  /// [Hz]. The test adds the parts, then calls prepare().
  explicit OwnedCluster(const typename bdsm::Cluster<T>::Capacity& cap, double fs) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::Cluster<T>::required_bytes(cap));
    const bdsm::Status st = cluster.init(*arena, cap, fs);
    if (st != bdsm::Status::ok) {
      std::fprintf(stderr, "bdsmtest::OwnedCluster: Cluster::init returned status %d\n",
                   static_cast<int>(st));
      std::abort();
    }
  }
};

// ===========================================================================================================
// A mode's frequency and decay, measured
// ===========================================================================================================

/// Frequency and decay a mode actually realizes, measured from its simulated state (ModeTracker::result()).
struct ModeMeasurement {
  double freq_hz = 0.0;      ///< the damped frequency [Hz]
  double decay_per_s = 0.0;  ///< the decay rate sigma [1/s]: the amplitude falls as exp(-sigma t)
};

/// Measures one mode of a freely decaying bank: shown (q, v) after every step, it projects them on the ideal
/// left eigenvector and tracks the unwrapped phase and the magnitude of the result over the run (the file
/// comment has the math). For a resonance; two real poles have no angle to follow. A value, for one thread;
/// it works in double, whatever the bank's type.
class ModeTracker {
 public:
  /// A tracker for the mode designed as `c`, in a bank at `fs` [Hz]. The eigenvector is the design's, in
  /// double; a float bank holds the same coefficients rounded.
  ModeTracker(const bdsm::ModeCoeffs& c, double fs) : fs_(fs) {
    // The update matrix's first column, as discrete_poly (mode_design.cpp) writes it.
    const double h = 0.5 / fs;
    a11_ = 1.0 - h * c.c_q;
    a21_ = -c.c_q;
    const bdsm::PolePair pp = bdsm::discrete_poly(c, fs);
    // lambda = r e^{+i theta}: the root of z^2 + a1 z + a2 in the upper half plane. a1 = -2 r cos(theta) and
    // a2 = r^2, so the real part is -a1 / 2 and the imaginary part what is left of r^2. fmax keeps the root
    // real for two real poles, where a2 is below the square.
    const double re = -0.5 * pp.a1;
    const double im = std::sqrt(std::fmax(pp.a2 - re * re, 0.0));
    lambda_ = {re, im};
  }

  /// The mode's position q and velocity v after one more step, with no effort on the bank since the last
  /// call. Call it once per step.
  void observe(double q, double v) {
    const std::complex<double> z = a21_ * q + (lambda_ - a11_) * v;
    if (n_ == 0) {
      z0_ = z;
    } else {
      // The angle of this step alone, theta < pi for a mode below fs / 2, so arg never wraps and the sum is
      // the whole angle. An error in one observation cancels between its two steps: only the ends' errors
      // stay.
      phase_ += std::arg(z / prev_);
    }
    prev_ = z;
    last_ = z;
    ++n_;
  }

  /// The mode's frequency and decay over the steps observed. At least two observations.
  [[nodiscard]] ModeMeasurement result() const {
    const double steps = static_cast<double>(n_ - 1);  // the steps between the first observation and the last
    ModeMeasurement m;
    m.freq_hz = phase_ / steps * fs_ / (2.0 * kPi);
    m.decay_per_s = -std::log(std::abs(last_) / std::abs(z0_)) / steps * fs_;
    return m;
  }

 private:
  double fs_;                    ///< the bank's sample rate [Hz]
  double a11_ = 0.0;             ///< the update matrix's entry from q to q+ [1]
  double a21_ = 0.0;             ///< its entry from q to v+ [1/s]; also the eigenvector's first component
  std::complex<double> lambda_;  ///< the eigenvalue followed, r e^(i theta)
  /// z at the first observation, and twice the latest one: prev_ is what the next step is compared with,
  /// last_ what result() reads.
  std::complex<double> z0_, prev_, last_;
  double phase_ = 0.0;  ///< the angle z has turned through so far [rad]
  std::int64_t n_ = 0;  ///< observations so far
};

// ===========================================================================================================
// Audited steps
// ===========================================================================================================

/// Runs a cluster with its energy audit on and keeps the worst per-step balance error, the least dissipation
/// and the totals. One per run (start a new one for a new stretch); the fields are results, read at any time.
/// For runs whose host updates change no stored energy: the check leaves ClusterAudit::parametric_work out.
template <class T>
struct AuditRun {
  double max_rel_error = 0.0;          ///< the worst step's balance error over that step's scale (step())
  double cumulative_input = 0.0;       ///< the external efforts' work, summed over the steps [J]
  double cumulative_dissipated = 0.0;  ///< the energy lost, summed over the steps [J]
  double max_constraint_work = 0.0;    ///< the most work the rigid joins did in one step [J]: rounding level
  double prev_gross = 0.0;             ///< the last step's ClusterAudit::gross_work [J], for the next's scale
  /// Most negative step dissipation, relative to the step scale (the balance holds for an
  /// element that books created energy as negative dissipation; this does not).
  double min_rel_dissipation = 0.0;
  /// Most negative per-contact actual dissipation F dd - dV, relative to the step scale:
  /// the contacts' passivity, converged or not. F is the contact's force, dd its change of compression over
  /// the step and dV its change of stored energy.
  double min_rel_contact_dissipation = 0.0;

  /// One audited step of `cl`, its balance error added to the record: E+ - E against ext_work - dissipated,
  /// with E the cluster's stored energy before the step and E+ after it.
  ///
  /// The error is relative to the step's energy scale: stored energy, input and dissipation, and the gross
  /// port work of this and the previous step (a rigid junction projects away the previous step's rounding
  /// residual; ADR-0001 section 7). `energy_floor` [J] keeps the scale above zero for a cluster at rest.
  void step(bdsm::Cluster<T>& cl, double energy_floor) {
    const double e0 = cl.energy();
    cl.template step<true>();
    const double e1 = cl.energy();
    const bdsm::ClusterAudit& au = cl.last_audit();
    const double err = (e1 - e0) - (au.ext_work - au.dissipated);
    const double denom = std::fmax(std::fmax(std::fmax(e0, e1), std::fabs(au.ext_work) + au.dissipated),
                                   std::fmax(std::fmax(au.gross_work, prev_gross), energy_floor));
    prev_gross = au.gross_work;
    max_rel_error = std::fmax(max_rel_error, std::fabs(err) / denom);
    min_rel_dissipation = std::fmin(min_rel_dissipation, au.dissipated / denom);
    min_rel_contact_dissipation =
        std::fmin(min_rel_contact_dissipation, au.contact_actual_dissipated_min / denom);
    cumulative_input += au.ext_work;
    cumulative_dissipated += au.dissipated;
    max_constraint_work = std::fmax(max_constraint_work, std::fabs(au.constraint_work));
  }
};

}  // namespace bdsmtest
