// -- bdsmcore / Piano: the whole piano for Python, its spec field by field and its renders ------------------
// OBJECT:    the bindings of piano_spec.hpp (PianoSpec with the control layer's, the case's and the high
//            band's specs), of full_board.hpp (FullBoard, a computed soundboard from its table's bytes) and
//            of piano.hpp (PianoF and PianoD; Piano is the audio path's), with the safety limiter on the
//            rendered channels, as the engine facade runs it behind an instrument.
// INVARIANT: nothing here computes sound: a render is Piano::process and SafetyLimiter::process; a spec a
//            piano cannot be built from raises ValueError with the field and the key's note, before anything
//            is built; calls on one piano from several threads run one at a time, without the GIL
//            (fork_lock.hpp).
// ENFORCED:  test: tests/python/test_piano.py (the spec, the refusals, the events' offsets, the split of a
//            render, threads); structural: every method goes through locked() or the same ForkHold.
// SEE:       bdsmcore.cpp (the keys, bound the same way, and the specs shared with them); case_noise.cpp;
//            tools/bdsmtools/render/engine.py (who builds a spec from a scene and calls render).
//
// A PianoSpec is edited in place: every getter of a part (spec.keys[39].key, spec.control.params.touch,
// spec.board.bridges) returns a view into the spec that keeps it alive, so spec.board.plate.loss_factor =
// 0.03 changes the spec. Arrays are the exception: a key's strings, detune_cents and hammer_gap_m are read as
// lists of copies, and changed by assigning a whole list. The StringKeySpec and the board's specs are
// bdsmcore.cpp's; what is bound here is what only a piano has.
//
// render() takes its MIDI as (offset, bytes) pairs in the order they act, as the plug-in's MIDI buffer
// delivers them. Its output is what the plug-in plays: float32, after the limiter. The parts, and what one
// key does, come in float64 where asked.

#include "bdsm/assemblies/piano.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "bdsm/assemblies/bridge_pull.hpp"
#include "bdsm/assemblies/full_board.hpp"
#include "bdsm/assemblies/live_board.hpp"
#include "bdsm/assemblies/piano_spec.hpp"
#include "bdsm/assemblies/piano_strings.hpp"
#include "bdsm/config.hpp"
#include "bdsm/output/safety_limiter.hpp"
#include "bdsm/rt/arena.hpp"
#include "bdsm/rt/denormal.hpp"
#include "bdsm/tables/mode_table.hpp"

#include "fork_lock.hpp"

namespace py = pybind11;

namespace {

/// Throws std::runtime_error naming `what` and the status, unless it is ok.
void check_status(bdsm::Status s, const char* what) {
  if (s != bdsm::Status::ok) throw std::runtime_error(std::string(what) + ": " + bdsm::to_string(s));
}

/// A soundboard computed beforehand (tools/bdsmtools/fem/board_table.py), at one sample rate, in memory of
/// its own. A piano reads it while it is built and keeps nothing of it. The table may be a live board's: then
/// it is that board, written out for every string (live_board.hpp).
class PyFullBoard {
 public:
  PyFullBoard(const py::bytes& table, double fs) {
    const std::string_view file = table;
    bdsm::ModeTable t;
    if (t.open(std::as_bytes(std::span(file))) != bdsm::Status::ok)
      throw std::invalid_argument("FullBoard: no mode table, or one that is not whole");
    if (bdsm::LiveBoard::is_live(t)) {
      write_out(t, fs);
      return;
    }
    if (const char* f = bdsm::FullBoard::invalid_table_field(t))
      throw std::invalid_argument(std::string("FullBoard: the table's ") + f + " is no soundboard's");
    if (!bdsm::FullBoard::reaches(t, fs))
      throw std::invalid_argument(
          "FullBoard: the table has every mode up to " +
          std::to_string(t.find("mode.complete_to_hz").number(0)) + " Hz; a board at the sample rate " +
          std::to_string(fs) + " Hz needs them up to " + std::to_string(bdsm::FullBoard::needed_to_hz(fs)));
    bdsm::Status status = bdsm::Status::invalid_argument;
    {
      const py::gil_scoped_release release;  // about a second
      if (const std::size_t bytes = bdsm::FullBoard::required_bytes(t, fs); bytes > 0) {
        arena_ = std::make_unique<bdsm::HeapArena>(bytes);
        status = board_.init(*arena_, t, fs);
      }
    }
    if (status == bdsm::Status::invalid_argument)
      throw std::invalid_argument(
          "FullBoard: the table's port.compliance is not what its modes give at rest, or it has no mode that "
          "can be stepped at " +
          std::to_string(fs) + " Hz");
    check_status(status, "FullBoard.init");
  }
  [[nodiscard]] const bdsm::FullBoard& board() const { return board_; }

