// -- Assemblies / Piano tables (implementation): the tables, and a key made from a row ----------------------
// OBJECT:    kGrand211, the 88 rows of a grand of 211 cm; default_piano_key, which turns a row into a key's
//            specification; first_treble_note.
// INVARIANT: a row holds what a maker measures or chooses; what follows from it (the mass of a winding, the
//            tension) is worked out here and stands nowhere else.
// ENFORCED:  test: test_string_key.cpp's "the default strings are a Steinway B's: how many, how long, how
//            hard they pull, how stiff" and its cases on the strike points and the tuning; test_piano.cpp's
//            "the default piano is a valid spec with the tables' keys"; test_board_standin.py's comparison
//            of the lengths with the Python reference's.
// SEE:       piano_tables.hpp (how a key follows from its row); ADR-0002 1.1 (the decisions of 2026-12-23).
//
// Overview. A piano's strings and hammers are data, and here they are: one row for each key, as a maker would
// list it, with a comment above the table on where every column comes from. default_piano_key reads a row and
// adds what follows from it: the mass of the copper from the two wires' diameters (string_of), the felt's
// force on one string from that of the whole hammer (hammer_of), and last of all the tension that brings each
// string to its pitch. A second piano is a second table.

#include "bdsm/assemblies/piano_tables.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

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

/// One key as a piano maker lists it: its strings, all alike, and its hammer.
struct KeyRow {
  int strings;              ///< how many: 1 to 3
  double length_m;          ///< their speaking length
  double wire_m;            ///< the steel wire's diameter, of a wound string its core's
  Winding copper;           ///< what is wound round it
  double strike_position;   ///< where the hammer strikes, as a fraction of the string
  double hammer_mass_kg;    ///< the hammer's mass
  double felt_alpha;        ///< the exponent of its felt
  double felt_force_1mm_n;  ///< the felt's force at 1 mm compression: the whole hammer's, on all its strings
  double felt_width_m;      ///< the felt's contact width along the string
};

/// A piano: its keys, A0 to C8, the steel of its strings, and where its long bridge begins.
struct PianoTable {
  int first_treble_note;  ///< the lowest key on the long bridge (MIDI)
  double felt_loss_s_m;   ///< how much its felts lose: Hunt and Crossley's lambda [s/m]
  double steel_pa;        ///< the Young's modulus of its wires, plain ones and cores
  KeyRow key[kKeys];      ///< A0 first
};

