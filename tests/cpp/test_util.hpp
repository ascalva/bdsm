#pragma once
// Shared helpers for the core tests: owned components, mode measurement, audits.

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

constexpr double kPi = 3.14159265358979323846;

inline double cents(double f, double ref) { return 1200.0 * std::log2(f / ref); }

/// Heap arena plus a bank, for tests.
template <class T>
struct OwnedBank {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::ModalBank<T> bank;
  OwnedBank(int modes, int ports, double fs, int elements = 0) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::ModalBank<T>::required_bytes(modes, ports, elements));
    (void)bank.init(*arena, modes, ports, fs, elements);
  }
};

template <class T>
struct OwnedString {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::CBString<T> str;
  OwnedString(int modes, int interior, double fs) {
    arena = std::make_unique<bdsm::HeapArena>(bdsm::CBString<T>::required_bytes(modes, interior));
    (void)str.init(*arena, modes, interior, fs);
  }
};

/// Heap arena plus a cluster, for tests. A failed init aborts with a message (the test
/// fails at its construction, not at a later call on an uninitialized cluster); abort, not
/// throw, so the header also builds without exceptions.
template <class T>
struct OwnedCluster {
  std::unique_ptr<bdsm::HeapArena> arena;
  bdsm::Cluster<T> cluster;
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

/// Frequency and decay a mode actually realizes, measured from its simulated state
/// trajectory by projecting (q, v) on the ideal left eigenvector and tracking the
/// unwrapped phase and log magnitude over the run.
struct ModeMeasurement {
  double freq_hz = 0.0;
  double decay_per_s = 0.0;
};

class ModeTracker {
 public:
  ModeTracker(const bdsm::ModeCoeffs& c, double fs) : fs_(fs) {
    const double h = 0.5 / fs;
    a11_ = 1.0 - h * c.c_q;
    a21_ = -c.c_q;
    const bdsm::PolePair pp = bdsm::discrete_poly(c, fs);
    // lambda = r e^{+i theta}
    const double re = -0.5 * pp.a1;
    const double im = std::sqrt(std::fmax(pp.a2 - re * re, 0.0));
    lambda_ = {re, im};
  }

  void observe(double q, double v) {
    const std::complex<double> z = a21_ * q + (lambda_ - a11_) * v;
    if (n_ == 0) {
      z0_ = z;
    } else {
      phase_ += std::arg(z / prev_);
    }
    prev_ = z;
    last_ = z;
    ++n_;
  }

  [[nodiscard]] ModeMeasurement result() const {
    const double steps = static_cast<double>(n_ - 1);
    ModeMeasurement m;
    m.freq_hz = phase_ / steps * fs_ / (2.0 * kPi);
    m.decay_per_s = -std::log(std::abs(last_) / std::abs(z0_)) / steps * fs_;
    return m;
  }

 private:
  double fs_;
  double a11_ = 0.0;
  double a21_ = 0.0;
  std::complex<double> lambda_;
  std::complex<double> z0_, prev_, last_;
  double phase_ = 0.0;
  std::int64_t n_ = 0;
};

/// Run a cluster with audits and track the per-step balance error and the drift.
template <class T>
struct AuditRun {
  double max_rel_error = 0.0;
  double cumulative_input = 0.0;
  double cumulative_dissipated = 0.0;
  double max_constraint_work = 0.0;
  double prev_gross = 0.0;
  /// Most negative step dissipation, relative to the step scale (the balance holds for an
  /// element that books created energy as negative dissipation; this does not).
  double min_rel_dissipation = 0.0;
  /// Most negative per-contact actual dissipation F dd - dV, relative to the step scale:
  /// the contacts' passivity, converged or not.
  double min_rel_contact_dissipation = 0.0;

  // Balance error relative to the step's energy scale: stored energy, input and
  // dissipation, and the gross port work of this and the previous step (a rigid
  // junction projects away the previous step's rounding residual; ADR-0001 section 7).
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