 private:
  /// From a live board's table.
  void write_out(const bdsm::ModeTable& t, double fs) {
    if (const char* f = bdsm::LiveBoard::invalid_table_field(t))
      throw std::invalid_argument(std::string("FullBoard: the table's ") + f + " is no live board's");
    if (const double least = bdsm::LiveBoard::least_fs_hz(t); !(fs >= least))
      throw std::invalid_argument("FullBoard: the live board's modes need a sample rate of " +
                                  std::to_string(least) + " Hz");
    const py::gil_scoped_release release;
    bdsm::HeapArena arena(bdsm::LiveBoard::required_bytes(t));
    const auto live = std::make_unique<bdsm::LiveBoard>();
    check_status(live->init(arena, t, fs), "LiveBoard.init");
    const bdsm::LiveAtEveryString every(*live);
    arena_ = std::make_unique<bdsm::HeapArena>(bdsm::FullBoard::required_bytes(every));
    check_status(board_.init_from(*arena_, every), "FullBoard.init_from");
  }

  std::unique_ptr<bdsm::HeapArena> arena_;  ///< the board's memory, about 70 MB
  bdsm::FullBoard board_;
};

/// A pull as an array of 88 numbers, if the core has found one.
py::array_t<double> pull_array(bdsm::Status s, const bdsm::BridgePull& pull) {
  if (s == bdsm::Status::invalid_argument)
    throw std::invalid_argument(
        "the board is for another sample rate, or has no place for one of this piano's strings, or a string "
        "has no pitch");
  check_status(s, "bridge_pull");
  return py::array_t<double>(bdsm::BridgePull::kKeys, pull.cents);
}

/// bridge_pull and tune_on_board of assemblies/bridge_pull.hpp.
py::array_t<double> bridge_pull(const bdsm::PianoSpec& spec, const PyFullBoard& board) {
  bdsm::BridgePull pull;
  return pull_array(bdsm::bridge_pull(spec, board.board(), pull), pull);
}
py::array_t<double> tune_on_board(bdsm::PianoSpec& spec, const PyFullBoard& board) {
  bdsm::BridgePull pull;
  return pull_array(bdsm::tune_on_board(spec, board.board(), pull), pull);
}

/// Throws std::invalid_argument (ValueError) naming the field a piano of sample type T refuses `spec` for, on
/// its own board or on `board` where there is one.
template <class T>
void check_spec(const bdsm::PianoSpec& spec, const PyFullBoard* board = nullptr) {
  int key = -1;
  const char* field = board != nullptr ? bdsm::Piano<T>::invalid_field(spec, board->board(), &key)
                                       : bdsm::Piano<T>::invalid_field(spec, &key);
  if (field == nullptr) return;
  std::string where;
  if (key >= 0) where = " (note " + std::to_string(bdsm::PianoSpec::kLowestNote + key) + ")";
  throw std::invalid_argument(std::string("PianoSpec: ") + field + where + " is out of range");
}

/// render()'s events as the control layer takes them. Each is (offset, message): an offset in [0, n) (0 for
/// n = 0), not below the one before, and a MIDI 1.0 message of 1 to 3 bytes. ValueError otherwise.
std::vector<bdsm::TimedMidi> read_events(const std::vector<std::pair<std::int64_t, py::bytes>>& events,
                                         int n) {
  std::vector<bdsm::TimedMidi> out;
  out.reserve(events.size());
  const std::int64_t end = std::max(n, 1);
  std::int64_t before = 0;
  for (const auto& [offset, message] : events) {
    const std::string bytes = message;
    if (offset < before || offset >= end)
      throw std::invalid_argument("events must have rising offsets in 0.." + std::to_string(end - 1) +
                                  ", got " + std::to_string(offset));
    if (bytes.empty() || bytes.size() > 3)
      throw std::invalid_argument("a MIDI message has 1 to 3 bytes, got " + std::to_string(bytes.size()));
    before = offset;
    bdsm::TimedMidi m;
    m.offset = static_cast<decltype(m.offset)>(offset);
    m.size = static_cast<std::uint8_t>(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); ++i) m.bytes[i] = static_cast<std::uint8_t>(bytes[i]);
    out.push_back(m);
  }
  return out;
}

/// One Piano<T> owned by Python, with the arena it stands in and the limiter behind it. The lock and the GIL
/// as PyStringKey's (bdsmcore.cpp): the lock is taken after the GIL is released and given back before it is
/// taken again.
template <class T>
class PyPiano {
 public:
  /// On the spec's own board, or on `board`, which is not kept.
  explicit PyPiano(const bdsm::PianoSpec& spec, const PyFullBoard* board) {
    check_spec<T>(spec, board);
    piano_ = std::make_unique<bdsm::Piano<T>>();
    if (board == nullptr) {
      arena_ = std::make_unique<bdsm::HeapArena>(bdsm::Piano<T>::required_bytes(spec));
      check_status(piano_->init(*arena_, spec), "Piano.init");
      return;
    }
    const py::gil_scoped_release release;  // some seconds: a bridge row for each string, twice
    bdsm::HeapArena strings_arena(bdsm::PianoStringTable::required_bytes(spec));
    const auto strings = std::make_unique<bdsm::PianoStringTable>();
    check_status(bdsm::make_piano_strings(spec, strings_arena, *strings), "make_piano_strings");
    arena_ =
        std::make_unique<bdsm::HeapArena>(bdsm::Piano<T>::required_bytes(spec, *strings, board->board()));
    check_status(piano_->init(*arena_, spec, *strings, board->board()), "Piano.init");
  }

