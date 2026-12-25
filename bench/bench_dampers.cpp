// -- Benchmarks / Dampers: what the felt dampers cost the strings, per sample and per pedal event -----------
// OBJECT:    strings on a bridge with their dampers, each damper a dashpot on its string, on one thread. What
//            a sample of 460 like strings costs without dampers, with lifted ones and with pressed ones
//            (BM_DamperStrings); what a sample of the piano's own 472 strings costs with the pedal up and
//            with it down (BM_DamperTypical); what one pedal event costs there (BM_DamperRelease).
// INVARIANT: every string steps at every sample: none sleeps. The argument of BM_DamperStrings changes the
//            damper ports, the dashpots and the known forces, never the strings, their modes or the bridge,
//            so the differences between its times are theirs.
// ENFORCED:  structural: the loop that describes the 460 strings reads the argument only for the damper's
//            port and its lift, and a cluster locks its strings' sleep; a check before the timed loop, which
//            reports an error where the scene did not build. That a damped step is right is
//            test_dampers.cpp's ("the dashpot's elimination equals a monolithic solve of the step").
// SEE:       dampers.hpp (the table of dampers, and the driver that moves them); cb_string.hpp ("The
//            dashpot"); string_layout.hpp (the runs, in which many strings step together);
//            bench_host_updates.cpp (what the bridge's solve pays when a string changes, on its own);
//            tests/cpp/t21/builders.hpp (the scenes); bench_job.cpp (BM_JobTypical, the scene of
//            BM_DamperTypical/0 cut into jobs).
//
// What a damper is here. A strip of felt that rests on its string is modelled as a dashpot: it pulls the
// string with the force -c times the velocity under the felt (averaged over the felt's length and over the
// sample), c [kg/s] from a table of decay times. The key or the pedal lifts it: c = 0. The dashpot is solved
// for inside the string's own equation, so the bridge's solve gets no new unknown. It costs three things:
//   - a port on every string that has a damper, lifted or not: one more column of mode weights to sum over (a
//     port is a point of the string where forces act and the velocity is read);
//   - a few terms per string and sample while it presses;
//   - an update of the string's own numbers when c changes: a cost per event, not per sample. The bridge's
//     solve has to follow only where c changes the string's impedance at the bridge. On the piano's strings
//     it does not: what a damper does in a sample stays in its string for that sample (cb_string.hpp, "The
//     added partial"; ADR-0016).
//
// The scenes hold nothing but strings, dampers and a bridge: no hammers, contacts, reverberant tail or
// microphones. A string swings in two directions, and each direction counts as a string here. The bridge is a
// board of 300 synthetic modes with 16 or 32 rows, one for each of the bridge's unknown velocities; every
// string stands on a row. Every string's first mode starts with a velocity of 1 mm/s, so all of them move.
//
//   entry               one iteration  what the argument chooses
//   BM_DamperStrings/0  one sample     no damper: 2 ports a string, the hammer's and the end on the bridge
//   BM_DamperStrings/1  one sample     a lifted damper on every string (c = 0): 3 ports a string
//   BM_DamperStrings/2  one sample     a pressed damper on every string: 3 ports and the dashpot's terms
//   BM_DamperStrings/3  one sample     as 0, with a known force on every string's hammer port in every sample
//   BM_DamperTypical/0  one sample     the piano, pedal up: 8 keys held, the other damped keys' dampers down
//   BM_DamperTypical/2  one sample     the piano, pedal down: every damper lifted
//   BM_DamperRelease/0  one event      the piano's dampers, all lifted or all put down, in turn
//
// The arguments that are missing. BM_DamperTypical/1 and /3 and BM_DamperRelease/1 and /2 timed two cheaper
// stand-ins for the dashpot: a larger loss in each mode, and a mix of that with the dashpot. They are
// withdrawn: every damped key gets the physical dashpot, whatever it costs (decided 2026-12-06: ADR-0002
// section 11, question 3). The other arguments kept their numbers and their scenes.
//
//   counter           what it says
//   items_per_second  mode updates per second: every mode of the strings and the board once per sample
//   modes             how many modes that is: 14,166 in BM_DamperStrings, 20,572 in BM_DamperTypical
//   strings           the strings of the scene (472); in BM_DamperRelease those an event changes (358)
//   engaged           strings with a pressed damper: counted in BM_DamperTypical, stated in BM_DamperStrings
//   runs              groups of neighbors in memory with equal ports, each stepped by one kernel call in each
//                     of a sample's two passes: 2, the damped strings and the undamped ones
//   rows              rows of the bridge whose solve an event changes: 0 of 32, as said above
//   refactor_share    the share of events that made that solve anew instead of correcting it: 0
//
// At 48 kHz a sample lasts 20.8 us: a time per sample above that is more than one core can do in real time.

