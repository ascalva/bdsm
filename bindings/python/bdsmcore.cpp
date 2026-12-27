// bdsmcore: Python bindings for the core. The plugin layer and these bindings only
// translate; all DSP lives in core/.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "bdsm/assemblies/board_standin.hpp"
#include "bdsm/assemblies/bridge_key.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/assemblies/standin_board.hpp"
#include "bdsm/assemblies/string_key.hpp"
#include "bdsm/assemblies/substep_table.hpp"
#include "bdsm/assemblies/synthetic_board.hpp"
#include "bdsm/config.hpp"
#include "bdsm/pools/fork_guard.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/orthotropic_plate.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/version.hpp"

#include "fork_lock.hpp"
#include "key_pool.hpp"

namespace py = pybind11;

void bind_case_noise(py::module_& m);  // case_noise.cpp
void bind_piano(py::module_& m);       // piano.cpp
void bind_tuning(py::module_& m);      // tuning.cpp

namespace {

void check(bdsm::Status s, const char* what) {
  if (s != bdsm::Status::ok) throw std::runtime_error(std::string(what) + ": " + bdsm::to_string(s));
}

/// Reject a spec before StringKey<T>::required_bytes reads it: required_bytes runs before
/// init() checks the spec, and it reads spec.strings[i] and spec.detune_cents[i] for every
/// i < unison (fixed arrays of kMaxUnison), so a bad unison is an out-of-bounds read.
void validate_key_spec(const bdsm::StringKeySpec& spec) {
  constexpr int kMax = bdsm::StringKeySpec::kMaxUnison;
  if (spec.unison < 1 || spec.unison > kMax)
    throw std::invalid_argument("StringKeySpec.unison must be 1.." + std::to_string(kMax) + ", got " +
                                std::to_string(spec.unison));
  if (!std::isfinite(spec.fs) || !(spec.fs > 0.0))
    throw std::invalid_argument("StringKeySpec.fs must be a positive, finite sample rate");
}

/// What a key's pool has done, as Python's dict (the pool_stats properties' docstring). With the GIL held.
py::dict stats_dict(const bdsmcore::PoolStats& s) {
  py::list units;
  for (int p = 0; p < s.threads; ++p) units.append(s.units[static_cast<std::size_t>(p)]);
  py::dict d;
  d["threads"] = s.threads;
  d["blocks"] = s.blocks;
  d["joins"] = s.joins;
  d["units"] = units;
  return d;
}

/// One StringKey owned by Python. render() releases the GIL, so the GIL no longer
/// serializes calls on one key: every method takes the key's lock (fork_lock.hpp). The lock is
/// always taken after the GIL is released and released before the GIL is re-acquired, so no
/// thread waits for one while holding the other (no lock-order deadlock), and separate
/// keys still render in parallel threads. With threads above 1 the key has a pool of its own
/// (key_pool.hpp), whose workers share each render's work with the thread that called it.
template <class T>
class PyStringKey {
 public:
  PyStringKey(const bdsm::StringKeySpec& asked, int threads) : pool_(threads) {
    validate_key_spec(asked);
    bdsm::StringKeySpec spec = asked;
    bdsmcore::set_max_participants(spec, threads);
    // Name the first out-of-range field instead of a bare 'init: invalid_argument'.
    if (const char* field = bdsm::StringKey<T>::invalid_field(spec))
      throw std::invalid_argument(std::string("StringKeySpec.") + field + " is out of range");
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::StringKey<T>::required_bytes(spec));
    key_ = std::make_unique<bdsm::StringKey<T>>();
    check(key_->init(*arena_, spec), "StringKey.init");
    unison_ = spec.unison;
    pool_.start(*key_);
  }

  /// The core's result: false when it ignored the strike (a speed that is not finite and in
  /// (0, HammerSpec::kMaxSpeedMps] = (0, 100] m/s).
  bool strike(double speed_mps) {
    return locked([speed_mps](bdsm::StringKey<T>& k) { return k.strike(speed_mps); });
  }
  bool strike_velocity(double midi_velocity) {
    return locked([midi_velocity](bdsm::StringKey<T>& k) { return k.strike_velocity(midi_velocity); });
  }

  /// Render n samples. Returns {"out": float32[n]} plus telemetry arrays when asked.
  py::dict render(int n, bool telemetry, bool audit) {
    if (n < 0) throw std::invalid_argument("n must be >= 0");
    py::array_t<float> out(n);
    bdsm::KeyTelemetry tel;
    py::dict result;
    if (telemetry) {
      const char* names[] = {"force",          "compression",  "hammer_velocity", "iterations",
                             "board_velocity", "bridge_force", "pickup"};
      float** slots[] = {&tel.force,          &tel.compression,  &tel.hammer_velocity, &tel.iterations,
                         &tel.board_velocity, &tel.bridge_force, &tel.pickup};
      for (int i = 0; i < 7; ++i) {
        py::array_t<float> a(n);
        *slots[i] = a.mutable_data();
        result[names[i]] = a;
      }
      py::array_t<double> energy_buf(n);
      tel.energy = energy_buf.mutable_data();
      result["energy"] = energy_buf;
    }
    if (audit) {
      py::array_t<double> balance_buf(n);
      tel.balance_error = balance_buf.mutable_data();
      result["balance_error"] = balance_buf;
    }
    float* const out_data = out.mutable_data();
    const bool observed = telemetry || audit;
    {
      // Release the GIL first, then lock: the hold is destroyed (unlocked) before
      // `release` re-acquires the GIL at the end of this scope.
      py::gil_scoped_release release;
      const bdsmcore::ForkHold hold(lock_, "key");
      bdsm::DenormalGuard guard;
      pool_.render(n, [&](int first, int count) {
        const bdsm::KeyTelemetry t = bdsmcore::from_sample(tel, first);
        const bdsm::KeyTelemetry* const tp = observed ? &t : nullptr;
        if (audit)
          key_->template process<true>(out_data + first, count, tp);
        else
          key_->template process<false>(out_data + first, count, tp);
        return key_->last_job_status();
      });
    }
    result["out"] = out;
    return result;
  }