  /// Render n samples (the .def below says what the arguments and the dict are).
  py::dict render(int n, const std::vector<std::pair<std::int64_t, py::bytes>>& events, bool audit,
                  bool parts, int watch, bool limiter) {
    if (n < 0) throw std::invalid_argument("n must be >= 0");
    const std::vector<bdsm::TimedMidi> midi = read_events(events, n);
    if (watch >= 0 && piano_->key_of(watch) < 0)
      throw std::invalid_argument("the piano has no key for note " + std::to_string(watch));
    const auto columns = static_cast<py::ssize_t>(n);
    py::array_t<float> out({static_cast<py::ssize_t>(bdsm::Piano<T>::kChannels), columns});
    py::dict result;
    bdsm::PianoTelemetry tel;
    // A float64 array of n samples under `name`, and where the piano writes it.
    const auto record = [&](const char* name) {
      py::array_t<double> a(columns);
      result[name] = a;
      return a.mutable_data();
    };
    // One of two rows, a channel each.
    const auto record_channels = [&](const char* name, double*(&rows)[2]) {
      py::array_t<double> a({static_cast<py::ssize_t>(2), columns});
      result[name] = a;
      for (int j = 0; j < 2; ++j) rows[j] = a.mutable_data() + static_cast<std::ptrdiff_t>(j) * n;
    };
    if (audit) {
      tel.energy = record("energy");
      tel.balance_error = record("balance_error");
    }
    if (parts) {
      record_channels("board", tel.board);
      record_channels("fdn", tel.fdn);
      record_channels("case", tel.case_noise);
    }
    if (watch >= 0) {
      tel.note = watch;
      tel.force = record("force");
      tel.compression = record("compression");
      tel.hammer_velocity = record("hammer_velocity");
      tel.key_energy = record("key_energy");
      tel.pickup = record("pickup");
    }
    float* const l = out.mutable_data();
    float* const r = l + n;
    {
      py::gil_scoped_release release;
      const bdsmcore::ForkHold hold(lock_, "piano");
      bdsm::DenormalGuard guard;
      const auto count = static_cast<int>(midi.size());
      if (audit)
        piano_->template process<true>(midi.data(), count, l, r, n, &tel);
      else
        piano_->template process<false>(midi.data(), count, l, r, n, &tel);
      for (int s = 0; s < n; ++s) peak_ = std::max({peak_, std::fabs(l[s]), std::fabs(r[s])});
      if (limiter) {
        limiter_.process(l, n);
        limiter_.process(r, n);
      }
    }
    result["out"] = out;
    return result;
  }

  bool hold_silently(int note, bool down) {
    return locked([note, down](bdsm::Piano<T>& p) { return p.hold_silently(note, down); });
  }
  void clear() {
    locked([](bdsm::Piano<T>& p) {
      p.clear();
      return 0;
    });
  }
  void reset() {
    locked([this](bdsm::Piano<T>& p) {
      p.reset();
      limiter_.reset_stats();
      peak_ = 0.0F;
      return 0;
    });
  }

  [[nodiscard]] py::dict books() const {
    const bdsm::PianoBooks b = locked([](const bdsm::Piano<T>& p) { return p.books(); });
    py::dict d;
    d["thrown"] = b.thrown;
    d["caught"] = b.caught;
    d["cleared"] = b.cleared;
    d["slept"] = b.slept;
    d["dissipated"] = b.dissipated;
    d["high_band"] = b.high_band;
    d["dampers"] = b.dampers;
    d["contacts"] = b.contacts;
    d["external"] = b.external;
    d["parametric"] = b.parametric;
    d["fdn_input"] = b.fdn_input;
    d["fdn_dissipated"] = b.fdn_dissipated;
    d["max_step_error"] = b.max_step_error;
    d["expected_energy"] = b.expected_energy();
    d["turnover"] = b.turnover();
    return d;
  }
  /// The limiter's count of samples above its knee, and the loudest sample that reached it.
  [[nodiscard]] py::dict limiter() const {
    const auto [stats, peak] =
        locked([this](const bdsm::Piano<T>&) { return std::pair(limiter_.stats(), peak_); });
    py::dict d;
    d["over_knee"] = stats.over_knee;
    d["nonfinite"] = stats.nonfinite;
    d["peak_in"] = peak;
    return d;
  }
  /// One string's modal state (the .def below).
  [[nodiscard]] py::dict string_state(int note, int unison, int polarization) {
    // The columns are gathered under the lock without the GIL, and become numpy arrays after it.
    struct State {
      std::vector<double> q, v, mass, stiffness;
      double energy = 0.0;
    };
    const auto read = [=](bdsm::Piano<T>& p) {
      State s;
      const int k = p.key_of(note);
      if (k < 0 || unison < 0 || unison >= p.unison(k) || polarization < 0 || polarization > 1) return s;
      p.leave_blocks();  // in blocks the string's own bank stands for an earlier motion
      const bdsm::ModalBank<T>& bank = p.string(k, unison, polarization).bank();
      for (int n = 0; n < bank.modes(); ++n) {
        s.q.push_back(bank.position(n));
        s.v.push_back(bank.velocity(n));
        s.mass.push_back(bank.mass(n));
        s.stiffness.push_back(bank.stiffness(n));
      }
      s.energy = p.string_energy(k, unison, polarization);
      return s;
    };
    const State s = locked(read);
    if (s.q.empty())
      throw std::invalid_argument("the piano has no string " + std::to_string(unison) + ", polarization " +
                                  std::to_string(polarization) + ", at note " + std::to_string(note));
    const auto array = [](const std::vector<double>& x) {
      return py::array_t<double>(static_cast<py::ssize_t>(x.size()), x.data());
    };
    py::dict d;
    d["q"] = array(s.q);
    d["v"] = array(s.v);
    d["mass"] = array(s.mass);
    d["stiffness"] = array(s.stiffness);
    d["energy"] = s.energy;
    return d;
  }
  template <class F>
  auto query(F&& f) const {
    return locked(std::forward<F>(f));
  }