// ===========================================================================================================
// A grand of 211 cm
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
// The hammers' masses are placeholders (to be calibrated at M10): 11 g at A0, 8 at C4, 4.5 at C8, evenly
// between the Cs. Their widths span ADR-0001 9.17's 1 to 2 cm, narrowing toward the treble. A felt lies on
// the string up to 0.75 of the way to its near end, at most, so from D7 up it is 1.5 times as wide as the
// strike point is far from the end (4.5 mm at C8).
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
// All this approved by the owner, 2026-12-23.
//
//   strings, length, wire, {copper wire, bare share at either end, stiffening}, strike point;
//   hammer: mass, exponent, force, width  // the key, the number of its steel wire
constexpr PianoTable kGrand211 = {
    41,     // F2: the bass bridge carries the wound strings, A0 to E2
    0.8,    // the felts' loss
    202e9,  // the steel
    {
        {1, 1.506, 1.600e-3, {2.15e-3, 0.0139, 0.38}, 0.11550, 11.00e-3, 2.500, 50.0, 20.0e-3},   // A0, 26
        {1, 1.491, 1.500e-3, {2.00e-3, 0.0144, 0.50}, 0.11590, 10.93e-3, 2.500, 51.59, 19.9e-3},  // A#0, 25
        {1, 1.473, 1.400e-3, {1.95e-3, 0.0146, 0.77}, 0.11630, 10.87e-3, 2.500, 53.23, 19.7e-3},  // B0, 24
        {1, 1.450, 1.400e-3, {1.85e-3, 0.0149, 0.52}, 0.11670, 10.80e-3, 2.500, 54.93, 19.6e-3},  // C1, 24
        {1, 1.427, 1.300e-3, {1.85e-3, 0.0151, 0.78}, 0.11710, 10.73e-3, 2.500, 56.68, 19.5e-3},  // C#1, 23
        {1, 1.410, 1.300e-3, {1.70e-3, 0.0154, 0.44}, 0.11750, 10.67e-3, 2.500, 58.48, 19.3e-3},  // D1, 23
        {1, 1.387, 1.300e-3, {1.60e-3, 0.0155, 0.21}, 0.11740, 10.60e-3, 2.500, 60.34, 19.2e-3},  // D#1, 23
        {1, 1.361, 1.225e-3, {1.50e-3, 0.0156, 0.25}, 0.11730, 10.53e-3, 2.500, 62.26, 19.1e-3},  // E1, 22
        {2, 1.335, 1.075e-3, {1.20e-3, 0.0156, 0.32}, 0.11720, 10.47e-3, 2.500, 64.24, 18.9e-3},  // F1, 19
        {2, 1.307, 1.075e-3, {1.10e-3, 0.0157, 0.12}, 0.11710, 10.40e-3, 2.500, 66.29, 18.8e-3},  // F#1, 19
        {2, 1.283, 1.025e-3, {1.00e-3, 0.0157, 0.16}, 0.11700, 10.33e-3, 2.500, 68.4, 18.7e-3},   // G1, 18
        {2, 1.255, 1.025e-3, {0.95e-3, 0.0157, 0.12}, 0.11690, 10.27e-3, 2.500, 70.58, 18.5e-3},  // G#1, 18
        {2, 1.231, 1.025e-3, {0.90e-3, 0.0157, 0.12}, 0.11680, 10.20e-3, 2.500, 72.82, 18.4e-3},  // A1, 18
        {2, 1.200, 1.000e-3, {0.85e-3, 0.0156, 0.20}, 0.11670, 10.13e-3, 2.500, 75.14, 18.3e-3},  // A#1, 17.5
        {2, 1.170, 1.000e-3, {0.80e-3, 0.0156, 0.17}, 0.11660, 10.07e-3, 2.500, 77.53, 18.1e-3},  // B1, 17.5
        {2, 1.138, 1.000e-3, {0.75e-3, 0.0156, 0.10}, 0.11650, 10.00e-3, 2.500, 80.0, 18.0e-3},   // C2, 17.5
        {2, 1.111, 0.975e-3, {0.70e-3, 0.0156, 0.09}, 0.11695, 9.92e-3, 2.500, 81.5, 17.8e-3},    // C#2, 17
        {2, 1.081, 0.975e-3, {0.65e-3, 0.0156, 0.00}, 0.11740, 9.83e-3, 2.500, 83.03, 17.7e-3},   // D2, 17
        {2, 1.052, 0.950e-3, {0.60e-3, 0.0157, 0.00}, 0.11785, 9.75e-3, 2.500, 84.59, 17.5e-3},   // D#2, 16.5
        {2, 1.027, 0.950e-3, {0.55e-3, 0.0158, 0.00}, 0.11830, 9.67e-3, 2.500, 86.18, 17.3e-3},   // E2, 16.5
        {3, 1.472, 1.1430e-3, {}, 0.11858, 9.58e-3, 2.500, 87.79, 17.2e-3},                       // F2, 20
        {3, 1.441, 1.1430e-3, {}, 0.11886, 9.50e-3, 2.500, 89.44, 17.0e-3},                       // F#2, 20
        {3, 1.415, 1.0922e-3, {}, 0.11914, 9.42e-3, 2.500, 91.12, 16.8e-3},                       // G2, 19
        {3, 1.381, 1.0922e-3, {}, 0.11942, 9.33e-3, 2.500, 92.83, 16.7e-3},                       // G#2, 19
        {3, 1.340, 1.0922e-3, {}, 0.11970, 9.25e-3, 2.500, 94.57, 16.5e-3},                       // A2, 19
        {3, 1.308, 1.0922e-3, {}, 0.12027, 9.17e-3, 2.500, 96.35, 16.3e-3},                       // A#2, 19
        {3, 1.275, 1.0922e-3, {}, 0.12083, 9.08e-3, 2.500, 98.16, 16.2e-3},                       // B2, 19
        {3, 1.215, 1.0414e-3, {}, 0.12140, 9.00e-3, 2.500, 100.0, 16.0e-3},                       // C3, 18
        {3, 1.161, 1.0414e-3, {}, 0.12132, 8.92e-3, 2.500, 104.8, 15.8e-3},                       // C#3, 18
        {3, 1.111, 1.0414e-3, {}, 0.12124, 8.83e-3, 2.500, 109.8, 15.7e-3},                       // D3, 18
        {3, 1.060, 1.0414e-3, {}, 0.12117, 8.75e-3, 2.500, 115.0, 15.5e-3},                       // D#3, 18
        {3, 1.001, 1.0414e-3, {}, 0.12109, 8.67e-3, 2.500, 120.5, 15.3e-3},                       // E3, 18
        {3, 0.959, 1.0414e-3, {}, 0.12101, 8.58e-3, 2.513, 126.3, 15.2e-3},                       // F3, 18
        {3, 0.908, 1.0414e-3, {}, 0.12093, 8.50e-3, 2.525, 132.3, 15.0e-3},                       // F#3, 18
        {3, 0.862, 1.0414e-3, {}, 0.12086, 8.42e-3, 2.538, 138.6, 14.8e-3},                       // G3, 18
        {3, 0.817, 0.9906e-3, {}, 0.12078, 8.33e-3, 2.550, 145.2, 14.7e-3},                       // G#3, 17
        {3, 0.776, 0.9906e-3, {}, 0.12070, 8.25e-3, 2.562, 152.2, 14.5e-3},                       // A3, 17
        {3, 0.735, 0.9906e-3, {}, 0.11913, 8.17e-3, 2.575, 159.4, 14.3e-3},                       // A#3, 17
        {3, 0.697, 0.9906e-3, {}, 0.11757, 8.08e-3, 2.587, 167.0, 14.2e-3},                       // B3, 17
        {3, 0.657, 0.9906e-3, {}, 0.11600, 8.00e-3, 2.600, 175.0, 14.0e-3},                       // C4, 17
        {3, 0.622, 0.9906e-3, {}, 0.11450, 7.92e-3, 2.617, 185.4, 13.8e-3},                       // C#4, 17
        {3, 0.589, 0.9906e-3, {}, 0.11300, 7.83e-3, 2.633, 196.4, 13.7e-3},                       // D4, 17
        {3, 0.559, 0.9906e-3, {}, 0.11150, 7.75e-3, 2.650, 208.1, 13.5e-3},                       // D#4, 17
        {3, 0.527, 0.9906e-3, {}, 0.11000, 7.67e-3, 2.667, 220.5, 13.3e-3},                       // E4, 17
        {3, 0.498, 0.9906e-3, {}, 0.10957, 7.58e-3, 2.683, 233.6, 13.2e-3},                       // F4, 17
        {3, 0.473, 0.9906e-3, {}, 0.10913, 7.50e-3, 2.700, 247.5, 13.0e-3},                       // F#4, 17
        {3, 0.448, 0.9906e-3, {}, 0.10870, 7.42e-3, 2.717, 262.2, 12.8e-3},                       // G4, 17
        {3, 0.427, 0.9652e-3, {}, 0.10790, 7.33e-3, 2.733, 277.8, 12.7e-3},                       // G#4, 16.5
        {3, 0.403, 0.9652e-3, {}, 0.10710, 7.25e-3, 2.750, 294.3, 12.5e-3},                       // A4, 16.5
        {3, 0.384, 0.9652e-3, {}, 0.10630, 7.17e-3, 2.767, 311.8, 12.3e-3},                       // A#4, 16.5
        {3, 0.365, 0.9652e-3, {}, 0.10550, 7.08e-3, 2.783, 330.4, 12.2e-3},                       // B4, 16.5
        {3, 0.337, 0.9652e-3, {}, 0.10470, 7.00e-3, 2.800, 350.0, 12.0e-3},                       // C5, 16.5
        {3, 0.322, 0.9398e-3, {}, 0.10390, 6.92e-3, 2.817, 378.7, 11.9e-3},                       // C#5, 16
        {3, 0.311, 0.9398e-3, {}, 0.10310, 6.83e-3, 2.833, 409.7, 11.8e-3},                       // D5, 16
        {3, 0.298, 0.9398e-3, {}, 0.10230, 6.75e-3, 2.850, 443.2, 11.8e-3},                       // D#5, 16
        {3, 0.286, 0.9398e-3, {}, 0.10150, 6.67e-3, 2.867, 479.5, 11.7e-3},                       // E5, 16
        {3, 0.272, 0.9398e-3, {}, 0.10060, 6.58e-3, 2.883, 518.8, 11.6e-3},                       // F5, 16
        {3, 0.256, 0.9398e-3, {}, 0.09970, 6.50e-3, 2.900, 561.2, 11.5e-3},                       // F#5, 16
        {3, 0.242, 0.9144e-3, {}, 0.09880, 6.42e-3, 2.917, 607.2, 11.4e-3},                       // G5, 15.5
        {3, 0.230, 0.9144e-3, {}, 0.09790, 6.33e-3, 2.933, 656.9, 11.3e-3},                       // G#5, 15.5
        {3, 0.219, 0.9144e-3, {}, 0.09700, 6.25e-3, 2.950, 710.7, 11.2e-3},                       // A5, 15.5
        {3, 0.206, 0.9144e-3, {}, 0.09610, 6.17e-3, 2.967, 768.9, 11.2e-3},                       // A#5, 15.5
        {3, 0.197, 0.9144e-3, {}, 0.09520, 6.08e-3, 2.983, 831.9, 11.1e-3},                       // B5, 15.5
        {3, 0.188, 0.9144e-3, {}, 0.09430, 6.00e-3, 3.000, 900.0, 11.0e-3},                       // C6, 15.5
        {3, 0.178, 0.8890e-3, {}, 0.09310, 5.93e-3, 3.017, 1067.0, 10.9e-3},                      // C#6, 15
        {3, 0.168, 0.8890e-3, {}, 0.09190, 5.87e-3, 3.033, 1265.0, 10.8e-3},                      // D6, 15
        {3, 0.159, 0.8890e-3, {}, 0.09070, 5.80e-3, 3.050, 1500.0, 10.8e-3},                      // D#6, 15
        {3, 0.151, 0.8890e-3, {}, 0.08950, 5.73e-3, 3.067, 1778.0, 10.7e-3},                      // E6, 15
        {3, 0.140, 0.8890e-3, {}, 0.08830, 5.67e-3, 3.083, 2109.0, 10.6e-3},                      // F6, 15
        {3, 0.133, 0.8890e-3, {}, 0.08710, 5.60e-3, 3.100, 2500.0, 10.5e-3},                      // F#6, 15
        {3, 0.126, 0.8636e-3, {}, 0.08590, 5.53e-3, 3.117, 2806.0, 10.4e-3},                      // G6, 14.5
        {3, 0.122, 0.8636e-3, {}, 0.08470, 5.47e-3, 3.133, 3150.0, 10.3e-3},                      // G#6, 14.5
        {3, 0.114, 0.8636e-3, {}, 0.08349, 5.40e-3, 3.150, 3536.0, 10.2e-3},                      // A6, 14.5
        {3, 0.108, 0.8636e-3, {}, 0.08228, 5.33e-3, 3.167, 3969.0, 10.2e-3},                      // A#6, 14.5
        {3, 0.101, 0.8382e-3, {}, 0.08106, 5.27e-3, 3.183, 4454.0, 10.1e-3},                      // B6, 14
        {3, 0.094, 0.8382e-3, {}, 0.07985, 5.20e-3, 3.200, 5000.0, 10.0e-3},                      // C7, 14
        {3, 0.089, 0.8382e-3, {}, 0.07864, 5.14e-3, 3.225, 5479.0, 9.9e-3},                       // C#7, 14
        {3, 0.084, 0.8382e-3, {}, 0.07742, 5.08e-3, 3.250, 6005.0, 9.7e-3},                       // D7, 14
        {3, 0.080, 0.8128e-3, {}, 0.07621, 5.03e-3, 3.275, 6580.0, 9.1e-3},                       // D#7, 13.5
        {3, 0.074, 0.8128e-3, {}, 0.07500, 4.97e-3, 3.300, 7211.0, 8.3e-3},                       // E7, 13.5
        {3, 0.071, 0.8128e-3, {}, 0.07337, 4.91e-3, 3.325, 7903.0, 7.8e-3},                       // F7, 13.5
        {3, 0.067, 0.8128e-3, {}, 0.07175, 4.85e-3, 3.350, 8660.0, 7.2e-3},                       // F#7, 13.5
        {3, 0.064, 0.7874e-3, {}, 0.07012, 4.79e-3, 3.375, 9491.0, 6.7e-3},                       // G7, 13
        {3, 0.060, 0.7874e-3, {}, 0.06850, 4.73e-3, 3.400, 10400.0, 6.1e-3},                      // G#7, 13
        {3, 0.057, 0.7874e-3, {}, 0.06688, 4.67e-3, 3.425, 11400.0, 5.7e-3},                      // A7, 13
        {3, 0.054, 0.7874e-3, {}, 0.06525, 4.62e-3, 3.450, 12490.0, 5.2e-3},                      // A#7, 13
        {3, 0.051, 0.7874e-3, {}, 0.06363, 4.56e-3, 3.475, 13690.0, 4.8e-3},                      // B7, 13
        {3, 0.049, 0.7874e-3, {}, 0.06200, 4.50e-3, 3.500, 15000.0, 4.5e-3},                      // C8, 13
    }};

