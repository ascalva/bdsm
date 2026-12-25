// bdsmcore bindings for the case bank and action impactors (ADR-0002 step I7): the description as
// a dict of numpy arrays, and CaseNoiseF / CaseNoiseD (float and double; CaseNoise is the build's
// sample type) for tests and the listening renders. They only translate; all DSP lives in core/.
#include "bdsm/assemblies/case_noise.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>

#include "bdsm/assemblies/case_bank.hpp"
#include "bdsm/config.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"

#include "fork_lock.hpp"

namespace py = pybind11;

namespace {

void check_status(bdsm::Status s, const char* what) {
  if (s != bdsm::Status::ok) throw std::runtime_error(std::string(what) + ": " + bdsm::to_string(s));
}

bdsm::CaseNoiseSpec make_spec(double fs, int slots, double output_scale_fs_per_pa, double sleep_bound_dbfs,
                              double sleep_hold_s, std::uint64_t seed) {
  bdsm::CaseNoiseSpec spec;
  spec.fs = fs;
  spec.slots = slots;
  spec.output_scale_fs_per_pa = output_scale_fs_per_pa;
  spec.sleep_bound_dbfs = sleep_bound_dbfs;
  spec.sleep_hold_s = sleep_hold_s;
  spec.bank.seed = seed;
  return spec;
}

/// The default case description (or one with another seed) as a dict of numpy arrays.
py::dict case_bank_dict(std::uint64_t seed) {
  bdsm::CaseBankSpec spec;
  spec.seed = seed;
  bdsm::HeapArena arena(bdsm::case_bank_bytes(spec));
  bdsm::CaseDescription d;
  check_status(bdsm::make_case_bank(spec, arena, d), "case_bank");
  const auto N = static_cast<py::ssize_t>(d.modes);
  py::array_t<double> f(N), sig(N), eta(N), mass(N);
  py::array_t<long long> order(N);
  for (py::ssize_t n = 0; n < N; ++n) {
    const bdsm::CaseMode& m = d.mode[static_cast<std::size_t>(n)];
    f.mutable_at(n) = m.freq_hz;
    sig.mutable_at(n) = m.decay_per_s;
    eta.mutable_at(n) = m.loss_factor;
    mass.mutable_at(n) = m.mass_kg;
    order.mutable_at(n) = m.order;
  }
  const auto P = static_cast<py::ssize_t>(d.contact_ports());
  const auto M = static_cast<py::ssize_t>(d.mics);
  py::array_t<double> w({P, N}), ra({M, N}), y(P), dist(M);
  for (py::ssize_t p = 0; p < P; ++p) {
    y.mutable_at(p) = d.port_y[p];
    for (py::ssize_t n = 0; n < N; ++n)
      w.mutable_at(p, n) = d.weight_at(static_cast<int>(p), static_cast<int>(n));
  }
  for (py::ssize_t m = 0; m < M; ++m) {
    dist.mutable_at(m) = d.mic_distance_m[m];
    for (py::ssize_t n = 0; n < N; ++n)
      ra.mutable_at(m, n) = d.rad_accel_at(static_cast<int>(m), static_cast<int>(n));
  }
  py::dict out;
  out["freq_hz"] = f;
  out["decay_per_s"] = sig;
  out["loss_factor"] = eta;
  out["mass_kg"] = mass;
  out["order"] = order;
  out["weights"] = w;
  out["port_y"] = y;
  out["rad_accel"] = ra;
  out["mic_distance_m"] = dist;
  out["keybed_ports"] = d.keybed_ports;
  out["rail_ports"] = d.rail_ports;
  out["lyre_port"] = d.lyre_port();
  return out;
}

/// CaseNoise<T> behind a lock (fork_lock.hpp), with the GIL released while the core runs (as PyStringKey).
template <class T>
class PyCaseNoise {
 public:
  explicit PyCaseNoise(const bdsm::CaseNoiseSpec& spec) : spec_(spec) {
    if (const char* field = bdsm::CaseNoise<T>::invalid_field(spec))
      throw std::invalid_argument(std::string("CaseNoiseSpec.") + field + " is out of range");
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::CaseNoise<T>::required_bytes(spec));
    cn_ = std::make_unique<bdsm::CaseNoise<T>>();
    check_status(cn_->init(*arena_, spec), "CaseNoise.init");
  }