 private:
  /// Run f on the piano under its lock with the GIL released: f returns plain C++ values.
  template <class F>
  auto locked(F&& f) {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "piano");
    return std::forward<F>(f)(*piano_);
  }
  template <class F>
  auto locked(F&& f) const {
    py::gil_scoped_release release;
    const bdsmcore::ForkHold hold(lock_, "piano");
    return std::forward<F>(f)(std::as_const(*piano_));
  }

  std::unique_ptr<bdsm::HeapArena> arena_;  ///< the piano's memory; it goes after the piano
  std::unique_ptr<bdsm::Piano<T>> piano_;   ///< the piano
  bdsm::output::SafetyLimiter limiter_;     ///< the output stage of both channels
  float peak_ = 0.0F;                       ///< the loudest sample before the limiter
  mutable bdsmcore::ForkLock lock_;         ///< one caller at a time
};

template <class T>
void bind_piano_class(py::module_& m, const char* name) {
  using P = PyPiano<T>;
  using C = bdsm::Piano<T>;
  py::class_<P>(
      m, name,
      "All 88 keys on one soundboard, played by MIDI and heard by two virtual mics (ADR-0002 step A5).\n"
      "Renders on the calling thread, slower than real time for now. Calls from several threads, and in a\n"
      "child of os.fork(), as StringKey's")
      .def(py::init<const bdsm::PianoSpec&, const PyFullBoard*>(), py::arg("spec"),
           py::arg("board") = py::none(),
           "Build the piano of a PianoSpec, on the spec's own simple board or on a FullBoard, which\n"
           "needs spec.high_band and spec.fdn off and is not kept. Raises ValueError naming the field,\n"
           "and the key's note where it is a key's, for a spec it cannot build, RuntimeError if the\n"
           "build fails")
      .def("render", &P::render, py::arg("n"),
           py::arg("events") = std::vector<std::pair<std::int64_t, py::bytes>>{}, py::kw_only(),
           py::arg("audit") = false, py::arg("parts") = false, py::arg("watch") = -1,
           py::arg("limiter") = true,
           "Render n samples and play `events` in them: (offset, message) pairs, the offset in samples from\n"
           "here, rising; the message 1 to 3 MIDI bytes. Consecutive calls continue the sound; how a render "
           "is\n"
           "split changes no sample. Returns a dict:\n"
           "  out              float32 (2, n): the channels, after the safety limiter unless limiter=False\n"
           "  with audit       energy [J] and balance_error (each step's, relative), float64 (n); the books\n"
           "  with parts       board, fdn, case: float64 (2, n), each mic's pressure [Pa] before the gains\n"
           "  with watch=note  that key's force [N], compression [m], hammer_velocity [m/s], key_energy [J]\n"
           "                   (its strings') and pickup [m/s] (with spec.pickups), float64 (n)")
      .def("hold_silently", &P::hold_silently, py::arg("note"), py::arg("down") = true,
           "Hold a key down without its hammer reaching the strings, or let it go: its damper only. False "
           "for a\n"
           "note without a damper")
      .def("clear", &P::clear, "Everything still at once (MIDI's all sound off)")
      .def("reset", &P::reset,
           "At rest at sample 0: keys and pedals up, the books empty; it then plays as a new piano, bit for "
           "bit")
      .def_property_readonly(
          "asleep", [](const P& p) { return p.query([](const C& x) { return x.asleep(); }); },
          "At rest and not stepped until the next note (spec.sleep): nothing it held could be heard any more")
      .def_property_readonly(
          "books", &P::books,
          "Where the energy went [J] since the build or reset: thrown, caught, cleared and slept always;\n"
          "the losses, the FDN's terms and max_step_error from audited renders only")
      .def_property_readonly("case_books",
                             [](const P& p) {
                               const bdsm::CaseBooks b =
                                   p.query([](const C& x) { return x.case_noise().books(); });
                               py::dict d;
                               d["injected"] = b.injected;
                               d["dissipated"] = b.case_dissipated + b.contact_dissipated;
                               d["caught"] = b.caught;
                               d["max_step_error"] = b.max_balance_error;
                               return d;
                             })
      .def_property_readonly(
          "limiter", &P::limiter,
          "What reached the safety limiter: over_knee (samples above -1 dBFS), nonfinite, peak_in")
      .def_property_readonly(
          "energy", [](const P& p) { return p.query([](const C& x) { return x.energy(); }); },
          "The stored energy [J]: strings, board, hammers, felts and the FDN")
      .def_property_readonly(
          "solver_failures",
          [](const P& p) { return p.query([](const C& x) { return x.solver_failures(); }); },
          "Steps whose contact solve missed its tolerance (none is expected)")
      .def_property_readonly("sample_time",
                             [](const P& p) { return p.query([](const C& x) { return x.sample_time(); }); })
      .def_property_readonly(
          "strings", [](const P& p) { return p.query([](const C& x) { return x.strings(); }); },
          "The strings, each polarization counted")
      .def(
          "segment",
          [](const P& p, int note, int unison) {
            return p.query([note, unison](const C& x) {
              const int k = x.key_of(note);
              if (k < 0 || unison < 0 || unison >= x.spec().keys[k].key.unison) return -1;
              return x.segment(k, unison);
            });
          },
          py::arg("note"), py::arg("unison") = 0,
          "The place on the bridge where a string of a key stands: its segment on the simple board, the\n"
          "string's own place on a FullBoard; -1: no such string")
      .def_property_readonly(
          "case_delay",
          [](const P& p) {
            const std::pair<int, int> d =
                p.query([](const C& x) { return std::pair(x.case_delay(0), x.case_delay(1)); });
            return py::make_tuple(d.first, d.second);
          },
          "Samples the case's sound reaches each mic after the board's")
      .def(
          "in_flight",
          [](const P& p, int note) {
            return p.query([note](const C& x) {
              const int k = x.key_of(note);
              return k >= 0 && x.in_flight(k);
            });
          },
          py::arg("note"), "The key's hammer is between its throw and its catch")
      .def(
          "key_energy",
          [](const P& p, int note) {
            return p.query([note](const C& x) {
              const int k = x.key_of(note);
              return k >= 0 ? x.key_energy(k) : 0.0;
            });
          },
          py::arg("note"), "The energy in a key's strings [J]")
      .def(
          "string_state", &P::string_state, py::arg("note"), py::arg("unison") = 0,
          py::arg("polarization") = 0,
          "One string now (polarization 0 vertical, 1 horizontal), as a dict: q [m], v [m/s], mass [kg] and\n"
          "stiffness [N/m] per partial, float64, the motion being relative to the string's bridge end (of a\n"
          "key in small steps the speed to the end's as the last sample held it); and\n"
          "energy [J], the whole string's, its bridge end's share included. ValueError for a string the\n"
          "piano does not have. A piano whose strings go in blocks takes its motion out of them for this,\n"
          "and back in at its next control tick: what it plays from here on differs in its last digits from\n"
          "a render in which nobody asked")
      .def_property_readonly(
          "blocks_ready", [](const P& p) { return p.query([](const C& x) { return x.blocks_ready(); }); },
          "The strings go in blocks of 16 samples (PianoSpec.blocks; not on a FullBoard, nor below 44.1 "
          "kHz)");
}

