// pmcore: Python bindings for the core. The plugin layer and these bindings only
// translate; all DSP lives in core/.
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "pm/assemblies/piano_tables.hpp"
#include "pm/assemblies/string_key.hpp"
#include "pm/config.hpp"
#include "pm/resonators/mode_design.hpp"
#include "pm/resonators/string_modes.hpp"
#include "pm/rt/arena.hpp"
#include "pm/rt/denormal.hpp"
#include "pm/version.hpp"

namespace py = pybind11;

namespace {

void check(pm::Status s, const char* what) {
  if (s != pm::Status::ok) throw std::runtime_error(std::string(what) + ": " + pm::to_string(s));
}

template <class T>
class PyStringKey {
 public:
  explicit PyStringKey(const pm::StringKeySpec& spec) {
    arena_ = std::make_unique<pm::HeapArena>(pm::StringKey<T>::required_bytes(spec));
    key_ = std::make_unique<pm::StringKey<T>>();
    check(key_->init(*arena_, spec), "StringKey.init");
  }

  void strike(double speed_mps) { key_->strike(speed_mps); }
  void strike_velocity(double midi_velocity) { key_->strike_velocity(midi_velocity); }

  /// Render n samples. Returns {"out": float32[n]} plus telemetry arrays when asked.
  py::dict render(int n, bool telemetry, bool audit) {
    if (n < 0) throw std::invalid_argument("n must be >= 0");
    py::array_t<float> out(n);
    pm::KeyTelemetry tel;
    std::vector<py::array_t<float>> fbufs;
    py::dict result;
    py::array_t<double> energy, balance;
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
      energy = py::array_t<double>(n);
      tel.energy = energy.mutable_data();
      result["energy"] = energy;
    }
    if (audit) {
      balance = py::array_t<double>(n);
      tel.balance_error = balance.mutable_data();
      result["balance_error"] = balance;
    }
    {
      py::gil_scoped_release release;
      pm::DenormalGuard guard;
      const pm::KeyTelemetry* tp = (telemetry || audit) ? &tel : nullptr;
      if (audit)
        key_->template process<true>(out.mutable_data(), n, tp);
      else
        key_->template process<false>(out.mutable_data(), n, tp);
    }
    result["out"] = out;
    return result;
  }

  [[nodiscard]] double energy() const { return key_->energy(); }
  [[nodiscard]] std::uint64_t newton_failures() const { return key_->newton_failures(); }
  [[nodiscard]] std::uint64_t newton_iterations() const { return key_->newton_iterations(); }
  [[nodiscard]] double max_balance_error() const { return key_->max_balance_error(); }
  [[nodiscard]] int string_modes(int i) const { return key_->string_modes(i); }
  [[nodiscard]] const pm::StringKeySpec& spec() const { return key_->spec(); }

 private:
  std::unique_ptr<pm::HeapArena> arena_;
  std::unique_ptr<pm::StringKey<T>> key_;
};

template <class T>
void bind_key(py::module_& m, const char* name) {
  py::class_<PyStringKey<T>>(m, name,
                             "One piano key: unison strings, hammer, one bridge segment on a lumped board")
      .def(py::init<const pm::StringKeySpec&>(), py::arg("spec"))
      .def("strike", &PyStringKey<T>::strike, py::arg("speed_mps"), "Throw the hammer at the strings [m/s]")
      .def("strike_velocity", &PyStringKey<T>::strike_velocity, py::arg("midi_velocity"),
           "Strike with v = v_min (v_max/v_min)^(vel/127)")
      .def("render", &PyStringKey<T>::render, py::arg("n"), py::arg("telemetry") = false,
           py::arg("audit") = false)
      .def_property_readonly("energy", &PyStringKey<T>::energy)
      .def_property_readonly("newton_failures", &PyStringKey<T>::newton_failures)
      .def_property_readonly("newton_iterations", &PyStringKey<T>::newton_iterations)
      .def_property_readonly("max_balance_error", &PyStringKey<T>::max_balance_error)
      .def("string_modes", &PyStringKey<T>::string_modes, py::arg("unison_index") = 0)
      .def_property_readonly("spec", &PyStringKey<T>::spec);
}

}  // namespace