  bool key_bottom(int note, double speed, int offset) {
    return locked([&](bdsm::CaseNoise<T>& c) { return c.key_bottom(note, speed, offset); });
  }
  bool hammer_return(int note, double mass, double speed, int offset) {
    return locked([&](bdsm::CaseNoise<T>& c) { return c.hammer_return(note, mass, speed, offset); });
  }
  bool pedal_impact(int pedal, bool press, double speed, int offset) {
    return locked([&](bdsm::CaseNoise<T>& c) { return c.pedal_impact(pedal, press, speed, offset); });
  }

  /// Render n samples: {"mics": float32[mics, n]} plus "force" and "energy" with telemetry and
  /// "balance_error" with audit.
  py::dict process(int n, bool telemetry, bool audit) {
    if (n < 0) throw std::invalid_argument("n must be >= 0");
    const int M = cn_->mics();
    py::array_t<float> mics({static_cast<py::ssize_t>(M), static_cast<py::ssize_t>(n)});
    py::dict result;
    bdsm::CaseTelemetry tel;
    if (telemetry) {
      py::array_t<float> force(n);
      py::array_t<double> energy(n);
      tel.force = force.mutable_data();
      tel.energy = energy.mutable_data();
      result["force"] = force;
      result["energy"] = energy;
    }
    if (audit) {
      py::array_t<double> bal(n);
      tel.balance_error = bal.mutable_data();
      result["balance_error"] = bal;
    }
    float* ptr[bdsm::CaseBankSpec::kMaxMics] = {};
    float* const base = mics.mutable_data();  // C order: mic m's row starts at m n
    for (int m = 0; m < M; ++m) ptr[m] = base + static_cast<std::ptrdiff_t>(m) * n;
    const bdsm::CaseTelemetry* tp = (telemetry || audit) ? &tel : nullptr;
    {
      py::gil_scoped_release release;
      const bdsmcore::ForkHold hold(lock_, "case");
      bdsm::DenormalGuard guard;
      if (audit)
        cn_->template process<true>(ptr, n, tp);
      else
        cn_->template process<false>(ptr, n, tp);
    }
    result["mics"] = mics;
    return result;
  }

  void reset() {
    locked([](bdsm::CaseNoise<T>& c) {
      c.reset();
      return 0;
    });
  }

  py::dict books() const {
    const bdsm::CaseBooks b = locked([](const bdsm::CaseNoise<T>& c) { return c.books(); });
    py::dict d;
    d["injected"] = b.injected;
    d["case_dissipated"] = b.case_dissipated;
    d["contact_dissipated"] = b.contact_dissipated;
    d["caught"] = b.caught;
    d["stolen"] = b.stolen;
    d["slept"] = b.slept;
    d["contact_actual_min"] = b.contact_actual_min;
    d["max_balance_error"] = b.max_balance_error;
    return d;
  }

  template <class F>
  auto query(F&& f) const {
    return locked(std::forward<F>(f));
  }
  [[nodiscard]] const bdsm::CaseNoiseSpec& spec() const { return spec_; }

 private:
  template <class F>
  auto locked(F&& f) {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "case");
    return std::forward<F>(f)(*cn_);
  }
  template <class F>
  auto locked(F&& f) const {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "case");
    return std::forward<F>(f)(std::as_const(*cn_));
  }

  bdsm::CaseNoiseSpec spec_;
  std::unique_ptr<bdsm::HeapArena> arena_;
  std::unique_ptr<bdsm::CaseNoise<T>> cn_;
  mutable bdsmcore::ForkLock lock_;
};