  [[nodiscard]] double energy() const {
    return locked([](const bdsm::StringKey<T>& k) { return k.energy(); });
  }
  [[nodiscard]] std::uint64_t newton_failures() const {
    return locked([](const bdsm::StringKey<T>& k) { return k.newton_failures(); });
  }
  [[nodiscard]] std::uint64_t newton_iterations() const {
    return locked([](const bdsm::StringKey<T>& k) { return k.newton_iterations(); });
  }
  [[nodiscard]] double max_balance_error() const {
    return locked([](const bdsm::StringKey<T>& k) { return k.max_balance_error(); });
  }
  [[nodiscard]] int string_modes(int i) const {
    if (i < 0 || i >= unison_)
      throw std::out_of_range("unison_index must be 0.." + std::to_string(unison_ - 1) + ", got " +
                              std::to_string(i));
    return locked([i](const bdsm::StringKey<T>& k) { return k.string_modes(i); });
  }
  /// A copy of the spec the key was built from. The key never re-reads a changed spec:
  /// returning the internal one by reference let Python write into it (unison, gains,
  /// hammer mass) behind the state init() built from it.
  [[nodiscard]] bdsm::StringKeySpec spec() const {
    return locked([](const bdsm::StringKey<T>& k) { return k.spec(); });
  }
  /// The threads a render uses (KeyPool::threads).
  [[nodiscard]] int threads() const {
    return locked([this](const bdsm::StringKey<T>&) { return pool_.threads(); });
  }
  [[nodiscard]] py::dict pool_stats() const {
    return stats_dict(locked([this](const bdsm::StringKey<T>&) { return pool_.stats(); }));
  }

 private:
  /// f(key) with the GIL released and the lock held (see the class comment). `auto`
  /// returns f's result by value, so nothing refers into the key once the lock is free.
  template <class F>
  auto locked(F&& f) {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "key");
    return std::forward<F>(f)(*key_);
  }
  template <class F>
  auto locked(F&& f) const {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "key");
    return std::forward<F>(f)(std::as_const(*key_));
  }

  bdsmcore::KeyPool pool_;  ///< before the key, which is bound to it: the key goes first
  std::unique_ptr<bdsm::HeapArena> arena_;
  std::unique_ptr<bdsm::StringKey<T>> key_;
  int unison_ = 0;
  mutable bdsmcore::ForkLock lock_;
};

/// The docstrings of both kinds of key's threads and pool_stats.
constexpr const char* kThreadsDoc =
    "The threads a render uses, the calling one among them: the constructor's, or 1 in a child of\n"
    "os.fork() for a key made before it, whose other threads stayed in the parent";
constexpr const char* kPoolStatsDoc =
    "What the key's threads have done since it was made, a dict: \"threads\" (as the property);\n"
    "\"blocks\", the blocks of up to 1024 samples rendered on them; \"joins\", the other threads'\n"
    "arrivals, summed over the blocks; \"units\", the units of work each thread began, the calling\n"
    "one's first. A key of one thread counts none";

// The strike docstrings below state this bound as a number.
static_assert(bdsm::HammerSpec::kMaxSpeedMps == 100.0, "update the strike and strike_velocity docstrings");

template <class T>
void bind_key(py::module_& m, const char* name) {
  py::class_<PyStringKey<T>>(
      m, name,
      "One piano key: unison strings, hammer, one bridge segment on a lumped board.\n\n"
      "Calls on one key are serialized (render releases the GIL and holds the key's\n"
      "lock); render separate keys in separate threads to run in parallel. In a child of\n"
      "os.fork(), a key that another thread was using at the fork raises RuntimeError on\n"
      "every call that reads or steps it; any other goes on, on one thread, with the same\n"
      "output.")
      .def(py::init<const bdsm::StringKeySpec&, int>(), py::arg("spec"), py::arg("threads") = 1,
           "Build the key. threads, 1..64: the threads a render of it runs on, the calling one among\n"
           "them (the others are the key's own, and sleep between renders); the output is the same to\n"
           "the bit at every count. Raises ValueError for threads outside that range or naming the\n"
           "first out-of-range spec field, RuntimeError if init fails or a thread cannot be made")
      .def("strike", &PyStringKey<T>::strike, py::arg("speed_mps"),
           "Throw the hammer at the strings [m/s]. Returns True when the key took the strike, and\n"
           "False, changing nothing, unless speed_mps is finite and in (0, 100] m/s\n"
           "(HammerSpec::kMaxSpeedMps)")
      .def("strike_velocity", &PyStringKey<T>::strike_velocity, py::arg("midi_velocity"),
           "Strike with v = v_min (v_max/v_min)^(vel/127): v_min at velocity 0, v_max at 127.\n"
           "Returns True when the key took the strike, and False, changing nothing, unless that\n"
           "speed is finite and in (0, 100] m/s (HammerSpec::kMaxSpeedMps). A valid spec maps\n"
           "every velocity in 0..127 to such a speed; past that range the curve extrapolates")
      .def("render", &PyStringKey<T>::render, py::arg("n"), py::arg("telemetry") = false,
           py::arg("audit") = false)
      .def_property_readonly("energy", &PyStringKey<T>::energy)
      .def_property_readonly("newton_failures", &PyStringKey<T>::newton_failures)
      .def_property_readonly("newton_iterations", &PyStringKey<T>::newton_iterations)
      .def_property_readonly("max_balance_error", &PyStringKey<T>::max_balance_error)
      .def("string_modes", &PyStringKey<T>::string_modes, py::arg("unison_index") = 0,
           "Modes per polarization of unison string i (IndexError outside 0..unison-1)")
      .def_property_readonly("spec", &PyStringKey<T>::spec,
                             "A copy of the spec the key was built from; changing it does not change the key")
      .def_property_readonly("threads", &PyStringKey<T>::threads, kThreadsDoc)
      .def_property_readonly("pool_stats", &PyStringKey<T>::pool_stats, kPoolStatsDoc);
}