#include <cmath>
#include <cstdint>
#include <vector>

#include <benchmark/benchmark.h>

#include "bdsm/assemblies/dampers.hpp"
#include "bdsm/assemblies/piano_tables.hpp"
#include "bdsm/config.hpp"
#include "bdsm/junctions/cluster.hpp"
#include "bdsm/resonators/string_modes.hpp"
#include "bdsm/rt/denormal.hpp"

#include "t21/builders.hpp"

namespace {

using S = bdsm::sample_t;  ///< the audio path's sample type

// The scenes are built by the library of T21, the test that a scene's samples do not depend on the number of
// threads (tests/cpp/t21/builders.hpp). The piano's strings are those of the test's scene "typical"; the 460
// like strings of BM_DamperStrings are described here alone.

/// One string of a scene: its physics, its damper, its row on the bridge, and whether its key is held.
using Spec = bdsm::t21::DampedStringSpec;
/// The strings in one memory layout, damped ones first, on a board; with the driver that moves the dampers.
using Scene = bdsm::t21::DampedStrings<S>;

// -- The string kernel: 460 like strings --------------------------------------------------------------------

/// One sample of 460 strings under each state of the damper (range(0) = v, the table above). They are 230
/// strings tuned from A0 (27.5 Hz) up, 30 to the octave, each in two directions, with at most 48 modes; a
/// damper, where v gives one, is C3's felt on every string. They form one run, so the difference between two
/// arguments is what the strings' step costs more (for v = 3 the calls that give the forces are in it). Not
/// timed: the building, and any change of a dashpot (BM_DamperRelease).
void BM_DamperStrings(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  const int v = static_cast<int>(state.range(0));
  std::vector<Spec> specs;
  for (int i = 0; i < 230; ++i) {
    for (int pol = 0; pol < 2; ++pol) {
      Spec s;
      s.sp.max_modes = 48;
      s.sp.tension_n = bdsm::string_tension_for_f0(s.sp, 27.5 * std::pow(2.0, i / 30.0));
      s.dk = bdsm::default_piano_damper(48);
      s.dk.has_damper = v == 1 || v == 2;  // without one the string gets no damper port
      s.c_full = bdsm::damper_c_for_t60(s.sp, s.dk.position, s.dk.width_m, s.dk.t60_s);
      s.row = i % 16;
      // Both directions stand on one row; the horizontal one feels a tenth of the row's admittance (w^2).
      s.w = pol == 0 ? 1.0 : std::sqrt(0.1);
      s.damper = i % 69;  // the piano has 69 dampers, A0 to F6; nothing moves them here
      s.held = v == 1;    // a held key's damper is lifted: c = 0, and the port stays
      specs.push_back(s);
    }
  }
  Scene sc(specs, 16, false, 0.0);  // 16 rows, all vertical; a held string's damper fully lifted
  if (!sc.ok || !sc.cluster.prepared() || sc.cluster.string_runs() != 1) {
    state.SkipWithError("the scene did not build, or its strings did not form one run");
    return;
  }
  std::int64_t modes = sc.board.modes();
  for (auto& s : sc.strings) modes += s->bank().modes();
  const int struck = v == 3 ? static_cast<int>(sc.strings.size()) : 0;
  std::uint32_t k = 0;
  for (auto _ : state) {
    // v = 3: a force of 1 to 7 mN on each hammer port, its sign turning from sample to sample, given again
    // each time because a step uses it up. It is a known force, one given before the step; a hammer's is not,
    // the step's solve finds it. It costs a second pass over the modes: the step sums ahead of time what the
    // next sample needs, and a known force makes those sums void (string_layout.hpp, "The precomputed free
    // pass"). And it takes the kernel through its two-port step with both kinds of force, the known one and
    // the bridge's solved one, which no other entry here runs. The entry was made to time that step, whose
    // sums had not fitted the registers (docs/PROGRESS.md, "P5a's question 8, the spill").
    const double sign = (++k & 1u) != 0 ? 1.0 : -1.0;
    for (int i = 0; i < struck; ++i) sc.cluster.external_string_effort(i, 0, sign * 1e-3 * (1 + i % 7));
    sc.cluster.step<false>();
    benchmark::DoNotOptimize(sc.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["engaged"] = static_cast<double>(v == 2 ? 460 : 0);  // by construction, not counted
}
BENCHMARK(BM_DamperStrings)->Arg(0)->Arg(1)->Arg(2)->Arg(3)->Unit(benchmark::kMicrosecond);

// -- The piano's strings ------------------------------------------------------------------------------------

/// One sample of the piano's strings as they stand while it is played: 88 keys, one to three strings a key,
/// each in two directions, with the table's mode counts, on 32 rows (16 bridge segments, vertical and
/// horizontal). range(0) = 0, the pedal up: eight held keys ring free (46 strings), and the dampers of the
/// other keys up to F6 press (312 strings). 2, the pedal down: no damper presses, though the 358 damper ports
/// stay. The keys above F6 have no damper (114 strings). Not timed: hammers, and the coming and going of a
/// damper.
void BM_DamperTypical(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  std::vector<Spec> specs = bdsm::t21::piano_strings(true);
  if (state.range(0) == 2)
    for (Spec& s : specs) s.held = true;  // the pedal down: every damper lifted, as if every key were held
  Scene sc(specs, 32, true, 0.0);
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  std::int64_t modes = sc.board.modes();
  int engaged = 0;
  for (auto& s : sc.strings) {
    modes += s->bank().modes();
    engaged += s->dashpot_engaged() ? 1 : 0;
  }
  for (auto _ : state) {
    sc.cluster.step<false>();
    benchmark::DoNotOptimize(sc.board.flow_end(0));
  }
  state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * modes);
  state.counters["modes"] = static_cast<double>(modes);
  state.counters["strings"] = static_cast<double>(sc.strings.size());
  state.counters["engaged"] = static_cast<double>(engaged);
  state.counters["runs"] = static_cast<double>(sc.cluster.string_runs());
}
BENCHMARK(BM_DamperTypical)->Arg(0)->Arg(2)->Unit(benchmark::kMicrosecond);

// -- A pedal event ------------------------------------------------------------------------------------------

/// One pedal event on the piano's strings: every damper is told its new engagement, 0 (lifted) or 1
/// (pressing) in turn, then the change is committed, as a playing cluster commits it at a control tick. Each
/// of the 358 damped strings takes its new c and works out what depends on it. None changes its impedance at
/// the bridge, so the bridge's matrix stands still, and that is counted (rows, refactor_share). What it costs
/// where the matrix has to follow is bench_host_updates.cpp's BM_PedalLift. Not timed: any sample; the
/// strings do not step here.
void BM_DamperRelease(benchmark::State& state) {
  bdsm::DenormalGuard guard;
  Scene sc(bdsm::t21::piano_strings(true), 32, true, 1.0);  // 1.0: the held keys' dampers press too
  if (!sc.ok || !sc.cluster.prepared()) {
    state.SkipWithError("the scene did not build");
    return;
  }
  bool up = false;  // every damper engaged now: the first event lifts them
  int refactors = 0, events = 0;
  for (auto _ : state) {
    up = !up;
    const double e = up ? 0.0 : 1.0;
    // The driver has 128 slots and the piano fills 69 of them; an empty one has no string to change.
    for (int d = 0; d < sc.drv.dampers(); ++d) (void)sc.drv.set_engagement(d, e);
    (void)sc.cluster.apply_host_updates();
    refactors += sc.cluster.last_host_update().rebuilt_blocks;
    ++events;
    int rows = sc.cluster.last_host_update().rows;
    benchmark::DoNotOptimize(rows);
  }
  state.counters["rows"] = static_cast<double>(sc.cluster.last_host_update().rows);
  state.counters["strings"] = static_cast<double>(sc.cluster.last_host_update().strings);
  state.counters["refactor_share"] =
      static_cast<double>(refactors) / static_cast<double>(events > 0 ? events : 1);
}
BENCHMARK(BM_DamperRelease)->Arg(0)->Unit(benchmark::kMicrosecond);

}  // namespace