template <class T>
void bind_case(py::module_& m, const char* name) {
  using C = PyCaseNoise<T>;
  using N = bdsm::CaseNoise<T>;
  py::class_<C>(m, name,
                "Case bank struck by the action (ADR-0002 I7): key bottoming, hammer return and pedal "
                "impacts as Hunt-Crossley contacts into a 64-mode placeholder case, heard by the board "
                "stand-in's two virtual mics [Pa]. Events take effect before sample `offset` of the "
                "next process() block (an offset past the block: at the next block's start).")
      .def(py::init([](double fs, int slots, double output_scale_fs_per_pa, double sleep_bound_dbfs,
                       double sleep_hold_s, std::uint64_t seed) {
             return std::make_unique<C>(
                 make_spec(fs, slots, output_scale_fs_per_pa, sleep_bound_dbfs, sleep_hold_s, seed));
           }),
           py::arg("fs") = 48000.0, py::arg("slots") = 24, py::arg("output_scale_fs_per_pa") = 1.0,
           py::arg("sleep_bound_dbfs") = -110.0, py::arg("sleep_hold_s") = 0.05,
           py::arg("seed") = bdsm::CaseBankSpec{}.seed)
      .def("key_bottom", &C::key_bottom, py::arg("midi_note"), py::arg("key_speed_mps"),
           py::arg("offset") = 0,
           "Queue a key bottoming (MIDI 21-108, speed in (0, 100] m/s); False if refused")
      .def("hammer_return", &C::hammer_return, py::arg("midi_note"), py::arg("hammer_mass_kg"),
           py::arg("hammer_speed_mps"), py::arg("offset") = 0,
           "Queue a hammer landing on the action rail's felt; False if refused")
      .def("pedal_impact", &C::pedal_impact, py::arg("pedal"), py::arg("press"), py::arg("speed_mps"),
           py::arg("offset") = 0, "Queue a pedal landing on its down (press) or up stop; False if refused")
      .def("process", &C::process, py::arg("n"), py::arg("telemetry") = false, py::arg("audit") = false)
      .def("reset", &C::reset)
      .def(
          "key_speed_for_hammer", [](const C& c, double v) { return c.spec().key_speed_for_hammer(v); },
          py::arg("hammer_speed_mps"))
      .def_property_readonly("books", &C::books)
      .def_property_readonly("energy",
                             [](const C& c) { return c.query([](const N& x) { return x.energy(); }); })
      .def_property_readonly("idle", [](const C& c) { return c.query([](const N& x) { return x.idle(); }); })
      .def_property_readonly("mics", [](const C& c) { return c.query([](const N& x) { return x.mics(); }); })
      .def_property_readonly(
          "active_impacts", [](const C& c) { return c.query([](const N& x) { return x.active_impacts(); }); })
      .def_property_readonly(
          "pending_events", [](const C& c) { return c.query([](const N& x) { return x.pending_events(); }); })
      .def_property_readonly("sleep_energy",
                             [](const C& c) { return c.query([](const N& x) { return x.sleep_energy(); }); })
      .def_property_readonly("sample_time",
                             [](const C& c) { return c.query([](const N& x) { return x.sample_time(); }); })
      .def_property_readonly(
          "solver_failures",
          [](const C& c) { return c.query([](const N& x) { return x.solver_failures(); }); })
      .def_property_readonly("joint_solves",
                             [](const C& c) { return c.query([](const N& x) { return x.joint_solves(); }); })
      .def_property_readonly("steals",
                             [](const C& c) { return c.query([](const N& x) { return x.steals(); }); })
      .def_property_readonly(
          "dropped_events", [](const C& c) { return c.query([](const N& x) { return x.dropped_events(); }); })
      .def_property_readonly("mic_distance_m", [](const C& c) {
        const auto d = c.query([](const N& x) {
          std::array<double, bdsm::CaseBankSpec::kMaxMics + 1> r{};
          r[0] = x.mics();
          for (int m = 0; m < x.mics(); ++m)
            r[static_cast<std::size_t>(m) + 1] = x.description().mic_distance_m[m];
          return r;
        });
        py::list out;
        for (int m = 0; m < static_cast<int>(d[0]); ++m) out.append(d[static_cast<std::size_t>(m) + 1]);
        return out;
      });
}

}  // namespace

void bind_case_noise(py::module_& m) {
  m.def("case_bank", &case_bank_dict, py::arg("seed") = bdsm::CaseBankSpec{}.seed,
        "The placeholder case description (ADR-0002 I7) as a dict of numpy arrays");
  // CaseNoiseF and CaseNoiseD in every build; CaseNoise is a second name of the audio path's
  // (bdsm::sample_t), as for StringKey.
  bind_case<float>(m, "CaseNoiseF");
  bind_case<double>(m, "CaseNoiseD");
  m.attr("CaseNoise") = m.attr(std::is_same_v<bdsm::sample_t, double> ? "CaseNoiseD" : "CaseNoiseF");
}