/// The board description as a dict of numpy arrays and lists (tests and tools).
py::dict board_dict(const bdsm::BoardStandinSpec& spec) {
  check(bdsm::validate(spec), "board_standin");
  bdsm::HeapArena arena(bdsm::board_standin_bytes(spec));
  bdsm::BoardStandin d;
  check(bdsm::make_board_standin(spec, arena, d), "board_standin");
  const auto N = static_cast<py::ssize_t>(d.modes);
  py::dict out;
  py::array_t<long long> mi(N), mj(N);
  py::array_t<double> kx(N), ky(N), f(N), sig(N), mass(N);
  for (py::ssize_t n = 0; n < N; ++n) {
    const bdsm::PlateMode& m = d.mode[static_cast<std::size_t>(n)];
    mi.mutable_at(n) = m.i;
    mj.mutable_at(n) = m.j;
    kx.mutable_at(n) = m.kx_rad_m;
    ky.mutable_at(n) = m.ky_rad_m;
    f.mutable_at(n) = m.freq_hz;
    sig.mutable_at(n) = m.decay_per_s;
    mass.mutable_at(n) = m.mass_kg;
  }
  out["i"] = mi;
  out["j"] = mj;
  out["kx"] = kx;
  out["ky"] = ky;
  out["freq_hz"] = f;
  out["decay_per_s"] = sig;
  out["mass_kg"] = mass;
  const auto P = static_cast<py::ssize_t>(d.ports());
  py::array_t<double> w({P, N});
  for (py::ssize_t p = 0; p < P; ++p)
    for (py::ssize_t n = 0; n < N; ++n)
      w.mutable_at(p, n) = d.weight_at(static_cast<int>(p), static_cast<int>(n));
  out["weights"] = w;
  const auto M = static_cast<py::ssize_t>(d.mics);
  py::array_t<double> ra({M, N}), rv({M, N}), dist(M);
  for (py::ssize_t m = 0; m < M; ++m) {
    dist.mutable_at(m) = d.mic_distance_m[m];
    for (py::ssize_t n = 0; n < N; ++n) {
      ra.mutable_at(m, n) = d.rad_accel_at(static_cast<int>(m), static_cast<int>(n));
      rv.mutable_at(m, n) = d.rad_vel_at(static_cast<int>(m), static_cast<int>(n));
    }
  }
  out["rad_accel"] = ra;
  out["rad_vel"] = rv;
  out["mic_distance_m"] = dist;
  py::array_t<long long> ns(bdsm::kBoardKeys);
  py::array_t<double> lx(bdsm::kBoardKeys), ly(bdsm::kBoardKeys);
  for (int k = 0; k < bdsm::kBoardKeys; ++k) {
    ns.mutable_at(k) = d.note_segment[k];
    lx.mutable_at(k) = d.landing_x_m[k];
    ly.mutable_at(k) = d.landing_y_m[k];
  }
  out["note_segment"] = ns;
  out["landing_x_m"] = lx;
  out["landing_y_m"] = ly;
  py::list segs;
  for (int k = 0; k < d.segments; ++k) {
    const bdsm::BoardSegment& g = d.segment[k];
    py::dict sd;
    sd["bridge"] = g.bridge == 0 ? "bass" : "treble";
    sd["first_note"] = g.first_note;
    sd["last_note"] = g.last_note;
    sd["strings"] = g.strings;
    sd["length_m"] = g.length_m;
    sd["centre"] = py::make_tuple(g.centre_x_m, g.centre_y_m);
    sd["h_dir"] = py::make_tuple(g.h_dir_x, g.h_dir_y);
    sd["lever_m"] = g.lever_m;
    sd["kappa_hb"] = g.kappa_hb;
    sd["r_v_kg_s"] = g.r_v_kg_s;
    sd["r_h_kg_s"] = g.r_h_kg_s;
    py::array_t<double> poly({static_cast<py::ssize_t>(g.vertex_count), static_cast<py::ssize_t>(2)});
    for (int v = 0; v < g.vertex_count; ++v) {
      poly.mutable_at(v, 0) = d.vertex_x_m[g.vertex_begin + v];
      poly.mutable_at(v, 1) = d.vertex_y_m[g.vertex_begin + v];
    }
    sd["polyline"] = poly;
    segs.append(sd);
  }
  out["segments"] = segs;
  out["dx"] = d.rigidities.dx_n_m;
  out["dy"] = d.rigidities.dy_n_m;
  out["hc"] = d.rigidities.hc_n_m;
  out["rho_h"] = d.rigidities.rho_h_kg_m2;
  out["mass_kg_total"] = d.rigidities.mass_kg;
  out["crown_omega2"] = d.rigidities.crown_omega2;
  out["modal_density_per_hz"] = d.modal_density_per_hz;
  out["resistance_kg_s"] = d.resistance_kg_s;
  out["max_freq_hz"] = d.max_freq_hz;
  out["loss_factor"] = d.loss_factor;
  return out;
}