PYBIND11_MODULE(pmcore, m) {
  m.doc() = "Physical-modeling engine core (pm) bindings";
  m.def("version", &pm::version, "Engine version string");
  m.def("sample_type", &pm::sample_type_name, "Audio-path sample type of this build");
  m.attr("CONTROL_PERIOD") = pm::kControlPeriod;

  py::class_<pm::StringPhysics>(m, "StringPhysics")
      .def(py::init<>())
      .def_readwrite("length_m", &pm::StringPhysics::length_m)
      .def_readwrite("core_diameter_m", &pm::StringPhysics::core_diameter_m)
      .def_readwrite("density_kg_m3", &pm::StringPhysics::density_kg_m3)
      .def_readwrite("youngs_pa", &pm::StringPhysics::youngs_pa)
      .def_readwrite("tension_n", &pm::StringPhysics::tension_n)
      .def_readwrite("winding_mass_kg_m", &pm::StringPhysics::winding_mass_kg_m)
      .def_readwrite("b1", &pm::StringPhysics::b1)
      .def_readwrite("b2", &pm::StringPhysics::b2)
      .def_readwrite("max_freq_hz", &pm::StringPhysics::max_freq_hz)
      .def_readwrite("max_modes", &pm::StringPhysics::max_modes)
      .def_property_readonly("mu", &pm::string_mu)
      .def_property_readonly("f0", &pm::string_f0)
      .def_property_readonly("inharmonicity", &pm::string_inharmonicity)
      .def("mode_freq", &pm::string_mode_freq, py::arg("n"))
      .def("mode_decay", &pm::string_mode_decay, py::arg("n"))
      .def("mode_count", &pm::string_mode_count, py::arg("fs"))
      .def("tension_for_f0", &pm::string_tension_for_f0, py::arg("f0_hz"));

  py::class_<pm::HammerSpec>(m, "HammerSpec")
      .def(py::init<>())
      .def_readwrite("mass_kg", &pm::HammerSpec::mass_kg)
      .def_readwrite("felt_force_1mm_n", &pm::HammerSpec::felt_force_1mm_n)
      .def_readwrite("felt_alpha", &pm::HammerSpec::felt_alpha)
      .def_readwrite("felt_lambda_s_m", &pm::HammerSpec::felt_lambda_s_m)
      .def_readwrite("strike_position", &pm::HammerSpec::strike_position)
      .def_readwrite("horizontal_fraction", &pm::HammerSpec::horizontal_fraction)
      .def_readwrite("v_min_mps", &pm::HammerSpec::v_min_mps)
      .def_readwrite("v_max_mps", &pm::HammerSpec::v_max_mps)
      .def_readwrite("catch_distance_m", &pm::HammerSpec::catch_distance_m)
      .def("speed_for_velocity", &pm::HammerSpec::speed_for_velocity, py::arg("midi_velocity"));

  py::class_<pm::LumpedBoardSpec>(m, "LumpedBoardSpec")
      .def(py::init<>())
      .def_readwrite("mass_kg", &pm::LumpedBoardSpec::mass_kg)
      .def_readwrite("resistance_kg_s", &pm::LumpedBoardSpec::resistance_kg_s)
      .def_readwrite("stiffness_n_m", &pm::LumpedBoardSpec::stiffness_n_m);

  py::class_<pm::StringKeySpec>(m, "StringKeySpec")
      .def(py::init<>())
      .def_readwrite("midi_note", &pm::StringKeySpec::midi_note)
      .def_readwrite("unison", &pm::StringKeySpec::unison)
      .def_readwrite("hammer", &pm::StringKeySpec::hammer)
      .def_readwrite("board", &pm::StringKeySpec::board)
      .def_readwrite("horizontal_admittance_factor", &pm::StringKeySpec::horizontal_admittance_factor)
      .def_readwrite("polarization_detune_cents", &pm::StringKeySpec::polarization_detune_cents)
      .def_readwrite("pickup_position", &pm::StringKeySpec::pickup_position)
      .def_readwrite("output_gain", &pm::StringKeySpec::output_gain)
      .def_readwrite("attach_to_board", &pm::StringKeySpec::attach_to_board)
      .def_readwrite("fs", &pm::StringKeySpec::fs)
      .def_property(
          "strings",
          [](const pm::StringKeySpec& s) {
            return std::vector<pm::StringPhysics>(s.strings, s.strings + pm::StringKeySpec::kMaxUnison);
          },
          [](pm::StringKeySpec& s, const std::vector<pm::StringPhysics>& v) {
            if (v.size() != pm::StringKeySpec::kMaxUnison)
              throw std::invalid_argument("need 3 StringPhysics");
            for (int i = 0; i < pm::StringKeySpec::kMaxUnison; ++i)
              s.strings[i] = v[static_cast<std::size_t>(i)];
          })
      .def_property(
          "detune_cents",
          [](const pm::StringKeySpec& s) {
            return std::vector<double>(s.detune_cents, s.detune_cents + pm::StringKeySpec::kMaxUnison);
          },
          [](pm::StringKeySpec& s, const std::vector<double>& v) {
            if (v.size() != pm::StringKeySpec::kMaxUnison) throw std::invalid_argument("need 3 values");
            for (int i = 0; i < pm::StringKeySpec::kMaxUnison; ++i)
              s.detune_cents[i] = v[static_cast<std::size_t>(i)];
          })
      .def("set_string", [](pm::StringKeySpec& s, int i, const pm::StringPhysics& p) {
        if (i < 0 || i >= pm::StringKeySpec::kMaxUnison) throw std::out_of_range("unison index");
        s.strings[i] = p;
      });

  m.def("default_piano_key", &pm::default_piano_key, py::arg("midi_note"), py::arg("fs") = 48000.0,
        "Placeholder per-key defaults (strings, hammer, lumped board)");
  m.def("midi_note_hz", &pm::midi_note_hz, py::arg("midi_note"), py::arg("a4_hz") = 440.0);

  bind_key<pm::sample_t>(m, "StringKey");
  bind_key<double>(m, "StringKeyD");

  m.def(
      "design_resonant_mode",
      [](double f, double decay, double mass, double fs) {
        pm::ModeCoeffs c;
        check(pm::design_resonant_mode(f, decay, mass, fs, c), "design_resonant_mode");
        py::dict d;
        d["c_q"] = c.c_q;
        d["delta"] = c.delta;
        d["y0"] = c.y0;
        d["mass"] = c.mass;
        d["stiffness"] = c.stiffness;
        d["damping"] = c.damping;
        return d;
      },
      py::arg("freq_hz"), py::arg("decay_per_s"), py::arg("mass_kg"), py::arg("fs"));
}
