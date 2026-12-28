// -- Assemblies / Piano tables (implementation): the tables, and a key made from its rows -------------------
// OBJECT:    the strings of two grands, 211 and 274 cm long, and the hammers for both, 88 rows each;
//            default_piano_key, which turns a key's rows into its specification; first_treble_note.
// INVARIANT: a row holds what a maker measures or chooses; what follows from it (the mass of a winding, the
//            tension) is worked out here and stands nowhere else.
// ENFORCED:  test: test_string_key.cpp's "the default strings are a Steinway B's: how many, how long, how
//            hard they pull, how stiff", "the concert grand's strings: how many, how long, how hard they
//            pull, how stiff" and its cases on the strike points and the tuning; test_piano.cpp's "the
//            default piano is a valid spec with the tables' keys"; test_board_standin.py's comparison of the
//            lengths with the Python reference's.
// SEE:       piano_tables.hpp (how a key follows from its rows); ADR-0002 1.1 (the decisions of 2026-12-23);
//            ADR-0010 (the concert grand).
//
// Overview. A piano's strings and hammers are data, and here they are: one row for each key, as a maker would
// list it, with a comment above each table on where its columns come from. default_piano_key takes a key's
// rows and adds what follows from them: the mass of the copper from the two wires' diameters (string_of), the
// felt's force on one string from that of the whole hammer (hammer_of), and last of all the tension that
// brings each string to its pitch. Both pianos have the same hammers (ADR-0010), which strike a string at the
// same fraction of its length.

#include "bdsm/assemblies/piano_tables.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

#include "bdsm/assemblies/piano_model.hpp"