/// One BridgeKey (ADR-0002 sections 4 and 5) on its own two-axis board, owned by Python: the
/// key's strings, each polarization on its own row of the note's segment (or `segment`); the
/// board the stand-in (board="standin", the default: board_standin.hpp, 81 modes, its bridges
/// laid through the strings of the piano `model`) or the ADR draft's synthetic board
/// (board="synthetic", for the tests that need its geometry), with
/// rocking scale s_r; the high-band elements of ADR-0002 section 5 (default_high_band) with
/// every R (and k_c, m_c) as the piano has it (standin_high_band_rules), or 4M/n times
/// high_band_scale where one is given, or no elements at 0; the FDN tail they drive
/// (fdn=True); the output "mics" (the two virtual mics: board radiation plus the calibrated
/// FDN, times mic_gain_per_pa) or "volume" (the volume-velocity proxy, times the spec's
/// output_gain). Calls are serialized, and its threads shared out, as PyStringKey's.
template <class T>
class PyBridgeKey {
 public:
  PyBridgeKey(const bdsm::StringKeySpec& key, int segment, double rocking_scale,
              std::optional<double> high_band_scale, const std::string& board, const std::string& output,
              bool fdn, double mic_gain_per_pa, int threads, bdsm::PianoModel model)
      : pool_(threads) {
    validate_key_spec(key);
    if (!(rocking_scale >= 0.0) || !std::isfinite(rocking_scale))
      throw std::invalid_argument("rocking_scale must be finite and >= 0");
    if (high_band_scale && (!(*high_band_scale >= 0.0) || !std::isfinite(*high_band_scale)))
      throw std::invalid_argument("high_band_scale must be None, or finite and >= 0");
    bdsm::BridgeKeySpec spec;
    spec.key = key;
    spec.segment = segment;
    spec.high_band = !high_band_scale || *high_band_scale > 0.0;
    spec.high_band_rules = bdsm::standin_high_band_rules();
    if (high_band_scale && spec.high_band) {
      spec.high_band_rules.resistance_scale = *high_band_scale;
      spec.high_band_rules.middle_scale = 1.0;  // the one given holds for every segment
    }
    spec.fdn = fdn;
    spec.mic_gain_per_pa = mic_gain_per_pa;
    bdsmcore::set_max_participants(spec, threads);
    if (output == "mics")
      spec.output = bdsm::BridgeKeyOutput::mics;
    else if (output == "volume")
      spec.output = bdsm::BridgeKeyOutput::volume_velocity;
    else
      throw std::invalid_argument("output must be \"mics\" or \"volume\"");
    if (board == "standin") {
      bdsm::BoardStandinSpec bs = bdsm::default_board_standin(model);
      bs.bridges.rocking_scale = rocking_scale;
      const std::size_t board_bytes = bdsm::StandinBoard::required_bytes(bs);
      if (board_bytes == 0) throw std::invalid_argument("the board stand-in's spec is out of range");
      board_arena_ = std::make_unique<bdsm::HeapArena>(board_bytes);
      standin_ = std::make_unique<bdsm::StandinBoard>();
      check(standin_->init(*board_arena_, bs), "StandinBoard.init");
      description_ = standin_->description();
    } else if (board == "synthetic") {
      bdsm::SyntheticBoardSpec bs;
      bs.rocking_scale = rocking_scale;
      const std::size_t board_bytes = bdsm::SyntheticBoard::required_bytes(bs);
      if (board_bytes == 0) throw std::invalid_argument("rocking_scale must be finite and >= 0");
      board_arena_ = std::make_unique<bdsm::HeapArena>(board_bytes);
      synthetic_ = std::make_unique<bdsm::SyntheticBoard>();
      check(synthetic_->init(*board_arena_, bs), "SyntheticBoard.init");
      description_ = synthetic_->description();
    } else {
      throw std::invalid_argument("board must be \"standin\" or \"synthetic\"");
    }
    const bdsm::BoardDescription& d = description_;
    if (const char* field = bdsm::BridgeKey<T>::invalid_field(spec, d)) {
      // "output" past the string check above: the mics on a board without mics.
      if (std::string(field) == "output")
        throw std::invalid_argument("BridgeKey: output \"mics\" needs a board with mics; board=\"" + board +
                                    "\" has none (use output=\"volume\")");
      throw std::invalid_argument(std::string("BridgeKey: ") + field + " is out of range");
    }
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::BridgeKey<T>::required_bytes(spec, d));
    key_ = std::make_unique<bdsm::BridgeKey<T>>();
    check(key_->init(*arena_, spec, d), "BridgeKey.init");
    segment_ = key_->segment();
    pool_.start(*key_);
  }

  bool strike(double speed_mps) {
    return locked([speed_mps](bdsm::BridgeKey<T>& k) { return k.strike(speed_mps); });
  }
  bool strike_velocity(double midi_velocity) {
    return locked([midi_velocity](bdsm::BridgeKey<T>& k) { return k.strike_velocity(midi_velocity); });
  }

  /// Render n samples: {"out" and "out1": the two output channels (mic 0 and mic 1 x
  /// mic_gain_per_pa, or the proxy x output_gain on both), "radiation0/1" and "fdn0/1" (each
  /// mic's board radiation and calibrated FDN part [Pa], before mic_gain_per_pa), "vertical",
  /// "horizontal" (the segment's velocities), "volume", "force"} as float32, plus
  /// "balance_error" (the combined audit) and "high_band" (the elements' absorbed energy per
  /// step [J]) and "fdn_energy" (float64) with audit, and with drive "drive": the high-passed
  /// FDN drive, n x elements float32 (element i on column i).
  py::dict render(int n, bool audit, bool drive) {
    if (n < 0) throw std::invalid_argument("n must be >= 0");
    py::dict result;
    py::array_t<float> out(n), out1(n), vertical(n), horizontal(n), volume(n), force(n);
    py::array_t<float> rad0(n), rad1(n), fdn0(n), fdn1(n);
    bdsm::BridgeKeyTelemetry tel;
    tel.radiation[0] = rad0.mutable_data();
    tel.radiation[1] = rad1.mutable_data();
    tel.fdn[0] = fdn0.mutable_data();
    tel.fdn[1] = fdn1.mutable_data();
    tel.vertical = vertical.mutable_data();
    tel.horizontal = horizontal.mutable_data();
    tel.volume = volume.mutable_data();
    tel.force = force.mutable_data();
    if (audit) {
      py::array_t<double> balance(n), high_band(n), fdn_energy(n);
      tel.balance_error = balance.mutable_data();
      tel.high_band = high_band.mutable_data();
      tel.fdn_energy = fdn_energy.mutable_data();
      result["balance_error"] = balance;
      result["high_band"] = high_band;
      result["fdn_energy"] = fdn_energy;
    }
    const int channels = high_band_elements();
    std::unique_ptr<bdsm::HeapArena> drive_arena;
    bdsm::FdnDriveBuffer buffer;
    if (drive && channels > 0 && n > 0) {
      drive_arena = std::make_unique<bdsm::HeapArena>(bdsm::FdnDriveBuffer::required_bytes(channels, n));
      check(buffer.init(*drive_arena, channels, n), "FdnDriveBuffer.init");
      tel.drive = &buffer;
    }
    float* const out_data = out.mutable_data();
    float* const out1_data = out1.mutable_data();
    {
      py::gil_scoped_release release;
      const bdsmcore::ForkHold hold(lock_, "key");
      bdsm::DenormalGuard guard;
      pool_.render(n, [&](int first, int count) {
        const bdsm::BridgeKeyTelemetry t = bdsmcore::from_sample(tel, first);
        if (audit)
          key_->template process<true>(out_data + first, out1_data + first, count, &t);
        else
          key_->template process<false>(out_data + first, out1_data + first, count, &t);
        return key_->last_job_status();
      });
    }
    result["out"] = out;
    result["out1"] = out1;
    result["radiation0"] = rad0;
    result["radiation1"] = rad1;
    result["fdn0"] = fdn0;
    result["fdn1"] = fdn1;
    result["vertical"] = vertical;
    result["horizontal"] = horizontal;
    result["volume"] = volume;
    result["force"] = force;
    if (drive) {
      py::array_t<float> d({n, channels});
      float* p = d.mutable_data();
      for (int k = 0; k < n; ++k)
        for (int c = 0; c < channels; ++c)
          p[static_cast<std::size_t>(k) * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)] =
              tel.drive != nullptr ? buffer.at(k, c) : 0.0f;
      result["drive"] = d;
    }
    return result;
  }

  [[nodiscard]] double max_balance_error() const {
    return locked([](const bdsm::BridgeKey<T>& k) { return k.max_balance_error(); });
  }
  [[nodiscard]] double energy() const {
    return locked([](const bdsm::BridgeKey<T>& k) { return k.energy(); });
  }
  [[nodiscard]] int segment() const { return segment_; }
  [[nodiscard]] int board_modes() const {
    return locked([](const bdsm::BridgeKey<T>& k) { return k.bridge().board().modes(); });
  }
  [[nodiscard]] int high_band_elements() const {
    return locked([](const bdsm::BridgeKey<T>& k) { return k.bridge().high_band_elements(); });
  }
  [[nodiscard]] int fdn_lines() const {
    return locked(
        [](const bdsm::BridgeKey<T>& k) { return k.tail().ready() ? k.tail().network().lines() : 0; });
  }
  [[nodiscard]] double fdn_energy() const {
    return locked([](const bdsm::BridgeKey<T>& k) { return k.fdn_energy(); });
  }
  [[nodiscard]] double fdn_length_spread() const {
    return locked([](const bdsm::BridgeKey<T>& k) {
      return k.tail().ready() ? k.tail().network().length_spread() : 0.0;
    });
  }
  [[nodiscard]] double mic_gain_per_pa() const {
    return locked([](const bdsm::BridgeKey<T>& k) { return k.spec().mic_gain_per_pa; });
  }
  [[nodiscard]] py::tuple fdn_gain() const {
    // Read under the lock (GIL released), build the Python tuple after, with the GIL held.
    const std::pair<double, double> g = locked(
        [](const bdsm::BridgeKey<T>& k) { return std::pair<double, double>(k.fdn_gain(0), k.fdn_gain(1)); });
    return py::make_tuple(g.first, g.second);
  }
  /// The threads a render uses (KeyPool::threads).
  [[nodiscard]] int threads() const {
    return locked([this](const bdsm::BridgeKey<T>&) { return pool_.threads(); });
  }
  [[nodiscard]] py::dict pool_stats() const {
    return stats_dict(locked([this](const bdsm::BridgeKey<T>&) { return pool_.stats(); }));
  }

 private:
  /// Run f on the key under its lock with the GIL released: f must return plain C++ values,
  /// never a Python object (creating one without the GIL crashes the interpreter).
  template <class F>
  auto locked(F&& f) {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "key");
    return std::forward<F>(f)(*key_);
  }
  template <class F>
  auto locked(F&& f) const {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "key");
    return std::forward<F>(f)(std::as_const(*key_));
  }

  bdsmcore::KeyPool pool_;  ///< before the key, which is bound to it: the key goes first
  std::unique_ptr<bdsm::HeapArena> board_arena_;
  std::unique_ptr<bdsm::StandinBoard> standin_;
  std::unique_ptr<bdsm::SyntheticBoard> synthetic_;
  bdsm::BoardDescription description_;
  std::unique_ptr<bdsm::HeapArena> arena_;
  std::unique_ptr<bdsm::BridgeKey<T>> key_;
  int segment_ = 0;
  mutable bdsmcore::ForkLock lock_;
};