/// A view of element i of a fixed array of the spec `self`, for Python to edit in place.
template <class U>
py::object view(U& item, const py::object& self) {
  return py::cast(&item, py::return_value_policy::reference_internal, self);
}

void bind_specs(py::module_& m) {
  // -- The control layer's data -----------------------------------------------------------------------------
  py::class_<bdsm::TouchCurve>(m, "TouchCurve", "MIDI velocity to hammer speed")
      .def_readwrite("v_min_mps", &bdsm::TouchCurve::v_min_mps)
      .def_readwrite("v_max_mps", &bdsm::TouchCurve::v_max_mps)
      .def_readwrite("gamma", &bdsm::TouchCurve::gamma);
  py::class_<bdsm::ReleaseRamp>(m, "ReleaseRamp", "Release velocity to the time a damper takes to fall")
      .def_readwrite("slow_s", &bdsm::ReleaseRamp::slow_s)
      .def_readwrite("fast_s", &bdsm::ReleaseRamp::fast_s);
  py::class_<bdsm::LiftCurve>(m, "LiftCurve", "Sustain pedal position to damper lift")
      .def_readwrite("bite", &bdsm::LiftCurve::bite)
      .def_readwrite("width", &bdsm::LiftCurve::width);
  py::enum_<bdsm::SostenutoMode>(m, "SostenutoMode")
      .value("mechanical", bdsm::SostenutoMode::mechanical)
      .value("keys_down", bdsm::SostenutoMode::keys_down);
  py::class_<bdsm::PedalSpec>(m, "PedalSpec")
      .def_readwrite("controller", &bdsm::PedalSpec::controller)
      .def_readwrite("on_value", &bdsm::PedalSpec::on_value)
      .def_readwrite("curve", &bdsm::PedalSpec::curve)
      .def_readwrite("smoothing_s", &bdsm::PedalSpec::smoothing_s);
  py::class_<bdsm::ControlParams>(m, "ControlParams")
      .def_readwrite("touch", &bdsm::ControlParams::touch)
      .def_readwrite("release", &bdsm::ControlParams::release)
      .def_readwrite("sostenuto_mode", &bdsm::ControlParams::sostenuto_mode)
      .def_readwrite("sostenuto_catch_lift", &bdsm::ControlParams::sostenuto_catch_lift)
      .def_readwrite("sostenuto_release_velocity14", &bdsm::ControlParams::sostenuto_release_velocity14);
  py::class_<bdsm::ControlSpec>(m, "ControlSpec",
                                "The keyboard and pedals; dampers by set_highest_damped_note")
      .def_readwrite("params", &bdsm::ControlSpec::params)
      .def_readonly("num_dampers", &bdsm::ControlSpec::num_dampers)
      .def_property_readonly(
          "pedals",
          [](const py::object& self) {
            auto& s = self.cast<bdsm::ControlSpec&>();
            py::list views;
            for (int i = 0; i < s.num_pedals; ++i) views.append(view(s.pedals[i], self));
            return py::tuple(views);
          },
          "The pedals, views to edit in place: sustain, sostenuto, una corda");

  // -- The high band, its network and the case --------------------------------------------------------------
  py::class_<bdsm::HighBandRules>(m, "HighBandRules")
      .def_readwrite("crossover_hz", &bdsm::HighBandRules::crossover_hz)
      .def_readwrite("mass_sizing_hz", &bdsm::HighBandRules::mass_sizing_hz)
      .def_readwrite("resistance_scale", &bdsm::HighBandRules::resistance_scale)
      .def_readwrite("middle_scale", &bdsm::HighBandRules::middle_scale)
      .def_readwrite("middle_first_note", &bdsm::HighBandRules::middle_first_note)
      .def_readwrite("middle_last_note", &bdsm::HighBandRules::middle_last_note);
  py::class_<bdsm::HighBandCalibration>(m, "HighBandCalibration")
      .def_readwrite("band_octaves", &bdsm::HighBandCalibration::band_octaves)
      .def_readwrite("level_scale", &bdsm::HighBandCalibration::level_scale);
  py::class_<bdsm::FdnTailParams>(m, "FdnTailParams",
                                  "The network's own parameters (its board's are the board's)")
      .def_readwrite("seed", &bdsm::FdnTailParams::seed)
      .def_readwrite("lines", &bdsm::FdnTailParams::lines)
      .def_readwrite("length_spread", &bdsm::FdnTailParams::length_spread)
      .def_readwrite("max_length_spread", &bdsm::FdnTailParams::max_length_spread);
  py::class_<bdsm::CaseBankSpec>(m, "CaseBankSpec")
      .def_readwrite("modes", &bdsm::CaseBankSpec::modes)
      .def_readwrite("min_freq_hz", &bdsm::CaseBankSpec::min_freq_hz)
      .def_readwrite("max_freq_hz", &bdsm::CaseBankSpec::max_freq_hz)
      .def_readwrite("loss_low", &bdsm::CaseBankSpec::loss_low)
      .def_readwrite("loss_high", &bdsm::CaseBankSpec::loss_high)
      .def_readwrite("modal_mass_kg", &bdsm::CaseBankSpec::modal_mass_kg)
      .def_readwrite("radiating_area_m2", &bdsm::CaseBankSpec::radiating_area_m2)
      .def_readwrite("seed", &bdsm::CaseBankSpec::seed)
      .def_property_readonly_static("MAX_MODES",
                                    [](const py::object&) { return bdsm::CaseBankSpec::kMaxModes; });
  py::class_<bdsm::CaseNoiseSpec>(m, "CaseNoiseSpec")
      .def_readwrite("bank", &bdsm::CaseNoiseSpec::bank)
      .def_readwrite("action_ratio", &bdsm::CaseNoiseSpec::action_ratio);

  // -- The piano --------------------------------------------------------------------------------------------
  py::class_<bdsm::DamperKeySpec>(m, "DamperKeySpec")
      .def_readwrite("has_damper", &bdsm::DamperKeySpec::has_damper)
      .def_readwrite("position", &bdsm::DamperKeySpec::position)
      .def_readwrite("width_m", &bdsm::DamperKeySpec::width_m)
      .def_readwrite("t60_s", &bdsm::DamperKeySpec::t60_s)
      .def_readwrite("compensate_warping", &bdsm::DamperKeySpec::compensate_warping)
      .def_readwrite(
          "two_points", &bdsm::DamperKeySpec::two_points,
          "The string feels the felt at two points, its average motion and what that leaves; False: "
          "at one that has the loss of both.");
  py::class_<bdsm::PianoKeySpec>(m, "PianoKeySpec")
      .def_readwrite("key", &bdsm::PianoKeySpec::key,
                     "Its StringKeySpec: strings, unison, detunes, hammer, sub-steps")
      .def_property(
          "damper", [](bdsm::PianoKeySpec& s) -> bdsm::DamperKeySpec& { return s.key.damper; },
          [](bdsm::PianoKeySpec& s, const bdsm::DamperKeySpec& d) { s.key.damper = d; },
          py::return_value_policy::reference_internal)
      .def_property(
          "hammer_gap_m",
          [](const bdsm::PianoKeySpec& s) {
            return std::vector<double>(std::begin(s.hammer_gap_m), std::end(s.hammer_gap_m));
          },
          [](bdsm::PianoKeySpec& s, const std::vector<double>& v) {
            if (v.size() != std::size(s.hammer_gap_m)) throw std::invalid_argument("need 3 gaps");
            std::copy(v.begin(), v.end(), std::begin(s.hammer_gap_m));
          },
          "How much farther each unison string hangs from the hammer [m] (assign a whole list)")
      .def("set_unison", &bdsm::set_unison, py::arg("unison"),
           py::arg("detuning_cents") = bdsm::kUnisonDetuningCents,
           "Give the key so many strings, 1 to 3, with the detunes its note has for that count, scaled so\n"
           "that the outermost of three strings lie detuning_cents apart on average over the keys (0: one\n"
           "first partial for all); key.unison alone keeps the detunes of another count")
      .def_readwrite("segment", &bdsm::PianoKeySpec::segment,
                     "The bridge segment; -1: the board's for the note")
      .def_readwrite("present", &bdsm::PianoKeySpec::present, "False leaves the key out");
  py::class_<bdsm::PianoSpec>(
      m, "PianoSpec",
      "Everything a Piano is built from (core/include/bdsm/assemblies/piano_spec.hpp). Its parts are views\n"
      "to edit in place, but arrays are copies: a key's strings, detune_cents and hammer_gap_m change\n"
      "only by assigning a whole list. default_piano_spec makes one")
      .def(py::init<const bdsm::PianoSpec&>(), py::arg("other"), "A copy")
      .def_readonly("fs", &bdsm::PianoSpec::fs, "Fixed by default_piano_spec: the keys' tables depend on it")
      .def_readonly("model", &bdsm::PianoSpec::model,
                    "The piano whose tables the keys are from: fixed likewise")
      .def_property_readonly(
          "keys",
          [](const py::object& self) {
            auto& s = self.cast<bdsm::PianoSpec&>();
            py::list views;
            for (bdsm::PianoKeySpec& k : s.keys) views.append(view(k, self));
            return py::tuple(views);
          },
          "The 88 keys, key i MIDI note 21 + i: views to edit in place")
      .def_readwrite("pickups", &bdsm::PianoSpec::pickups)
      .def_readwrite("damper_strength", &bdsm::PianoSpec::damper_strength)
      .def_readwrite("una_corda_felt_scale", &bdsm::PianoSpec::una_corda_felt_scale)
      .def_readwrite("control", &bdsm::PianoSpec::control)
      .def_readwrite("board", &bdsm::PianoSpec::board)
      .def_readwrite("high_band", &bdsm::PianoSpec::high_band)
      .def_readwrite("high_band_rules", &bdsm::PianoSpec::high_band_rules)
      .def_readwrite("fdn", &bdsm::PianoSpec::fdn)
      .def_readwrite("fdn_params", &bdsm::PianoSpec::fdn_params)
      .def_readwrite("fdn_calibration", &bdsm::PianoSpec::fdn_calibration)
      .def_readwrite("case_noise", &bdsm::PianoSpec::case_noise)
      .def_readwrite("case_spec", &bdsm::PianoSpec::case_spec)
      .def_readwrite("key_bottoming", &bdsm::PianoSpec::key_bottoming)
      .def_readwrite("hammer_return", &bdsm::PianoSpec::hammer_return)
      .def_readwrite("pedal_lyre", &bdsm::PianoSpec::pedal_lyre)
      .def_readwrite("pedal_travel_m", &bdsm::PianoSpec::pedal_travel_m)
      .def_readwrite("pedal_max_speed_mps", &bdsm::PianoSpec::pedal_max_speed_mps)
      .def_readwrite("case_gain", &bdsm::PianoSpec::case_gain)
      .def_readwrite("mic_gain_per_pa", &bdsm::PianoSpec::mic_gain_per_pa)
      .def_readwrite("output_gain", &bdsm::PianoSpec::output_gain)
      .def_readwrite("blocks", &bdsm::PianoSpec::blocks,
                     "The strings go in blocks of 16 samples wherever the piano can (the default): the same\n"
                     "step, rounded in another order, for a quarter to a half of the work")
      .def_readwrite("sleep", &bdsm::PianoSpec::sleep)
      .def_readwrite("sleep_bound_dbfs", &bdsm::PianoSpec::sleep_bound_dbfs)
      .def_readwrite("sleep_hold_s", &bdsm::PianoSpec::sleep_hold_s)
      .def("set_highest_damped_note", &bdsm::set_highest_damped_note, py::arg("note"),
           "Dampers on the keys up to this MIDI note, none above; below 21: none at all")
      .def("set_board_keys", &bdsm::set_board_keys,
           "The bridges' key lengths and string counts from the keys': call it after changing strings");
  m.def("default_piano_spec", &bdsm::default_piano_spec, py::arg("fs") = 48000.0,
        py::arg("model") = bdsm::PianoModel::grand_211, "A piano of the engine's tables at sample rate fs");
}