namespace bdsm {
namespace {

// ===========================================================================================================
// What a table holds
// ===========================================================================================================

constexpr int kLowestNote = 21;  ///< A0, the first row
constexpr int kKeys = 88;        ///< to C8

/// The copper wound round a string; {} on a plain one.
struct Winding {
  double wire_m = 0.0;      ///< the copper wire's diameter
  double bare_share = 0.0;  ///< how much of the string's length it leaves bare at either end
  double stiffens = 0.0;    ///< how much stiffer it makes the core, as a share of the core's own stiffness
};

/// One key's strings as a piano maker lists them, all alike.
struct StringRow {
  int strings;      ///< how many: 1 to 3
  double length_m;  ///< their speaking length
  double wire_m;    ///< the steel wire's diameter, of a wound string its core's
  Winding copper;   ///< what is wound round it
};

/// One key's hammer.
struct HammerRow {
  double strike_position;   ///< where it strikes, as a fraction of the string
  double mass_kg;           ///< its mass
  double felt_alpha;        ///< the exponent of its felt
  double felt_force_1mm_n;  ///< the felt's force at 1 mm compression: the whole hammer's, on all its strings
  double felt_width_m;      ///< the felt's contact width along the string
};

/// A piano: its strings and hammers, A0 to C8, and what they have in common.
struct PianoTable {
  int first_treble_note;                      ///< the lowest key on the long bridge (MIDI)
  double steel_pa;                            ///< the Young's modulus of its wires, plain ones and cores
  double felt_loss_s_m;                       ///< how much its felts lose: Hunt and Crossley's lambda [s/m]
  std::span<const StringRow, kKeys> strings;  ///< A0 first
  std::span<const HammerRow, kKeys> hammers;  ///< A0 first
};

// ===========================================================================================================
// The strings of a grand of 211 cm
// ===========================================================================================================
// The strings are a Steinway B's: numbers, lengths, wires and copper from M. Matthias, Steinway Service
// Manual (1990), as plotted in A. Bogucki, A. Wlodarczyk and P. Nurowski, "Acoustic Decaphonic Piano",
// Archives of Acoustics 50(3), 2025, Fig. 4, doi 10.24425/aoa.2025.154818 (CC BY 4.0). Two readings of ours:
// B3 is 697 mm long, where the figure has 679, a misprint by its neighbors and by the measured stiffness; and
// the plain wires have the inch gauge's diameters for the figure's numbers (no. 13 is 0.031 in, no. 20 0.045
// in), 1.6% more than the metric gauge's, because the stiffness measured on a recorded B asks for them. 236
// strings pull with 173 kN; the maker's figure is 173.7.
//
// The steel has 202 GPa, as makers of music wire state. The plain strings of a recorded B (University of Iowa
// Musical Instrument Samples) confirm it: from F2 to A6 the stiffness read from their partials is the
// table's within 6%. Above that the table is 3 to 22% stiffer, where a string is a few centimetres long, a
// millimetre of it counts, and two or three partials are all that can be read.
//
// The copper ends before the string does. How much of it is bare at either end, and how much stiffer the
// copper makes the core where it lies, were read from the partials of the same recording (ADR-0006 4.1 and
// its derivations, 12): the string of three parts that lies on partials 1 to 40, evened out over the keys.
// Bare ends of 16 to 22 mm. The stiffening is known to some 10 to 20%: a core 1% thinner than its number says
// has 4% less stiffness. For the last three keys the recording gives a little less than none (-3, -8 and
// -18%), which no copper does, so they have 0.
//
// Approved by the owner, 2026-12-23.
//
//   strings, length, wire, {copper wire, bare share at either end, stiffening}  // the key, its wire's number
constexpr StringRow kStrings211[kKeys] = {
    {1, 1.506, 1.600e-3, {2.15e-3, 0.0139, 0.38}},  // A0, 26
    {1, 1.491, 1.500e-3, {2.00e-3, 0.0144, 0.50}},  // A#0, 25
    {1, 1.473, 1.400e-3, {1.95e-3, 0.0146, 0.77}},  // B0, 24
    {1, 1.450, 1.400e-3, {1.85e-3, 0.0149, 0.52}},  // C1, 24
    {1, 1.427, 1.300e-3, {1.85e-3, 0.0151, 0.78}},  // C#1, 23
    {1, 1.410, 1.300e-3, {1.70e-3, 0.0154, 0.44}},  // D1, 23
    {1, 1.387, 1.300e-3, {1.60e-3, 0.0155, 0.21}},  // D#1, 23
    {1, 1.361, 1.225e-3, {1.50e-3, 0.0156, 0.25}},  // E1, 22
    {2, 1.335, 1.075e-3, {1.20e-3, 0.0156, 0.32}},  // F1, 19
    {2, 1.307, 1.075e-3, {1.10e-3, 0.0157, 0.12}},  // F#1, 19
    {2, 1.283, 1.025e-3, {1.00e-3, 0.0157, 0.16}},  // G1, 18
    {2, 1.255, 1.025e-3, {0.95e-3, 0.0157, 0.12}},  // G#1, 18
    {2, 1.231, 1.025e-3, {0.90e-3, 0.0157, 0.12}},  // A1, 18
    {2, 1.200, 1.000e-3, {0.85e-3, 0.0156, 0.20}},  // A#1, 17.5
    {2, 1.170, 1.000e-3, {0.80e-3, 0.0156, 0.17}},  // B1, 17.5
    {2, 1.138, 1.000e-3, {0.75e-3, 0.0156, 0.10}},  // C2, 17.5
    {2, 1.111, 0.975e-3, {0.70e-3, 0.0156, 0.09}},  // C#2, 17
    {2, 1.081, 0.975e-3, {0.65e-3, 0.0156, 0.00}},  // D2, 17
    {2, 1.052, 0.950e-3, {0.60e-3, 0.0157, 0.00}},  // D#2, 16.5
    {2, 1.027, 0.950e-3, {0.55e-3, 0.0158, 0.00}},  // E2, 16.5
    {3, 1.472, 1.1430e-3, {}},                      // F2, 20
    {3, 1.441, 1.1430e-3, {}},                      // F#2, 20
    {3, 1.415, 1.0922e-3, {}},                      // G2, 19
    {3, 1.381, 1.0922e-3, {}},                      // G#2, 19
    {3, 1.340, 1.0922e-3, {}},                      // A2, 19
    {3, 1.308, 1.0922e-3, {}},                      // A#2, 19
    {3, 1.275, 1.0922e-3, {}},                      // B2, 19
    {3, 1.215, 1.0414e-3, {}},                      // C3, 18
    {3, 1.161, 1.0414e-3, {}},                      // C#3, 18
    {3, 1.111, 1.0414e-3, {}},                      // D3, 18
    {3, 1.060, 1.0414e-3, {}},                      // D#3, 18
    {3, 1.001, 1.0414e-3, {}},                      // E3, 18
    {3, 0.959, 1.0414e-3, {}},                      // F3, 18
    {3, 0.908, 1.0414e-3, {}},                      // F#3, 18
    {3, 0.862, 1.0414e-3, {}},                      // G3, 18
    {3, 0.817, 0.9906e-3, {}},                      // G#3, 17
    {3, 0.776, 0.9906e-3, {}},                      // A3, 17
    {3, 0.735, 0.9906e-3, {}},                      // A#3, 17
    {3, 0.697, 0.9906e-3, {}},                      // B3, 17
    {3, 0.657, 0.9906e-3, {}},                      // C4, 17
    {3, 0.622, 0.9906e-3, {}},                      // C#4, 17
    {3, 0.589, 0.9906e-3, {}},                      // D4, 17
    {3, 0.559, 0.9906e-3, {}},                      // D#4, 17
    {3, 0.527, 0.9906e-3, {}},                      // E4, 17
    {3, 0.498, 0.9906e-3, {}},                      // F4, 17
    {3, 0.473, 0.9906e-3, {}},                      // F#4, 17
    {3, 0.448, 0.9906e-3, {}},                      // G4, 17
    {3, 0.427, 0.9652e-3, {}},                      // G#4, 16.5
    {3, 0.403, 0.9652e-3, {}},                      // A4, 16.5
    {3, 0.384, 0.9652e-3, {}},                      // A#4, 16.5
    {3, 0.365, 0.9652e-3, {}},                      // B4, 16.5
    {3, 0.337, 0.9652e-3, {}},                      // C5, 16.5
    {3, 0.322, 0.9398e-3, {}},                      // C#5, 16
    {3, 0.311, 0.9398e-3, {}},                      // D5, 16
    {3, 0.298, 0.9398e-3, {}},                      // D#5, 16
    {3, 0.286, 0.9398e-3, {}},                      // E5, 16
    {3, 0.272, 0.9398e-3, {}},                      // F5, 16
    {3, 0.256, 0.9398e-3, {}},                      // F#5, 16
    {3, 0.242, 0.9144e-3, {}},                      // G5, 15.5
    {3, 0.230, 0.9144e-3, {}},                      // G#5, 15.5
    {3, 0.219, 0.9144e-3, {}},                      // A5, 15.5
    {3, 0.206, 0.9144e-3, {}},                      // A#5, 15.5
    {3, 0.197, 0.9144e-3, {}},                      // B5, 15.5
    {3, 0.188, 0.9144e-3, {}},                      // C6, 15.5
    {3, 0.178, 0.8890e-3, {}},                      // C#6, 15
    {3, 0.168, 0.8890e-3, {}},                      // D6, 15
    {3, 0.159, 0.8890e-3, {}},                      // D#6, 15
    {3, 0.151, 0.8890e-3, {}},                      // E6, 15
    {3, 0.140, 0.8890e-3, {}},                      // F6, 15
    {3, 0.133, 0.8890e-3, {}},                      // F#6, 15
    {3, 0.126, 0.8636e-3, {}},                      // G6, 14.5
    {3, 0.122, 0.8636e-3, {}},                      // G#6, 14.5
    {3, 0.114, 0.8636e-3, {}},                      // A6, 14.5
    {3, 0.108, 0.8636e-3, {}},                      // A#6, 14.5
    {3, 0.101, 0.8382e-3, {}},                      // B6, 14
    {3, 0.094, 0.8382e-3, {}},                      // C7, 14
    {3, 0.089, 0.8382e-3, {}},                      // C#7, 14
    {3, 0.084, 0.8382e-3, {}},                      // D7, 14
    {3, 0.080, 0.8128e-3, {}},                      // D#7, 13.5
    {3, 0.074, 0.8128e-3, {}},                      // E7, 13.5
    {3, 0.071, 0.8128e-3, {}},                      // F7, 13.5
    {3, 0.067, 0.8128e-3, {}},                      // F#7, 13.5
    {3, 0.064, 0.7874e-3, {}},                      // G7, 13
    {3, 0.060, 0.7874e-3, {}},                      // G#7, 13
    {3, 0.057, 0.7874e-3, {}},                      // A7, 13
    {3, 0.054, 0.7874e-3, {}},                      // A#7, 13
    {3, 0.051, 0.7874e-3, {}},                      // B7, 13
    {3, 0.049, 0.7874e-3, {}},                      // C8, 13
};

// ===========================================================================================================
// The strings of a concert grand of 274 cm
// ===========================================================================================================
// A grand built in Hamburg: numbers, lengths, cores and diameters over the copper as a piano technician
// listed them, in the table of a scaling program, for the pianotech list (5 July 2011,
// https://www.moypiano.com/ptg/pianotech.php/2011-July/037900.html). 243 strings pull with 208 kN; the
// maker's figure is 202. They fit the bridge of another such grand, which was measured while it was built:
// with these lengths the hammers of the 15 keys that were measured there stand in one straight line, 1.0 cm
// from it on average (rms) and 1.9 cm at most (ADR-0010, section 7). With the steel of the table above the
// plain strings have the stiffness that others measured on four concert grands, to 3% (rms) from F2 to C6.
//
// The copper. For its bare ends the list has 13 mm at both ends of every wound string, which looks like the
// program's default; so here they are as long as those of the grand of 211 cm, key by key (16 to 22 mm). How
// much the copper stiffens the core it does not say: the stiffening is the one that gives the strings, over
// their partials 1 to 40, the inharmonicity measured on those four (the medians; F. Rigaud, thesis, Telecom
// ParisTech 2013, tel-01078150, appendix D, and J. Jaatinen and J. Patynen, J. Acoust. Soc. Am. 152(2), 1146,
// 2022), evened out over the keys. So the strings stand within 7% rms of the four pianos' median, and so do
// the four.
//
// Approved by the owner, 2026-12-24 (ADR-0010, question 1).
//
//   strings, length, wire, {copper wire, bare share at either end, stiffening}  // the key, its wire's number
constexpr StringRow kStrings274[kKeys] = {
    {1, 2.026, 1.6002e-3, {1.638e-3, 0.0103, 0.43}},  // A0, 26
    {1, 2.021, 1.6002e-3, {1.511e-3, 0.0106, 0.36}},  // A#0, 26
    {1, 2.013, 1.5494e-3, {1.435e-3, 0.0107, 0.31}},  // B0, 25.5
    {1, 2.000, 1.4478e-3, {1.384e-3, 0.0108, 0.26}},  // C1, 24.5
    {1, 1.990, 1.4478e-3, {1.257e-3, 0.0108, 0.22}},  // C#1, 24.5
    {1, 1.975, 1.3462e-3, {1.181e-3, 0.0110, 0.19}},  // D1, 23.5
    {1, 1.955, 1.3462e-3, {1.105e-3, 0.0110, 0.17}},  // D#1, 23.5
    {1, 1.933, 1.3462e-3, {1.029e-3, 0.0110, 0.14}},  // E1, 23.5
    {2, 1.900, 1.2192e-3, {0.864e-3, 0.0110, 0.13}},  // F1, 21.5
    {2, 1.870, 1.2192e-3, {0.787e-3, 0.0110, 0.11}},  // F#1, 21.5
    {2, 1.835, 1.1684e-3, {0.711e-3, 0.0110, 0.10}},  // G1, 20.5
    {2, 1.796, 1.1176e-3, {0.635e-3, 0.0110, 0.09}},  // G#1, 19.5
    {2, 1.751, 1.0668e-3, {0.559e-3, 0.0110, 0.08}},  // A1, 18.5
    {3, 1.707, 0.9652e-3, {0.483e-3, 0.0110, 0.08}},  // A#1, 16.5
    {3, 1.659, 0.9652e-3, {0.444e-3, 0.0110, 0.07}},  // B1, 16.5
    {3, 1.604, 0.9652e-3, {0.419e-3, 0.0111, 0.07}},  // C2, 16.5
    {3, 1.550, 0.9652e-3, {0.394e-3, 0.0112, 0.07}},  // C#2, 16.5
    {3, 1.493, 0.9144e-3, {0.368e-3, 0.0113, 0.06}},  // D2, 15.5
    {3, 1.435, 0.9144e-3, {0.330e-3, 0.0115, 0.06}},  // D#2, 15.5
    {3, 1.375, 0.9144e-3, {0.343e-3, 0.0118, 0.06}},  // E2, 15.5
    {3, 1.832, 1.1938e-3, {}},                        // F2, 21
    {3, 1.750, 1.1938e-3, {}},                        // F#2, 21
    {3, 1.661, 1.1938e-3, {}},                        // G2, 21
    {3, 1.585, 1.1938e-3, {}},                        // G#2, 21
    {3, 1.515, 1.1430e-3, {}},                        // A2, 20
    {3, 1.443, 1.1430e-3, {}},                        // A#2, 20
    {3, 1.371, 1.1430e-3, {}},                        // B2, 20
    {3, 1.295, 1.1430e-3, {}},                        // C3, 20
    {3, 1.224, 1.1430e-3, {}},                        // C#3, 20
    {3, 1.159, 1.1430e-3, {}},                        // D3, 20
    {3, 1.096, 1.0922e-3, {}},                        // D#3, 19
    {3, 1.034, 1.0922e-3, {}},                        // E3, 19
    {3, 0.977, 1.0922e-3, {}},                        // F3, 19
    {3, 0.924, 1.0922e-3, {}},                        // F#3, 19
    {3, 0.870, 1.0922e-3, {}},                        // G3, 19
    {3, 0.823, 1.0922e-3, {}},                        // G#3, 19
    {3, 0.774, 1.0922e-3, {}},                        // A3, 19
    {3, 0.735, 1.0414e-3, {}},                        // A#3, 18
    {3, 0.701, 1.0414e-3, {}},                        // B3, 18
    {3, 0.664, 1.0414e-3, {}},                        // C4, 18
    {3, 0.630, 1.0414e-3, {}},                        // C#4, 18
    {3, 0.598, 1.0414e-3, {}},                        // D4, 18
    {3, 0.570, 1.0414e-3, {}},                        // D#4, 18
    {3, 0.540, 0.9906e-3, {}},                        // E4, 17
    {3, 0.509, 0.9906e-3, {}},                        // F4, 17
    {3, 0.482, 0.9906e-3, {}},                        // F#4, 17
    {3, 0.455, 0.9906e-3, {}},                        // G4, 17
    {3, 0.430, 0.9906e-3, {}},                        // G#4, 17
    {3, 0.407, 0.9906e-3, {}},                        // A4, 17
    {3, 0.387, 0.9906e-3, {}},                        // A#4, 17
    {3, 0.368, 0.9906e-3, {}},                        // B4, 17
    {3, 0.350, 0.9652e-3, {}},                        // C5, 16.5
    {3, 0.332, 0.9652e-3, {}},                        // C#5, 16.5
    {3, 0.310, 0.9652e-3, {}},                        // D5, 16.5
    {3, 0.296, 0.9652e-3, {}},                        // D#5, 16.5
    {3, 0.281, 0.9652e-3, {}},                        // E5, 16.5
    {3, 0.266, 0.9652e-3, {}},                        // F5, 16.5
    {3, 0.253, 0.9398e-3, {}},                        // F#5, 16
    {3, 0.241, 0.9398e-3, {}},                        // G5, 16
    {3, 0.229, 0.9398e-3, {}},                        // G#5, 16
    {3, 0.217, 0.9398e-3, {}},                        // A5, 16
    {3, 0.205, 0.9398e-3, {}},                        // A#5, 16
    {3, 0.196, 0.9398e-3, {}},                        // B5, 16
    {3, 0.183, 0.9144e-3, {}},                        // C6, 15.5
    {3, 0.175, 0.9144e-3, {}},                        // C#6, 15.5
    {3, 0.166, 0.9144e-3, {}},                        // D6, 15.5
    {3, 0.159, 0.9144e-3, {}},                        // D#6, 15.5
    {3, 0.150, 0.9144e-3, {}},                        // E6, 15.5
    {3, 0.142, 0.9144e-3, {}},                        // F6, 15.5
    {3, 0.134, 0.9144e-3, {}},                        // F#6, 15.5
    {3, 0.128, 0.9144e-3, {}},                        // G6, 15.5
    {3, 0.125, 0.8890e-3, {}},                        // G#6, 15
    {3, 0.117, 0.8890e-3, {}},                        // A6, 15
    {3, 0.111, 0.8890e-3, {}},                        // A#6, 15
    {3, 0.105, 0.8890e-3, {}},                        // B6, 15
    {3, 0.099, 0.8890e-3, {}},                        // C7, 15
    {3, 0.092, 0.8636e-3, {}},                        // C#7, 14.5
    {3, 0.0885, 0.8636e-3, {}},                       // D7, 14.5
    {3, 0.084, 0.8636e-3, {}},                        // D#7, 14.5
    {3, 0.080, 0.8636e-3, {}},                        // E7, 14.5
    {3, 0.074, 0.8382e-3, {}},                        // F7, 14
    {3, 0.069, 0.8382e-3, {}},                        // F#7, 14
    {3, 0.0655, 0.8382e-3, {}},                       // G7, 14
    {3, 0.063, 0.8382e-3, {}},                        // G#7, 14
    {3, 0.061, 0.8128e-3, {}},                        // A7, 13.5
    {3, 0.058, 0.8128e-3, {}},                        // A#7, 13.5
    {3, 0.056, 0.8128e-3, {}},                        // B7, 13.5
    {3, 0.054, 0.8128e-3, {}},                        // C8, 13.5
};

// ===========================================================================================================
// The hammers, for both
// ===========================================================================================================
// The hammers' masses are placeholders (to be calibrated at M10): 11 g at A0, 8 at C4, 4.5 at C8, evenly
// between the Cs. Their widths span ADR-0001 9.17's 1 to 2 cm, narrowing toward the treble. A felt lies on
// the string up to 0.75 of the way to its near end, at most: from D7 up it is 1.5 times as wide as the strike
// point of the grand of 211 cm is far from the end (4.5 mm at C8). The concert grand's strings are longer up
// there, and it reaches 0.67 to 0.73 of the way.
//
// The felts. A real row of hammers runs on evenly, from soft in the bass to hard in the treble, whatever each
// one strikes. So the table has the force of the whole hammer, in newtons at 1 mm of compression: 50 at A0,
// 80 at C2, 100 at C3, 175 at C4, 350 at C5, 900 at C6, 2,500 at F#6, 5,000 at C7 and 15,000 at C8, straight
// lines in the logarithm between them, and the key's strings share it. Up to F#6 that lies midway between two
// recorded grands, a Steinway B (University of Iowa Musical Instrument Samples) and a Yamaha C5 (Salamander
// Grand Piano V3, Alexander Holm, CC BY 3.0), whose felts are read from how each partial grows with the blow;
// above, it stays under both. The loss, 0.8 s/m, is what both ask for, and contact times measured on a third
// grand (KTH). So is an exponent of 2.5 at least. (ADR-0011 has the evidence. Until then every string got the
// force of the whole hammer, so that a hammer became twice as hard where a second string came, and a loss of
// 0.1.)
//
// The strike points. A hammer at a fraction x of the string gives partial n the weight sin(n pi x), so it
// cannot excite a partial with a node there. At exactly 1/8 on every key, as it was until 2026-12-23,
// partials 8, 16 and 24 of every note are missing, at the same number on every key, which happens on no
// piano. Up to C5 these are read from the partials that are missing in that B's recorded single notes, key by
// key, to 0.05 in the denominator (partials 8.55, 17, 25.6 and 34 on nearly every key from B0 to E2), and at
// C6 less surely; above it they follow Conklin's published curves for grands (Five lectures on the acoustics
// of the piano, KTH, 1990, Fig. 11), which end near 1/16 at C8. Between 16 keys they run evenly.
//
// All this approved by the owner, 2026-12-23. The concert grand takes the same hammers (ADR-0010).
//
//   strike point, mass, exponent, force, width  // the key
constexpr HammerRow kHammers[kKeys] = {
    {0.11550, 11.00e-3, 2.500, 50.0, 20.0e-3},   // A0
    {0.11590, 10.93e-3, 2.500, 51.59, 19.9e-3},  // A#0
    {0.11630, 10.87e-3, 2.500, 53.23, 19.7e-3},  // B0
    {0.11670, 10.80e-3, 2.500, 54.93, 19.6e-3},  // C1
    {0.11710, 10.73e-3, 2.500, 56.68, 19.5e-3},  // C#1
    {0.11750, 10.67e-3, 2.500, 58.48, 19.3e-3},  // D1
    {0.11740, 10.60e-3, 2.500, 60.34, 19.2e-3},  // D#1
    {0.11730, 10.53e-3, 2.500, 62.26, 19.1e-3},  // E1
    {0.11720, 10.47e-3, 2.500, 64.24, 18.9e-3},  // F1
    {0.11710, 10.40e-3, 2.500, 66.29, 18.8e-3},  // F#1
    {0.11700, 10.33e-3, 2.500, 68.4, 18.7e-3},   // G1
    {0.11690, 10.27e-3, 2.500, 70.58, 18.5e-3},  // G#1
    {0.11680, 10.20e-3, 2.500, 72.82, 18.4e-3},  // A1
    {0.11670, 10.13e-3, 2.500, 75.14, 18.3e-3},  // A#1
    {0.11660, 10.07e-3, 2.500, 77.53, 18.1e-3},  // B1
    {0.11650, 10.00e-3, 2.500, 80.0, 18.0e-3},   // C2
    {0.11695, 9.92e-3, 2.500, 81.5, 17.8e-3},    // C#2
    {0.11740, 9.83e-3, 2.500, 83.03, 17.7e-3},   // D2
    {0.11785, 9.75e-3, 2.500, 84.59, 17.5e-3},   // D#2
    {0.11830, 9.67e-3, 2.500, 86.18, 17.3e-3},   // E2
    {0.11858, 9.58e-3, 2.500, 87.79, 17.2e-3},   // F2
    {0.11886, 9.50e-3, 2.500, 89.44, 17.0e-3},   // F#2
    {0.11914, 9.42e-3, 2.500, 91.12, 16.8e-3},   // G2
    {0.11942, 9.33e-3, 2.500, 92.83, 16.7e-3},   // G#2
    {0.11970, 9.25e-3, 2.500, 94.57, 16.5e-3},   // A2
    {0.12027, 9.17e-3, 2.500, 96.35, 16.3e-3},   // A#2
    {0.12083, 9.08e-3, 2.500, 98.16, 16.2e-3},   // B2
    {0.12140, 9.00e-3, 2.500, 100.0, 16.0e-3},   // C3
    {0.12132, 8.92e-3, 2.500, 104.8, 15.8e-3},   // C#3
    {0.12124, 8.83e-3, 2.500, 109.8, 15.7e-3},   // D3
    {0.12117, 8.75e-3, 2.500, 115.0, 15.5e-3},   // D#3
    {0.12109, 8.67e-3, 2.500, 120.5, 15.3e-3},   // E3
    {0.12101, 8.58e-3, 2.513, 126.3, 15.2e-3},   // F3
    {0.12093, 8.50e-3, 2.525, 132.3, 15.0e-3},   // F#3
    {0.12086, 8.42e-3, 2.538, 138.6, 14.8e-3},   // G3
    {0.12078, 8.33e-3, 2.550, 145.2, 14.7e-3},   // G#3
    {0.12070, 8.25e-3, 2.562, 152.2, 14.5e-3},   // A3
    {0.11913, 8.17e-3, 2.575, 159.4, 14.3e-3},   // A#3
    {0.11757, 8.08e-3, 2.587, 167.0, 14.2e-3},   // B3
    {0.11600, 8.00e-3, 2.600, 175.0, 14.0e-3},   // C4
    {0.11450, 7.92e-3, 2.617, 185.4, 13.8e-3},   // C#4
    {0.11300, 7.83e-3, 2.633, 196.4, 13.7e-3},   // D4
    {0.11150, 7.75e-3, 2.650, 208.1, 13.5e-3},   // D#4
    {0.11000, 7.67e-3, 2.667, 220.5, 13.3e-3},   // E4
    {0.10957, 7.58e-3, 2.683, 233.6, 13.2e-3},   // F4
    {0.10913, 7.50e-3, 2.700, 247.5, 13.0e-3},   // F#4
    {0.10870, 7.42e-3, 2.717, 262.2, 12.8e-3},   // G4
    {0.10790, 7.33e-3, 2.733, 277.8, 12.7e-3},   // G#4
    {0.10710, 7.25e-3, 2.750, 294.3, 12.5e-3},   // A4
    {0.10630, 7.17e-3, 2.767, 311.8, 12.3e-3},   // A#4
    {0.10550, 7.08e-3, 2.783, 330.4, 12.2e-3},   // B4
    {0.10470, 7.00e-3, 2.800, 350.0, 12.0e-3},   // C5
    {0.10390, 6.92e-3, 2.817, 378.7, 11.9e-3},   // C#5
    {0.10310, 6.83e-3, 2.833, 409.7, 11.8e-3},   // D5
    {0.10230, 6.75e-3, 2.850, 443.2, 11.8e-3},   // D#5
    {0.10150, 6.67e-3, 2.867, 479.5, 11.7e-3},   // E5
    {0.10060, 6.58e-3, 2.883, 518.8, 11.6e-3},   // F5
    {0.09970, 6.50e-3, 2.900, 561.2, 11.5e-3},   // F#5
    {0.09880, 6.42e-3, 2.917, 607.2, 11.4e-3},   // G5
    {0.09790, 6.33e-3, 2.933, 656.9, 11.3e-3},   // G#5
    {0.09700, 6.25e-3, 2.950, 710.7, 11.2e-3},   // A5
    {0.09610, 6.17e-3, 2.967, 768.9, 11.2e-3},   // A#5
    {0.09520, 6.08e-3, 2.983, 831.9, 11.1e-3},   // B5
    {0.09430, 6.00e-3, 3.000, 900.0, 11.0e-3},   // C6
    {0.09310, 5.93e-3, 3.017, 1067.0, 10.9e-3},  // C#6
    {0.09190, 5.87e-3, 3.033, 1265.0, 10.8e-3},  // D6
    {0.09070, 5.80e-3, 3.050, 1500.0, 10.8e-3},  // D#6
    {0.08950, 5.73e-3, 3.067, 1778.0, 10.7e-3},  // E6
    {0.08830, 5.67e-3, 3.083, 2109.0, 10.6e-3},  // F6
    {0.08710, 5.60e-3, 3.100, 2500.0, 10.5e-3},  // F#6
    {0.08590, 5.53e-3, 3.117, 2806.0, 10.4e-3},  // G6
    {0.08470, 5.47e-3, 3.133, 3150.0, 10.3e-3},  // G#6
    {0.08349, 5.40e-3, 3.150, 3536.0, 10.2e-3},  // A6
    {0.08228, 5.33e-3, 3.167, 3969.0, 10.2e-3},  // A#6
    {0.08106, 5.27e-3, 3.183, 4454.0, 10.1e-3},  // B6
    {0.07985, 5.20e-3, 3.200, 5000.0, 10.0e-3},  // C7
    {0.07864, 5.14e-3, 3.225, 5479.0, 9.9e-3},   // C#7
    {0.07742, 5.08e-3, 3.250, 6005.0, 9.7e-3},   // D7
    {0.07621, 5.03e-3, 3.275, 6580.0, 9.1e-3},   // D#7
    {0.07500, 4.97e-3, 3.300, 7211.0, 8.3e-3},   // E7
    {0.07337, 4.91e-3, 3.325, 7903.0, 7.8e-3},   // F7
    {0.07175, 4.85e-3, 3.350, 8660.0, 7.2e-3},   // F#7
    {0.07012, 4.79e-3, 3.375, 9491.0, 6.7e-3},   // G7
    {0.06850, 4.73e-3, 3.400, 10400.0, 6.1e-3},  // G#7
    {0.06688, 4.67e-3, 3.425, 11400.0, 5.7e-3},  // A7
    {0.06525, 4.62e-3, 3.450, 12490.0, 5.2e-3},  // A#7
    {0.06363, 4.56e-3, 3.475, 13690.0, 4.8e-3},  // B7
    {0.06200, 4.50e-3, 3.500, 15000.0, 4.5e-3},  // C8
};

// ===========================================================================================================
// The pianos
// ===========================================================================================================

constexpr double kMusicWirePa = 202e9;  ///< the steel of both (above)
constexpr double kFeltLoss = 0.8;       ///< how much the felts of both lose [s/m] (above)

constexpr PianoTable kGrand211 = {41,  // F2: the bass bridge carries the wound strings, A0 to E2
                                  kMusicWirePa, kFeltLoss, kStrings211, kHammers};
constexpr PianoTable kGrand274 = {41,  // F2, as on the smaller one
                                  kMusicWirePa, kFeltLoss, kStrings274, kHammers};

/// The tables, by PianoModel.
const PianoTable& piano_table(PianoModel model) noexcept {
  switch (model) {
    case PianoModel::grand_211:
      break;
    case PianoModel::grand_274:
      return kGrand274;
  }
  return kGrand211;
}

}  // namespace

// ===========================================================================================================
// What the piano asks for
// ===========================================================================================================

/// Twelve equal steps to the octave, from A4 (69).
double midi_note_hz(int midi_note, double a4_hz) noexcept {
  return a4_hz * std::pow(2.0, (midi_note - 69) / 12.0);
}

/// Read from the piano's table.
int first_treble_note(PianoModel model) noexcept { return piano_table(model).first_treble_note; }

namespace {

/// One string of a key, in tune: its row's measures, and what follows from them.
StringPhysics string_of(const StringRow& row, double steel_pa, int midi_note) noexcept {
  StringPhysics string;
  string.length_m = row.length_m;
  string.core_diameter_m = row.wire_m;
  string.youngs_pa = steel_pa;

  // The copper. One turn of it is pi (d + w) long, and a metre of string has 1 / w turns.
  const Winding& copper = row.copper;
  string.winding_mass_kg_m = kWindingKgM3 * 0.25 * std::numbers::pi * std::numbers::pi * copper.wire_m *
                             (row.wire_m + copper.wire_m);
  // A wound string is a rod whose ends are bare. The plain ones keep the formula until milestone 4.
  string.rod = copper.wire_m > 0.0;
  string.bare_near_m = string.bare_bridge_m = copper.bare_share * row.length_m;
  string.winding_stiffens = copper.stiffens;

  // How it loses its energy: the law of ADR-0006 3.1, chosen by ear on 2026-12-23, its constants by the
  // decays of two measured pianos. Until then two fitted numbers stood here, b1 0.30 per second (A0) to 1.50
  // (C8) and b2 1e-9 s. They look fitted to whole piano tones, whose decay holds the board's share already,
  // and here the board takes its share once more.
  string.loss_law = true;

  // Its tension, last, since the pitch depends on all of the above. The first partial of the string alone (f0
  // sqrt(1 + B) on a plain one) is equal-tempered, not f0 of a string without stiffness. On a board, bridge
  // coupling moves it (piano_tables.hpp).
  string.tension_n = string_tension_for_f1(string, midi_note_hz(midi_note));
  return string;
}

/// The key's hammer, as each of its `strings` meets it.
HammerSpec hammer_of(const HammerRow& row, double felt_loss_s_m, int strings) noexcept {
  HammerSpec hammer;
  hammer.mass_kg = row.mass_kg;
  hammer.felt_alpha = row.felt_alpha;
  // Its strings lie side by side under one felt, and each presses into a part of its own.
  hammer.felt_force_1mm_n = row.felt_force_1mm_n / strings;
  hammer.felt_lambda_s_m = felt_loss_s_m;
  hammer.strike_position = row.strike_position;
  hammer.width_m = row.felt_width_m;
  return hammer;
}

}  // namespace

/// A key made from its rows: its strings, its hammer, and what a key needs that is played alone.
StringKeySpec default_piano_key(int midi_note, double fs, PianoModel model) noexcept {
  const int note = std::clamp(midi_note, kLowestNote, kLowestNote + kKeys - 1);
  const PianoTable& table = piano_table(model);
  const auto key = static_cast<std::size_t>(note - kLowestNote);
  const StringRow& row = table.strings[key];

  StringKeySpec spec;
  spec.midi_note = note;
  spec.fs = fs;
  spec.unison = row.strings;
  spec.hammer = hammer_of(table.hammers[key], table.felt_loss_s_m, row.strings);

  // Every string of the key the same, detuned by +-1 cent around the centre string.
  const StringPhysics string = string_of(row, table.steel_pa, note);
  for (StringPhysics& each : spec.strings) each = string;
  spec.detune_cents[0] = 0.0;
  spec.detune_cents[1] = spec.unison >= 2 ? 1.0 : 0.0;
  spec.detune_cents[2] = spec.unison >= 3 ? -1.0 : 0.0;

  // A small polarization offset lets the weakly coupled horizontal polarization reach the board, giving the
  // two-stage decay (ADR-0001 9.5; PROGRESS.md open question).
  spec.polarization_detune_cents = 0.3;

  // The key's own output, where a key is played alone: board velocity [m/s] to digital full scale. A0 at
  // velocity 127 peaks near -4 dBFS, the loudest key of the M2 single-string renders. One gain for every key,
  // so relative levels stay physical.
  spec.output_gain = 4.0;
  return spec;
}

}  // namespace bdsm