template <class T>
void bind_bridge_key(py::module_& m, const char* name) {
  py::class_<PyBridgeKey<T>>(
      m, name,
      "One piano key on a two-axis bridge segment of the board stand-in (or the\n"
      "synthetic draft board), ADR-0002 sections 4 and 5: each polarization on its own\n"
      "row, rocking couples them; the high band rings through the FDN; two mics.\n"
      "Calls from several threads, and in a child of os.fork(), as StringKey's")
      .def(py::init<const bdsm::StringKeySpec&, int, double, std::optional<double>, const std::string&,
                    const std::string&, bool, double, int, bdsm::PianoModel>(),
           py::arg("spec"), py::arg("segment") = -1, py::arg("rocking_scale") = 1.0,
           py::arg("high_band_scale") = py::none(), py::arg("board") = "standin", py::arg("output") = "mics",
           py::arg("fdn") = true, py::arg("mic_gain_per_pa") = bdsm::kBridgeKeyMicGainPerPa,
           py::arg("threads") = 1, py::arg("model") = bdsm::PianoModel::grand_211,
           "Build the key and its board. segment -1: the note's segment. high_band_scale: the high-band\n"
           "elements' R (and k_c, m_c) as a multiple of the smooth plate's R_v = 4M/n on every segment;\n"
           "None, the default, as the piano has it (3, and 1.5 from C3 to B5); 0 removes them.\n"
           "board: \"standin\" or \"synthetic\" (the ADR draft's geometry, no mics). output: \"mics\"\n"
           "or \"volume\" (the proxy; the synthetic board needs it).\n"
           "fdn: the FDN tail the elements drive, or the key without it. mic_gain_per_pa: the mics\n"
           "output's gain, full scale per pascal (0.22: an ff C4 peaks at -7.3 dBFS; the whole piano has\n"
           "a gain of its own); the volume proxy keeps spec.output_gain.\n"
           "threads: as StringKey's, the same output at every count. model: the piano whose strings\n"
           "land on the stand-in's bridges. Raises ValueError naming an out-of-range field or for\n"
           "threads outside 1..64, RuntimeError if init fails or a thread cannot be made")
      .def("strike", &PyBridgeKey<T>::strike, py::arg("speed_mps"))
      .def("strike_velocity", &PyBridgeKey<T>::strike_velocity, py::arg("midi_velocity"))
      .def("render", &PyBridgeKey<T>::render, py::arg("n"), py::arg("audit") = false,
           py::arg("drive") = false)
      .def_property_readonly("max_balance_error", &PyBridgeKey<T>::max_balance_error)
      .def_property_readonly("energy", &PyBridgeKey<T>::energy)
      .def_property_readonly("segment", &PyBridgeKey<T>::segment)
      .def_property_readonly("board_modes", &PyBridgeKey<T>::board_modes)
      .def_property_readonly("high_band_elements", &PyBridgeKey<T>::high_band_elements)
      .def_property_readonly("fdn_lines", &PyBridgeKey<T>::fdn_lines)
      .def_property_readonly("fdn_energy", &PyBridgeKey<T>::fdn_energy)
      .def_property_readonly("fdn_length_spread", &PyBridgeKey<T>::fdn_length_spread,
                             "The spread the FDN's line lengths use (0 without the network): 0.5, or the\n"
                             "smallest wider one on the 0.01 grid with a set of lines for n fs")
      .def_property_readonly("fdn_gain", &PyBridgeKey<T>::fdn_gain)
      .def_property_readonly("mic_gain_per_pa", &PyBridgeKey<T>::mic_gain_per_pa,
                             "The mics output's gain, full scale per pascal at the mics")
      .def_property_readonly("threads", &PyBridgeKey<T>::threads, kThreadsDoc)
      .def_property_readonly("pool_stats", &PyBridgeKey<T>::pool_stats, kPoolStatsDoc);
}

}  // namespace