/// A copy of x, of any shape, through the safety limiter as an output's last stage, and what that met. The
/// limiter treats every sample alone, so rows and columns make no difference.
py::tuple safety_limit(const py::array_t<float, py::array::c_style | py::array::forcecast>& x) {
  if (x.size() > std::numeric_limits<int>::max())
    throw std::invalid_argument("more samples than an int counts");
  py::array_t<float> y(std::vector<py::ssize_t>(x.shape(), x.shape() + x.ndim()));
  std::copy(x.data(), x.data() + x.size(), y.mutable_data());
  bdsm::output::SafetyLimiter limiter;
  limiter.process(y.mutable_data(), static_cast<int>(x.size()));
  py::dict stats;
  stats["over_knee"] = limiter.stats().over_knee;
  stats["nonfinite"] = limiter.stats().nonfinite;
  return py::make_tuple(y, stats);
}

/// One string's row of the table a piano of `spec` is built from, as numpy arrays.
py::dict string_row(const bdsm::PianoSpec& spec, int note, int unison, int polarization) {
  const int k = note - bdsm::PianoSpec::kLowestNote;
  if (k < 0 || k >= bdsm::PianoSpec::kKeys || !spec.keys[k].present)
    throw std::invalid_argument("the piano has no key for note " + std::to_string(note));
  if (unison < 0 || unison >= spec.keys[k].key.unison || unison >= bdsm::StringKeySpec::kMaxUnison)
    throw std::invalid_argument("the key has no string " + std::to_string(unison));
  if (polarization != 0 && polarization != 1)
    throw std::invalid_argument("polarization must be 0 (vertical) or 1 (horizontal)");
  check_spec<double>(spec);
  bdsm::HeapArena arena(bdsm::PianoStringTable::required_bytes(spec));
  const auto table = std::make_unique<bdsm::PianoStringTable>();
  check_status(bdsm::make_piano_strings(spec, arena, *table), "make_piano_strings");
  const bdsm::PianoString& row = table->at(k, unison, polarization);
  const auto array = [](std::span<const double> x) {
    py::array_t<double> a(static_cast<py::ssize_t>(x.size()));
    std::copy(x.begin(), x.end(), a.mutable_data());
    return a;
  };
  py::dict d;
  d["freq_hz"] = array(row.freq_hz);
  d["decay_per_s"] = array(row.decay_per_s);
  d["mass_kg"] = array(row.mass_kg);
  d["boundary_kg"] = array(row.boundary_kg);
  d["hammer"] = array(row.hammer);
  d["damper"] = array(row.damper);
  d["damper_rest"] = array(row.damper_rest);
  d["pickup"] = array(row.pickup);
  d["boundary_mass_kg"] = row.boundary_mass_kg;
  d["boundary_stiffness_n_m"] = row.boundary_stiffness_n_m;
  d["damper_full_kg_s"] = row.damper_full_kg_s;
  d["modes_kept"] = bdsm::piano_string_modes(row, spec.fs);
  return d;
}

}  // namespace