/// The tables, by PianoModel.
const PianoTable& piano_table(PianoModel model) noexcept {
  switch (model) {
    case PianoModel::grand_211:
      break;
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

/// One string of a key, in tune: a row's measures, and what follows from them.
StringPhysics string_of(const PianoTable& table, const KeyRow& row, int midi_note) noexcept {
  StringPhysics string;
  string.length_m = row.length_m;
  string.core_diameter_m = row.wire_m;
  string.youngs_pa = table.steel_pa;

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

/// The key's hammer, as each of its strings meets it.
HammerSpec hammer_of(const PianoTable& table, const KeyRow& row) noexcept {
  HammerSpec hammer;
  hammer.mass_kg = row.hammer_mass_kg;
  hammer.felt_alpha = row.felt_alpha;
  // Its strings lie side by side under one felt, and each presses into a part of its own.
  hammer.felt_force_1mm_n = row.felt_force_1mm_n / row.strings;
  hammer.felt_lambda_s_m = table.felt_loss_s_m;
  hammer.strike_position = row.strike_position;
  hammer.width_m = row.felt_width_m;
  return hammer;
}

}  // namespace

/// A row of the table made into a key: its strings, its hammer, and what a key needs that is played alone.
StringKeySpec default_piano_key(int midi_note, double fs, PianoModel model) noexcept {
  const int note = std::clamp(midi_note, kLowestNote, kLowestNote + kKeys - 1);
  const PianoTable& table = piano_table(model);
  const KeyRow& row = table.key[note - kLowestNote];

  StringKeySpec spec;
  spec.midi_note = note;
  spec.fs = fs;
  spec.unison = row.strings;
  spec.hammer = hammer_of(table, row);

  // Every string of the key the same, detuned by +-1 cent around the centre string.
  const StringPhysics string = string_of(table, row, note);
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