PYBIND11_MODULE(bdsmcore, m) {
  m.doc() = "Physical-modeling engine core (bdsm) bindings";
  // Before any key or pool: from here a child of fork() knows that it is one, and refuses the objects that
  // were in use at the fork instead of waiting for them; and no object's lock changes hands during the copy
  // (fork_lock.hpp).
  check(bdsm::pools::install_fork_guard(), "bdsmcore cannot register its fork handler");
  if (!bdsmcore::ForkGate::install()) throw std::runtime_error("bdsmcore cannot register its fork gate");
  m.def("version", &bdsm::version, "Engine version string");
  m.def("sample_type", &bdsm::sample_type_name, "Audio-path sample type of this build");
  m.attr("CONTROL_PERIOD") = bdsm::kControlPeriod;
  m.attr("MAX_THREADS") = bdsmcore::KeyPool::Pool::kMaxParticipants;  // the keys' threads=
  m.def(
      "performance_cluster_cores", [] { return bdsm::pools::read_topology().cluster_cores; },
      "The cores of one performance cluster of this machine, those that share an L2 cache: a sensible\n"
      "most for the threads of a render with enough work to share, a whole piano's (threads that span\n"
      "two clusters take about three times as long to join). On Linux, the CPUs the calling thread may\n"
      "use");

  py::class_<bdsm::StringPartial>(
      m, "StringPartial",
      "One partial of a string whose two ends are held. Its shape at the fraction x of\n"
      "the string is sin(wave x + phase), on a wound string between its bare ends")
      .def_readonly("freq_hz", &bdsm::StringPartial::freq_hz)
      .def_readonly("decay_per_s", &bdsm::StringPartial::decay_per_s)
      .def_readonly("mass_kg", &bdsm::StringPartial::mass_kg)
      .def_readonly("boundary_kg", &bdsm::StringPartial::boundary_kg,
                    "Its pull on the bridge's end over omega^2")
      .def_readonly("wave", &bdsm::StringPartial::wave)
      .def_readonly("phase", &bdsm::StringPartial::phase);

  py::class_<bdsm::StringPhysics>(m, "StringPhysics")
      .def(py::init<>())
      .def_readwrite("length_m", &bdsm::StringPhysics::length_m)
      .def_readwrite("core_diameter_m", &bdsm::StringPhysics::core_diameter_m)
      .def_readwrite("density_kg_m3", &bdsm::StringPhysics::density_kg_m3)
      .def_readwrite("youngs_pa", &bdsm::StringPhysics::youngs_pa)
      .def_readwrite("tension_n", &bdsm::StringPhysics::tension_n)
      .def_readwrite("winding_mass_kg_m", &bdsm::StringPhysics::winding_mass_kg_m)
      .def_readwrite("b1", &bdsm::StringPhysics::b1)
      .def_readwrite("b2", &bdsm::StringPhysics::b2)
      .def_readwrite("loss_law", &bdsm::StringPhysics::loss_law)
      .def_readwrite("loss_q", &bdsm::StringPhysics::loss_q)
      .def_readwrite("loss_bending", &bdsm::StringPhysics::loss_bending)
      .def_readwrite("loss_winding", &bdsm::StringPhysics::loss_winding)
      .def_readwrite("loss_ends_m_n", &bdsm::StringPhysics::loss_ends_m_n)
      .def_readwrite("rod", &bdsm::StringPhysics::rod)
      .def_readwrite("shear_pa", &bdsm::StringPhysics::shear_pa)
      .def_readwrite("bare_near_m", &bdsm::StringPhysics::bare_near_m)
      .def_readwrite("bare_bridge_m", &bdsm::StringPhysics::bare_bridge_m)
      .def_readwrite("winding_stiffens", &bdsm::StringPhysics::winding_stiffens)
      .def_readwrite("max_freq_hz", &bdsm::StringPhysics::max_freq_hz)
      .def_readwrite("max_modes", &bdsm::StringPhysics::max_modes)
      .def_property_readonly("mu", &bdsm::string_mu)
      .def_property_readonly("f0", &bdsm::string_f0)
      .def_property_readonly("inharmonicity", &bdsm::string_inharmonicity)
      .def_property_readonly("end_mass_kg", &bdsm::string_end_mass_kg)
      .def_property_readonly("valid", &bdsm::string_physics_valid)
      .def("partial", &bdsm::string_partial, py::arg("n"))
      .def("mode_freq", &bdsm::string_mode_freq, py::arg("n"))
      .def("mode_decay", &bdsm::string_mode_decay, py::arg("n"))
      .def("mode_count", &bdsm::string_mode_count, py::arg("fs"))
      .def("tension_for_f0", &bdsm::string_tension_for_f0, py::arg("f0_hz"))
      .def("tension_for_f1", &bdsm::string_tension_for_f1, py::arg("f1_hz"))
      .def("tension_for_partial", &bdsm::string_tension_for_partial, py::arg("n"), py::arg("f_hz"))
      .def("partial_cents", &bdsm::string_partial_cents, py::arg("n"))
      .def_property_readonly("strength_share", &bdsm::string_strength_share);

  py::class_<bdsm::HammerSpec>(m, "HammerSpec")
      .def(py::init<>())
      .def_readwrite("mass_kg", &bdsm::HammerSpec::mass_kg)
      .def_readwrite("felt_force_1mm_n", &bdsm::HammerSpec::felt_force_1mm_n)
      .def_readwrite("felt_alpha", &bdsm::HammerSpec::felt_alpha)
      .def_readwrite("felt_lambda_s_m", &bdsm::HammerSpec::felt_lambda_s_m)
      .def_readwrite("strike_position", &bdsm::HammerSpec::strike_position)
      .def_readwrite("horizontal_fraction", &bdsm::HammerSpec::horizontal_fraction)
      .def_readwrite("v_min_mps", &bdsm::HammerSpec::v_min_mps)
      .def_readwrite("v_max_mps", &bdsm::HammerSpec::v_max_mps)
      .def_readwrite("catch_distance_m", &bdsm::HammerSpec::catch_distance_m)
      .def_readwrite("width_m", &bdsm::HammerSpec::width_m)
      .def("speed_for_velocity", &bdsm::HammerSpec::speed_for_velocity, py::arg("midi_velocity"));

  py::class_<bdsm::LumpedBoardSpec>(m, "LumpedBoardSpec")
      .def(py::init<>())
      .def_readwrite("mass_kg", &bdsm::LumpedBoardSpec::mass_kg)
      .def_readwrite("resistance_kg_s", &bdsm::LumpedBoardSpec::resistance_kg_s)
      .def_readwrite("stiffness_n_m", &bdsm::LumpedBoardSpec::stiffness_n_m);

  py::class_<bdsm::StringKeySpec>(m, "StringKeySpec")
      .def(py::init<>())
      .def_readwrite("midi_note", &bdsm::StringKeySpec::midi_note)
      .def_readwrite("unison", &bdsm::StringKeySpec::unison)
      .def_readwrite("hammer", &bdsm::StringKeySpec::hammer)
      .def_readwrite("board", &bdsm::StringKeySpec::board)
      .def_readwrite("horizontal_admittance_factor", &bdsm::StringKeySpec::horizontal_admittance_factor)
      .def_readwrite("polarization_detune_cents", &bdsm::StringKeySpec::polarization_detune_cents)
      .def_readwrite("pickup_position", &bdsm::StringKeySpec::pickup_position)
      .def_readwrite("output_gain", &bdsm::StringKeySpec::output_gain)
      .def_readwrite("attach_to_board", &bdsm::StringKeySpec::attach_to_board)
      .def_readwrite("fs", &bdsm::StringKeySpec::fs)
      .def_readwrite("substeps", &bdsm::StringKeySpec::substeps)
      .def_readwrite("added_partial", &bdsm::StringKeySpec::added_partial)
      .def_property(
          "strings",
          [](const bdsm::StringKeySpec& s) {
            return std::vector<bdsm::StringPhysics>(s.strings, s.strings + bdsm::StringKeySpec::kMaxUnison);
          },
          [](bdsm::StringKeySpec& s, const std::vector<bdsm::StringPhysics>& v) {
            if (v.size() != bdsm::StringKeySpec::kMaxUnison)
              throw std::invalid_argument("need 3 StringPhysics");
            for (int i = 0; i < bdsm::StringKeySpec::kMaxUnison; ++i)
              s.strings[i] = v[static_cast<std::size_t>(i)];
          })
      .def_property(
          "detune_cents",
          [](const bdsm::StringKeySpec& s) {
            return std::vector<double>(s.detune_cents, s.detune_cents + bdsm::StringKeySpec::kMaxUnison);
          },
          [](bdsm::StringKeySpec& s, const std::vector<double>& v) {
            if (v.size() != bdsm::StringKeySpec::kMaxUnison) throw std::invalid_argument("need 3 values");
            for (int i = 0; i < bdsm::StringKeySpec::kMaxUnison; ++i)
              s.detune_cents[i] = v[static_cast<std::size_t>(i)];
          })
      .def("set_string", [](bdsm::StringKeySpec& s, int i, const bdsm::StringPhysics& p) {
        if (i < 0 || i >= bdsm::StringKeySpec::kMaxUnison) throw std::out_of_range("unison index");
        s.strings[i] = p;
      });

  py::enum_<bdsm::PianoModel>(m, "PianoModel", "The pianos whose strings and hammers the engine knows")
      .value("grand_211", bdsm::PianoModel::grand_211, "A grand of 211 cm, with the strings of a Steinway B")
      .value("grand_274", bdsm::PianoModel::grand_274,
             "A concert grand of 274 cm, with the strings of one built in Hamburg");
  m.def("first_treble_note", &bdsm::first_treble_note, py::arg("model") = bdsm::PianoModel::grand_211,
        "The lowest MIDI note on the long bridge of a piano");
  m.def("default_piano_key", &bdsm::default_piano_key, py::arg("midi_note"), py::arg("fs") = 48000.0,
        py::arg("model") = bdsm::PianoModel::grand_211,
        "One key of a piano (strings, hammer), with the lumped board for a key alone");
  m.def("midi_note_hz", &bdsm::midi_note_hz, py::arg("midi_note"), py::arg("a4_hz") = 440.0);
  m.def(
      "default_bridge_key",
      [](int midi_note, double fs, bdsm::PianoModel model) {
        return bdsm::default_bridge_key(midi_note, fs, -1, model).key;
      },
      py::arg("midi_note"), py::arg("fs") = 48000.0, py::arg("model") = bdsm::PianoModel::grand_211,
      "default_piano_key with the two-axis defaults (ADR-0002 Q5): polarization detune 0.0, signed\n"
      "horizontal_fraction +0.05");
  m.def("hammer_tilt_rad", &bdsm::hammer_tilt_rad, py::arg("horizontal_fraction"),
        "The hammer's tilt sign(h) atan2(|h|, 1 - |h|) [rad] (ADR-0002 4.3)");

  // Every build has the float and the double keys, StringKeyF and StringKeyD (BridgeKeyF and
  // BridgeKeyD). StringKey and BridgeKey are the audio path's (bdsm::sample_t): the double ones,
  // or the float ones in the float configuration (BDSM_FLOAT). pybind11 registers a C++ type
  // once, so each is a second name of one class, not a class of its own.
  bind_key<float>(m, "StringKeyF");
  bind_key<double>(m, "StringKeyD");
  bind_bridge_key<float>(m, "BridgeKeyF");
  bind_bridge_key<double>(m, "BridgeKeyD");
  static_assert(std::is_same_v<bdsm::sample_t, float> || std::is_same_v<bdsm::sample_t, double>);
  constexpr bool kDouble = std::is_same_v<bdsm::sample_t, double>;
  m.attr("StringKey") = m.attr(kDouble ? "StringKeyD" : "StringKeyF");
  m.attr("BridgeKey") = m.attr(kDouble ? "BridgeKeyD" : "BridgeKeyF");

  m.def("substep_count", &bdsm::substep_count, py::arg("midi_note"), py::arg("fs"),
        py::arg("e_tol_db") = bdsm::kSubstepDefaultTolDb, py::arg("k_max") = bdsm::kSubstepTableKMax,
        py::arg("model") = bdsm::PianoModel::grand_211,
        "Sub-steps of a key's hammer contact at host rate fs (ADR-0002 6.7): the least K <= k_max\n"
        "whose measured error e(K) is at most e_tol_db, from the selection table (1: the host rate)");
  m.def("tuned_substep_count", &bdsm::tuned_substep_count, py::arg("midi_note"), py::arg("fs"),
        py::arg("cents"), py::arg("model") = bdsm::PianoModel::grand_211,
        "The same for a tolerance of 1 dB and strings that are tuned so many cents above their usual pitch\n"
        "(ADR-0013 6.2): the measured K every 50 cents, the largest of the four around in between");
  m.def("substep_error_db", &bdsm::substep_error_db, py::arg("midi_note"), py::arg("fs"), py::arg("substeps"),
        py::arg("model") = bdsm::PianoModel::grand_211,
        "The selection table's e(K) [dB] of a key at a table rate (44.1, 48, 88.2, 96 kHz), K in\n"
        "[1, 8]: the worst octave band of an ff strike against K = 16; NaN where not measured");
  py::enum_<bdsm::ModeRole>(m, "ModeRole", "Where a pole-matched mode's level is exact (ADR-0005)")
      .value("plain", bdsm::ModeRole::plain, "the modal mass as given")
      .value("quasistatic", bdsm::ModeRole::quasistatic,
             "driven far below its resonance: the compliance at rest is the physical one");
  m.def(
      "design_resonant_mode",
      [](double f, double decay, double mass, double fs, bdsm::ModeRole role) {
        bdsm::ModeCoeffs c;
        check(bdsm::design_resonant_mode(f, decay, mass, fs, role, c), "design_resonant_mode");
        py::dict d;
        d["c_q"] = c.c_q;
        d["delta"] = c.delta;
        d["y0"] = c.y0;
        d["mass"] = c.mass;
        d["stiffness"] = c.stiffness;
        d["damping"] = c.damping;
        return d;
      },
      py::arg("freq_hz"), py::arg("decay_per_s"), py::arg("mass_kg"), py::arg("fs"),
      py::arg("role") = bdsm::ModeRole::plain,
      "One mode's discrete coefficients at fs, its poles matched (mode_design.hpp): c_q, delta, y0 and the\n"
      "mass, stiffness and damping its energy uses. Every role gives the same c_q and delta.");
  py::class_<bdsm::OrthotropicPlateSpec>(m, "OrthotropicPlateSpec")
      .def(py::init<>())
      .def_readwrite("length_x_m", &bdsm::OrthotropicPlateSpec::length_x_m)
      .def_readwrite("width_y_m", &bdsm::OrthotropicPlateSpec::width_y_m)
      .def_readwrite("thickness_m", &bdsm::OrthotropicPlateSpec::thickness_m)
      .def_readwrite("density_kg_m3", &bdsm::OrthotropicPlateSpec::density_kg_m3)
      .def_readwrite("youngs_x_pa", &bdsm::OrthotropicPlateSpec::youngs_x_pa)
      .def_readwrite("youngs_y_pa", &bdsm::OrthotropicPlateSpec::youngs_y_pa)
      .def_readwrite("shear_xy_pa", &bdsm::OrthotropicPlateSpec::shear_xy_pa)
      .def_readwrite("poisson_xy", &bdsm::OrthotropicPlateSpec::poisson_xy)
      .def_readwrite("rib_stiffness_factor", &bdsm::OrthotropicPlateSpec::rib_stiffness_factor)
      .def_readwrite("rib_mass_factor", &bdsm::OrthotropicPlateSpec::rib_mass_factor)
      .def_readwrite("crown_radius_m", &bdsm::OrthotropicPlateSpec::crown_radius_m)
      .def_readwrite("crown_modulus_pa", &bdsm::OrthotropicPlateSpec::crown_modulus_pa)
      .def_readwrite("loss_factor", &bdsm::OrthotropicPlateSpec::loss_factor)
      .def_readwrite("max_freq_hz", &bdsm::OrthotropicPlateSpec::max_freq_hz);

  py::class_<bdsm::BridgeLayoutSpec>(m, "BridgeLayoutSpec")
      .def(py::init<>())
      .def_readwrite("first_treble_note", &bdsm::BridgeLayoutSpec::first_treble_note)
      .def_readwrite("bass_segments", &bdsm::BridgeLayoutSpec::bass_segments)
      .def_readwrite("treble_segments", &bdsm::BridgeLayoutSpec::treble_segments)
      .def_readwrite("margin_m", &bdsm::BridgeLayoutSpec::margin_m)
      .def_readwrite("bass_lever_m", &bdsm::BridgeLayoutSpec::bass_lever_m)
      .def_readwrite("treble_lever_m", &bdsm::BridgeLayoutSpec::treble_lever_m)
      .def_readwrite("rocking_scale", &bdsm::BridgeLayoutSpec::rocking_scale)
      .def_readwrite("string_dir_x", &bdsm::BridgeLayoutSpec::string_dir_x)
      .def_readwrite("string_dir_y", &bdsm::BridgeLayoutSpec::string_dir_y)
      .def_property(
          "key_length_m",
          [](const bdsm::BridgeLayoutSpec& s) {
            return std::vector<double>(s.key_length_m, s.key_length_m + bdsm::kBoardKeys);
          },
          [](bdsm::BridgeLayoutSpec& s, const std::vector<double>& v) {
            if (v.size() != static_cast<std::size_t>(bdsm::kBoardKeys))
              throw std::invalid_argument("need 88 lengths");
            for (int k = 0; k < bdsm::kBoardKeys; ++k) s.key_length_m[k] = v[static_cast<std::size_t>(k)];
          })
      .def_property(
          "key_strings",
          [](const bdsm::BridgeLayoutSpec& s) {
            return std::vector<int>(s.key_strings, s.key_strings + bdsm::kBoardKeys);
          },
          [](bdsm::BridgeLayoutSpec& s, const std::vector<int>& v) {
            if (v.size() != static_cast<std::size_t>(bdsm::kBoardKeys))
              throw std::invalid_argument("need 88 counts");
            for (int k = 0; k < bdsm::kBoardKeys; ++k) s.key_strings[k] = v[static_cast<std::size_t>(k)];
          });

  py::class_<bdsm::VirtualMicSpec>(m, "VirtualMicSpec")
      .def(py::init<>())
      .def(py::init([](double dx, double dy, double z) { return bdsm::VirtualMicSpec{dx, dy, z}; }),
           py::arg("dx_m"), py::arg("dy_m"), py::arg("z_m"))
      .def_readwrite("dx_m", &bdsm::VirtualMicSpec::dx_m)
      .def_readwrite("dy_m", &bdsm::VirtualMicSpec::dy_m)
      .def_readwrite("z_m", &bdsm::VirtualMicSpec::z_m);

  py::class_<bdsm::BoardStandinSpec>(m, "BoardStandinSpec")
      .def(py::init<>())
      .def_readwrite("plate", &bdsm::BoardStandinSpec::plate)
      .def_readwrite("bridges", &bdsm::BoardStandinSpec::bridges)
      .def_readwrite("mic_count", &bdsm::BoardStandinSpec::mic_count)
      .def_readwrite("air_density_kg_m3", &bdsm::BoardStandinSpec::air_density_kg_m3)
      .def_readwrite("sound_speed_m_s", &bdsm::BoardStandinSpec::sound_speed_m_s)
      .def_property(
          "mics",
          // The mic_count mics in use, each a view of its slot in the spec (and keeping the spec
          // alive), so that spec.mics[0].z_m = -2.5 changes the spec; a tuple, so that an item
          // assignment or an append raises instead of changing a copy.
          [](const py::object& self) {
            auto& s = self.cast<bdsm::BoardStandinSpec&>();
            const int n = std::clamp(s.mic_count, 0, bdsm::BoardStandinSpec::kMaxMics);
            py::list views;
            for (int k = 0; k < n; ++k)
              views.append(py::cast(&s.mics[k], py::return_value_policy::reference_internal, self));
            return py::tuple(views);
          },
          [](bdsm::BoardStandinSpec& s, const std::vector<bdsm::VirtualMicSpec>& v) {
            if (v.empty() || v.size() > static_cast<std::size_t>(bdsm::BoardStandinSpec::kMaxMics))
              throw std::invalid_argument("need 1-4 mics");
            for (std::size_t k = 0; k < v.size(); ++k) s.mics[k] = v[k];
            s.mic_count = static_cast<int>(v.size());
          },
          "The mic_count mics in use (views: edit them in place); assign a list of 1-4 mics to set "
          "them and mic_count");

  m.def("default_board_standin", &bdsm::default_board_standin, py::arg("model") = bdsm::PianoModel::grand_211,
        "Board stand-in spec: plate and bridge placeholders, with the keys of a piano");
  m.def("board_standin", &board_dict, py::arg("spec"),
        "Generate the board description (ADR-0002 I5) as a dict of numpy arrays");
  m.def("plate_mode_count", &bdsm::plate_mode_count, py::arg("plate"), py::arg("max_freq_hz"));
  m.def("plate_modal_density", &bdsm::plate_modal_density, py::arg("plate"));

  bind_case_noise(m);
  bind_piano(m);  // after the specs it shares with the keys and the board
  bind_tuning(m);
}