void bind_piano(py::module_& m) {
  bind_specs(m);
  py::class_<PyFullBoard>(
      m, "FullBoard",
      "A soundboard with its bridges, computed beforehand (python -m bdsmtools.fem.board_table): a place "
      "for\n"
      "each of the piano's strings, every mode up to 21.6 kHz or 0.45 of the sample rate, whichever is lower")
      .def(py::init<const py::bytes&, double>(), py::arg("table"), py::arg("fs") = 48000.0,
           "From a .bdsmt file's bytes, at sample rate fs. A live board's table (ADR-0012) gives that board\n"
           "written out: every mode at every string. Raises ValueError for bytes that are no table of a\n"
           "soundboard, and for a rate that the table's modes do not reach up to")
      .def_property_readonly("fs", [](const PyFullBoard& b) { return b.board().fs(); })
      .def_property_readonly("strings", [](const PyFullBoard& b) { return b.board().strings(); })
      .def_property_readonly(
          "report",
          [](const PyFullBoard& b) {
            const bdsm::FullBoard::Report& r = b.board().report();
            py::dict d;
            d["carried"] = r.carried;
            d["spring"] = r.spring;
            d["refused"] = r.refused;
            d["static_error"] = r.static_error;
            return d;
          },
          "What became of the table: carried (its modes, all below 0.45 fs), spring (the modes that\n"
          "stand for those above), refused (directions left out because they would give energy),\n"
          "static_error (how much too much the worst place gives at rest because of them, as a share)");
  m.def(
      "bridge_pull", &bridge_pull, py::arg("spec"), py::arg("board"),
      "By how many cents the board pulls each key of a PianoSpec away from the pitch that its strings have\n"
      "by themselves (88,): below 0 the key sounds flat; 0 for one that is left out. ValueError for a spec\n"
      "at another sample rate, or with a string for which the board has no place");
  m.def("tune_on_board", &tune_on_board, py::arg("spec"), py::arg("board"),
        "Set the strings of a PianoSpec, in place, so that each key sounds on this board at the pitch that\n"
        "they have by themselves now. Once, after tune_piano. Returns the pull that was taken out (88,)");
  m.def("piano_string", &string_row, py::arg("spec"), py::arg("note"), py::arg("unison") = 0,
        py::arg("polarization") = 0,
        "One string of a piano as data: the row of its string table (piano_strings.hpp) as a dict of arrays, "
        "one\n"
        "value per partial, and modes_kept, the partials the piano keeps at its sample rate");
  m.def(
      "safety_limit", &safety_limit, py::arg("x"),
      "x through the safety limiter that a Piano's render ends in (transparent below -1 dBFS, nothing above\n"
      "0 dBFS, no memory): for audio that was rendered with limiter=False and changed since. Returns the\n"
      "limited float32 array, of x's shape, and a dict: over_knee (samples above -1 dBFS) and nonfinite");
  // PianoF and PianoD in every build; Piano is a second name of the audio path's (bdsm::sample_t).
  bind_piano_class<float>(m, "PianoF");
  bind_piano_class<double>(m, "PianoD");
  m.attr("Piano") = m.attr(std::is_same_v<bdsm::sample_t, double> ? "PianoD" : "PianoF");
}
