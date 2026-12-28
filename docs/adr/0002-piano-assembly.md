# ADR-0002: Piano assembly (M3)

- Status: accepted on 2026-12-05 (question 4 answered the same day). Section 11 records the
  answers; where an answer differs from a proposal, section 11 wins. Amended on 2026-12-08 by
  your A6 review (decisions 2, 3 and 5): 6.4, 6.5, 6.6, 6.8 and 6.10, marked there; and on
  2026-12-23 by ADR-0006: 6.5, 6.6 and 6.7, marked there.
- Amended on 2026-12-23 by ADR-0013, ADR-0014, ADR-0016 and ADR-0017: dated notes in 3.4, 3.6, 3.7,
  6.2, 6.5 to 6.8, 6.10, 8.3 (B5, B6) and section 11 (3 and 11). What they describe is not built yet.
- Amended on 2026-12-23 by ADR-0009: 4.1 (a third row per segment, along the string).
- Date: 2026-12-01 (accepted 2026-12-05)
- Scope: the M3 design that ADR-0001 section 10 assigned to this ADR: string sleep, the
  two-axis bridge, high-band loading, top-octave sub-stepping (an amendment to ADR-0001
  section 1) and the benchmark gate; then M3's scope against DESIGN.md, the tests that prove
  each part, and the questions that need you. The contiguous-mode layout (section 2) is
  built and measured.
- Source of truth: docs/DESIGN.md ("Piano assembly", "Performance budget and real-time
  rules", "Plugins", "Testing", "CI") and ADR-0001 as accepted on 2026-12-01.
- Base: branch `milestone/m3` at 701b952 (9f54c5c plus the license commit, which changed no
  code or design text).
- Evidence: every number is measured (where and how is stated), derived in the text, or
  labelled an estimate. It assembles five designs: a specification map, string sleep, the
  two-axis bridge with high-band loading, and two sub-stepping variants. The sleep and bridge
  designs were checked by an adversarial verifier and the two sub-stepping variants judged
  against each other; where a check refuted or corrected something, this ADR uses the
  corrected version and says so. The specification map was not separately verified. Scripts
  and outputs are in `artifacts/m3-design/` (gitignored, so local to the machine that ran
  them), cited by subfolder: `spec-gaps/`, `string-sleep/`, `bridge-hb/`,
  `multirate-A/`, `multirate-B/`, `verify-energy/r2/`, `verify-multirate/`, `adr0002/` and
  `adr0002-final/` (these two re-run the corrected bridge numbers; outputs identical), and
  `review/numbers/` (the reruns of two adversarial reviewers of this ADR's draft, cited where
  their corrections are used).
- Machine: "M2 Pro" is the reference machine of PROGRESS.md, one core, Apple clang, Release.

Nothing here is built. Sections 3-6 change the port contract, the junction contract or the
mode discretization, so they wait for your approval (CLAUDE.md). Section 10 lists what needs
your answer; everything else is a proposal that approval of this ADR accepts.

Notation: ADR-0001's. $T = 1/f_s$ is the host step, a bar is a step mean, $T_s$ a string's
tension, $H$ the number of host rows, $\mathcal M = (I + Y_H Z_H)^{-1}$ as in ADR-0001 3.4.
New symbols are defined where they first appear. "Qn" is question n of section 10.

---

## 1. Context and decisions

### 1.1 What M3 must deliver

DESIGN.md L590: "M3 Piano v0 | 88 keys with unisons, dampers and pedals, 16-segment bridge,
analytic orthotropic board stand-in, case noise, MIDI, BDSM Piano plugin (VST3, AU,
Standalone, generic editor) | T9, T18 and the piano part of T19 pass; tested in Live". Then
the work stops for review.

- The key table (`core/src/assemblies/piano_tables.cpp:54`) gives 234 strings: A0-E1 single (8 keys),
  F1-F#2 pairs (14), G2-C8 triples (66). Each string has two polarizations, so the cluster
  holds 468 Craig-Bampton strings, 18 300 string modes (`spec-gaps/s1_mode_counts.py`),
  88 hammers, 234 contacts and 556 hammer-side ports.
  - Amended 2026-12-23 (your answer to ADR-0006's question 2, by ear): what a string loses by
    itself follows ADR-0006's law (3.1) from what it is made of and how its ends are held: loss
    factors of 1/20,000 for the wire, $3\cdot10^{-4}$ for its bending and $5\cdot10^{-5}$ for a
    winding, and $10^{-8}$ m/N for what holds the ends. Before, $b_1$ ran from 0.30 per second (A0)
    to 1.50 (C8), with $b_2$ = 1e-9 s. C4's first partial takes 52 s to fall by 60 dB with the board
    held still, not 14, and C8's 1.4 s, not 3.2. The numbers of 4 and 5 were computed with the old
    values. The same day, after two recorded pianos were measured: $1.5\cdot10^{-4}$ for the bending,
    $5\cdot10^{-6}$ for a winding and $6\cdot10^{-9}$ m/N for the ends (ADR-0006 3.2).
  - Amended 2026-12-23 (your decision, by ear): the strings of a unison are tuned unevenly. Each
    key has offsets of its own from a fixed table, 1.5 cents from the lowest to the highest string
    on average and 0 in the mean, and each string a stiffness of its own (1.5% rms, estimated from
    the tolerance of music wire). With +1, 0 and −1 cent on every key, as it was, all partials of
    all notes had their dips at the same products of frequency and time since the strike, which
    sounds like a flanger on loud chords. The same day, after two recorded pianos were measured, the
    offsets of F2 to B3 were made 1.1/1.5 as wide and those of C4 to B4 1.4/1.5: 1.39 cents on average.
  - Amended 2026-12-23 (your decision, after our notes were put beside recorded single notes of a
    grand: a Steinway B, University of Iowa Musical Instrument Samples): every key has a strike
    point of its own. It lies at about 1/8.5 of the string in the bass, 1/8.2 at C3, 1/8.6 at C4,
    1/10.6 at C6 and 1/16 at C8, read up to C6 from the partials that are missing in the recorded
    notes, and above from Conklin's published curves. With 1/8 on every key, as it was, partials 8,
    16 and 24 of all 88 notes were missing. The felt is at most 1.5 times as wide as its place is far
    from the string's end, which narrows it from C#7 up (4.8 mm at C8).
  - Amended 2026-12-24 (your decision): the hammers' felts follow one smooth curve for the
    whole hammer, and a key's strings share its force: 50 N at 1 mm of compression at A0, 80 at C2, 100
    at C3, 175 at C4, 350 at C5, 900 at C6, 2,500 at F#6, 5,000 at C7 and 15,000 at C8, straight lines in
    the logarithm between them. They lose 0.8 s/m, not 0.1, and have an exponent of 2.5 at least
    (ADR-0011, Q1, held against a recorded Steinway B and a recorded Yamaha C5). Before, every string got
    the table's whole force, 40 N at A0 to 380 at C8, so that at F1, where a key gets its second string,
    the hammer was twice as hard as its neighbor.
  - Amended 2026-12-23 (your decision: the strings of two real grands, a Steinway B first, then a
    concert grand with a soundboard of its own, ADR-0010): the strings are a Steinway B's, key by key.
    Their numbers, lengths, wires and copper are the maker's (M. Matthias, Steinway Service Manual,
    1990, as plotted in an open paper that `core/src/assemblies/piano_tables.cpp` names). A0-E1 are single (8
    keys), F1-E2 pairs (12) and F2-C8 triples (68): 236 strings, 472 in the cluster, 19 800 string
    modes at the limit of 96 for each, 236 contacts and 560 hammer-side ports. The treble bridge
    begins at F2, not G2, and the dampers' long felts (section 10, question 3) end with the wound
    strings at E2. All strings pull with 172.9 kN; the maker says 173.7.
    Before, they were a small piano's: C3 was 1.02 m long and is 1.215 m now, and its 20th partial
    lies 39 cents above a harmonic one, as on the recorded Steinway B, not 92. The copper of a wound
    string stops 16 to 22 mm before each pin, and each key has its own share of bare core and its own
    stiffening by the copper, both read from the same recording (ADR-0006 4.1): its partials and their
    pull on the bridge are a rod's in three parts. The plain strings keep n f0 sqrt(1 + B n²) until
    milestone 4. A scene
    names its piano (`assembly.model`), so that the concert grand can stand beside this one. The
    numbers of 2 to 7 were computed with the old strings; tests that repeat them keep those
    (`tests/cpp/spruce_fixture.hpp`). DESIGN.md's counts follow: 236 strings, 472 rows with one pair
    to a string, and about 24.5k modes with all partials up to 16 kHz.
- Measured starting point (PROGRESS question 10, `BM_PianoScaleCluster<float>/230/48` on
  `milestone/m3`): 230 synthetic strings × 2 polarizations with a 48-mode cap (13 866 string
  modes, against the table's 18 300), one interior port each and no contacts, all awake:
  35.9 µs per sample, 172% of an M2 Pro core at 48 kHz, against the 70% budget.

### 1.2 Your decisions of 2026-12-01

| # | Question | Decision | Here |
| --- | --- | --- | --- |
| 1 | ADR-0001 | Accepted as written; its section 10 records the answers | — |
| 2 | String sleep (ADR-0001 §8, PROGRESS 2) | §8's proposal, with your addition "leave it open to test them as two separate items (they both own their own sleep)": each string and each host owns its sleep state; the group rule (a host sleeps only with its strings) is the default policy; an independent policy stays available for testing | §3 keeps this and departs from §8's letter twice: absolute rest instead of item 1's frozen constants (Q1), and a bridge gate instead of §8's quiet threshold on a string's $\beta$ port (3.5, Q2(a)) |
| 3 | Piano cost (PROGRESS 10) | The contiguous-mode layout with segmented reductions, benchmarked before the keyboard is built on it (being implemented on branch `m3/layout`). This ADR touches no core code | §2 |
| 4 | Horizontal polarization (PROGRESS 11, ADR-0001 9.5) | A separate horizontal bridge degree of freedom per segment (16 to 32 rows), because "it will render a more accurate picture of reality" | §4 |
| 5 | Board above the modal range (ADR-0001 9.6) | A passive per-segment resistance at the infinite-plate impedance $8\sqrt{D\rho h}$ (about 400 kg/s for 9 mm spruce) whose absorbed power drives the high-band FDN; "keep it flexible for future tweaks" | §5; Q6 (a), (b) and (e) depart from its letter |
| 6 | Top octave at 48 kHz (PROGRESS 12) | "Go with the most accurate picture of reality": keys whose hammer contact is under-resolved at the host rate run internally at a higher rate. It changes ADR-0001 §1's port contract, so this ADR designs it and you approve it before it is built | §6, Q12 |
| 7 | Benchmark gate (PROGRESS 18) | The baseline comes from the M2 Pro and `scripts/ci_local.sh` enforces it (`BDSM_BENCH_STRICT`); GitHub Actions only reports until a stable runner exists | §7 |

ADR-0001 §10 also accepted the contact solver of 5.4 with questions 18-21 and 23 (checked
fallback, 16 joint evaluations, the round-4 joint-Newton rules, counting a lone contact by
the joint residual). Its rules stay as accepted inside a key, but this ADR changes its
structure for chords (a joint Newton per key, B6: Q11) and for sub-stepped keys (passes, 6.5
and 6.10: Q12). Unchanged here: the T4 bound and impulse-step rule of question 22, heavily
damped physical modes as in 2.3 (synthetic elements: Q6(c)) (amended by ADR-0005 Q6: from M6
on, heavily damped physical elements with two real poles take the bilinear design), and the
tooling of question 15.

### 1.3 Decisions recorded after the designs were written

- **License.** AGPL-3.0-or-later (`LICENSE` at the root, commit 701b952; PROGRESS question
  20). JUCE is used under its AGPLv3 option.
- **JUCE 9.0.6** instead of DESIGN.md's JUCE 8. Per your decision: 9.0.6 was released on
  2026-11-19 under the same dual AGPLv3 and commercial licence, and JUCE 8 now gets security
  releases only. Section 8.1 amends DESIGN.md where it names JUCE 8 or the license.
- **Plugin identity** (product and manufacturer names, AU codes, bundle ID; gap B30) uses
  placeholders until you pick it (section 10, unresolved list).
- **Contiguous-mode layout**: built, verified and merged (d423ea6); section 2 gives its
  measured numbers.

### 1.4 What this ADR amends, if approved

| Text | Amendment | Section |
| --- | --- | --- |
| ADR-0001 §1 | New paragraph "Sub-stepped components" | 6.10, Q12 |
| ADR-0001 §8 item 1 | Strings sleep at absolute rest, not with frozen modes; items 2, 3 and 5 follow (no host-block rebuild at a transition, discards $\ge 0$, exact wakes at any sample instead of a look-ahead) | 3.3, Q1 |
| ADR-0001 §8, default quiet threshold | Not used for a string's $\beta$ port; a bridge gate replaces it | 3.5, Q2(a) |
| ADR-0001 §8, hold | Counted at the host tick for sub-stepped banks | 3.8, Q12 |
| ADR-0001 §10, question 6 (decision 5) | Its formula $8\sqrt{D\rho h}$ ("about 400 kg/s"; 464 kg/s on today's stand-in) becomes $R = 4M/n$ from the board's own modal density (377 kg/s); a Kelvin-Voigt element per segment and axis replaces the bare resistance; the FDN is driven by the elements' absorbed power high-passed at $f_N$ | 5.1-5.5, Q6 |
| ADR-0001 3.4, 5.2 | Horizontal on its own row with $w = 1$ (no $\sqrt{\kappa_h}$ weight on the vertical row); $H = 32$; host blocks kept by rank-one updates; detune default 0.0 | 4.3, 4.5, 3.7, Q5 |
| ADR-0001 9.4 | The horizontal hammer fraction becomes signed, with an odd tilt map | 4.3, Q5 |
| ADR-0001 2.3 | Synthetic high-band elements use the bilinear design ($R$, $k_c$, $m_c$ exact, poles frequency-warped) instead of pole matching | 5.4, Q6(c) |
| ADR-0001 5.4 | Solver structure for sub-stepped keys (passes, with a new worst case per host sample); chords keep 5.4's joint Newton over all active contacts (Q11, decided) | 6.5, 6.10, Q12 |
| ADR-0001 §6 | Passes for sub-stepped keys; gate checks after the step; wakes inside apply; sleeping-row reaction terms | 6.5, 3.4-3.6, Q1, Q2(a), Q12 |
| ADR-0001 §7 | Row-owned boundary energy and row dissipation of sleeping strings; `high_band_dissipated` and the elements' gross work; the superposed trajectory's dissipation | 3.6, 5.5, 6.10 |
| DESIGN.md | Plugin section, stack table and licensing risk (JUCE 9.0.6, license; L76, L501-506, L660); T19 and CI benchmark text; mode-count estimate; horizontal factor 0.1; the 16 × 16 segment system (L222); and, by your answers, pole matching for synthetic elements (L71), the FDN drive (L224), the damper law, sostenuto and damping tier (L213, L216, L461), T9, the budgets, the limiter and tension-modulation milestones | 8.1, 8.2, 7.3 |

Not amended here: a sub-stepped key's hammer-return contact with the case would be a second
multirate interface; it is not designed and comes back as its own amendment (Q13).

---

## 2. Contiguous-mode layout (built; merged as d423ea6)

Decision 3 is built and merged on `milestone/m3` (branch `m3/layout`, head 5800b24, merge
d423ea6). It changes no contract: `StringLayout<T>` stores many Craig-Bampton strings'
modes in one struct-of-arrays store, each string a segment padded to a multiple of 8; the
Cluster advances runs of consecutive strings with one port count, with one fused pass per
sample for one- and two-port strings (this step's apply and the next step's free
increment) and two passes for three or four ports; the host elimination runs column by
column. Results equal the per-bank path bit for bit, except that in double a host with 8
or more ports and nonzero host-port efforts rounds the elimination differently from
9f54c5c (1 ulp; float output unchanged), and under flush-to-zero the two paths agree up to
the sign of zero. Both are stated in the code and pinned by tests.

Measured (release, M2 Pro; an independent A/B of 22 interleaved rounds per binary against
9f54c5c, at a load of 3.8-7.3 from other jobs, so absolute times are slightly high and
ratios robust; min / median, % of one core at 48 kHz):

| Benchmark | Before | After |
| --- | --- | --- |
| `BM_PianoScaleCluster<float>/230/48` (230 strings, all awake, 16-port board) | 35.39 / 36.36 µs (169.9% / 174.5%) | 15.43 / 15.88 µs (74.1% / 76.2%) |
| `BM_PianoScaleCluster<float>/230/96` | 36.87 / 38.02 µs | 16.01 / 16.50 µs (76.8% / 79.2%) |
| `BM_PianoScaleTwoAxisProxy<float>/230/48` (32-port board, cost proxy) | — | 16.83 / 17.40 µs (80.8% / 83.5%) |
| `BM_JunctionCluster32Proxy<float>/32/300/48` (32-row solve, cost proxy) | 16 rows: 1.69 / 1.73 µs | 3.51 / 3.58 µs |
| `BM_JunctionPrepare<float>/300` (control rate) | 2.43 / 2.50 µs | 2.49 / 2.56 µs (+2.5% / +2.8%, cause not found) |

The piano-scale scene has no bridge-board junction solve, hammers or dampers, and its
timed loop is the layout's best case (no external effort, so every step reuses the
precomputed sums). The two proxies do not contain each other; a rough sum for a two-axis
piano (17.4 + 3.6 µs, less about 1.4 µs of board work counted twice) is about 19.6 µs, about
94% of a core (estimate), before contacts, dampers, the FDN and sub-stepping. This is the
basis of Q2's budget figures.

What this ADR needs from the layout, to agree before step A1 of section 8.4 (line numbers
at 26835f5):

1. Sleeping strings leave the per-sample runs, and a $\beta$ effort never wakes a string
   (3.4). Today the branch's anticipated mask puts the $\beta$ effort into `has_e`
   (`core/include/bdsm/resonators/string_layout.hpp:309` at 26835f5), so on a moving bridge
   it would wake every string at every step.
2. A wake writes the rest state of 3.3, not $q = v = 0$.
3. Host banks with at least 32 ports (35 if the rim is coupled, Q7) and room to grow, with
   a 64-bit quiet mask (4.6). The branch has `ModalBank::kMaxPorts = 32` and a 32-bit
   override mask (`modal_bank.hpp:51, 810` at 26835f5).
4. In the cluster, active lists that skip contacts that cannot close, ports with no effort
   and a sleeping host's matrix-vector work (3.9).
5. Sub-stepped keys (section 6) kept out of the host-rate runs, or given their own run path:
   the collapsed $A_n^K$ map in double with the node jump while idle, $K$ explicit sub-steps
   in passes, and holds and thresholds at the host tick (3.8).

---

## 3. String sleep

### 3.1 Summary

- Each of the 468 Craig-Bampton strings and each host bank owns its sleep state
  (decision 2). A string's `ModalBank` never uses its own sleep.
- **Proposed sleeping model: absolute rest** (amends ADR-0001 §8 item 1; Q1). A sleeping
  string restarts every step from rest at the current bridge position and velocity. It is
  then exactly the passive element {mass $S$, dashpot $R_s$, spring $K_{bb}$} with the
  **awake** $Z_s$, $G_i$, $Y_{ij}$. So no host block, admittance or contact matrix changes at
  a transition ("plans never change on sleep", DESIGN.md L181, holds literally), every
  discard is $\ge 0$, and a wake is exact at any sample.
- A string sleeps only behind a per-row **bridge gate**: DESIGN.md's $-110$ dBFS rule
  applied to the sleeping model's error. With it, strings sleep when the instrument is near
  silence and not during continuous playing (Q2).
- Policies: group (default) and independent (testing), as decided.
- Verified on the model as written here (`verify-energy/r2/s1`): audits exact under both
  policies, $1.3$-$1.4\cdot10^{-15}$ per step, with wakes inside apply, host sleeps and no
  matrix rebuilt at any transition.

**Amended 2026-12-23** (minor, approved under the owner's permission of that day): the piano
sleeps as a whole, not string by string. When no hammer is in flight and what the whole
instrument still holds would stay below -110 dBFS at the output for 50 ms, everything goes to
rest at once, the rest of its energy is booked as lost, and the output is silent until
the next event. Measured on the 88-key piano, no string could sleep under 3.5's gate while
anything was played, so sleep per string (3.3 to 3.9) would save nothing more. It stays here as
a design that is not built.

**Built 2026-12-28:** a front end that plays live may keep the piano awake after it could have
fallen asleep, for a time or for ever (`Piano::linger_for`). A wake is little work, but on the
live soundboard (ADR-0012, section 8) it falls into the one buffer that also has the first note,
and macOS starts threads that have been idle for seconds on its slow cores. That buffer came late
after most rests, and a smaller load on the threads meanwhile was not enough at 128 samples.
So the plug-in keeps the piano on that board awake while the host's transport runs, and for two
minutes of silence when it stands; one that sleeps when the transport starts wakes at the end of
that buffer, which it has left empty. A render does not ask for it. What the piano goes on
computing is what sleep would have left out, below -110 dBFS.

### 3.2 The absolute frame

Write $\psi = \sum_n c_n\phi_n + r(x)$ with $c_n = M_{qb,n}/m_n$ and $\int\mu\,r\,\phi_n = 0$.
Completing the square in ADR-0001 3.2's $H_s$, with $\sum_n m_nc_n^2 = M_{bb} - S$:

$$
H_s = \underbrace{\tfrac12\sum_n m_n\tilde v_n^2 + \tfrac12\sum_n m_n\Omega_n^2q_n^2}_{E_\text{mod}\,\ge\,0}
+ \underbrace{\tfrac12 S v_b^2 + \tfrac12 K_{bb}u_b^2}_{H_b\,\ge\,0},
\qquad \tilde v_n = v_n + c_nv_b .
$$

$H_b$ is the least energy a string with boundary state $(u_b, v_b)$ can have, reached at
$q = 0$, $\tilde v = 0$: static equilibrium at the current bridge position with the interior
not moving ("rest"). $E_\text{mod}$ is the energy of the motion relative to that rest. The
bank energy that `ModalBank` tests, $E_\text{bank}$, is not a quietness measure on a moving
bridge.

The frozen model's discard (ADR-0001 §8 item 3) is

$$
D_\text{fr} = E_\text{bank} + v_b\sum_n M_{qb,n}v_n = E_\text{mod} - \tfrac12(M_{bb} - S)\,v_b^2 ,
$$

negative whenever $\tfrac12(M_{bb} - S)v_b^2 > E_\text{mod}$. On a bridge driven by a C4
strike it was negative on 0.1-1.6% of ticks, down to $-2.47\,E_\text{mod}$ (C#4, velocity
64) and $-201\,E_\text{mod}$ (A0) (`string-sleep/e2`, corrected by the verifier). Both
identities hold to $6.9\cdot10^{-16}$ and $5.5\cdot10^{-16}$ over 88 keys, damped and
undamped (`verify-energy/r2/s4`).

### 3.3 The sleeping model: absolute rest (Q1)

**Definition.** While asleep, the string starts every step from rest: $q_n = 0$,
$v_n = -c_nv_b$. Within the step it obeys the awake equations of ADR-0001 3.2 exactly. At the
end of the step its modes are reset to rest, and the energy the reset removes is booked as
dissipation.

**Closed form.** With ADR-0001 2.1's velocity coefficient $c_{v,n} = 2(1 - 1/\Delta_n)$ and
3.3's warping slack $\Delta M_w = M_{bb} - Y_{\beta\beta}/T - S$, define

$$
R_s = \frac1T\sum_n\frac{M_{qb,n}^2}{m_n}\,c_{v,n} = \frac{2\,\Delta M_w}{T},\qquad
r_i = \psi_i - \sum_n w_{in}c_n,\qquad
\rho_i = \psi_i - \sum_n w_{in}c_n(1 - c_{v,n}) .
$$

From rest, $P_\text{now} = -(M_{bb} - S)v_b$ and
$P_\text{free} - P_\text{now} = TR_sv_b + \sum_i Y_{\beta i}e_{\text{ext},i}$, so with the
awake constants:

$$
\bar R = Z_s\,\delta + R_0^\text{rest} + \sum_i G_ie_i,\qquad
R_0^\text{rest} = R_sv_b + K_{bb}\big(u_b + \tfrac T2v_b\big) + \sum_i G_ie_{\text{ext},i},
$$

$$
f_i = r_iv_b\ \text{(start)},\qquad
f_i^+ = \rho_iv_b + \sum_j Y_{ij}(e_{\text{ext},j} + e_j) - G_i\delta .
$$

Since $Z_s = S/T + K_{bb}T/4 + R_s/2$, without interior effort the sleeping string **is**
{mass $S$, dashpot $R_s$, spring $K_{bb}$}: $H_b^+ - H_b = T\bar R\bar v_b - TR_s\bar v_b^2$.
With interior efforts the removed energy (modal damping plus the reset),
$D_\text{rest} = T\bar R\bar v_b + T\sum_i(e_{\text{ext},i} + e_i)\bar f_i - (H_b^+ - H_b)$,
is $\ge 0$ and needs boundary and port quantities only.

**Properties.**

- **P1.** $Z_s$, $G_i$, $Y_{ij}$ do not change, so $Z_H$, $\mathcal M$, $\mathcal MY_H$, the
  contact blocks and every junction factor stay as they are. No rebuild at a transition.
- **P2.** At sleep the discard is $E_\text{mod} \ge 0$. At wake the rest state is written,
  $H_s = H_b$ exactly, and the discard is 0.
- **P3.** The first awake step from rest is the sleeping step, so a wake can happen at any
  sample, including inside apply when a solved interior effort arrives: the rest state is
  materialized and the kernel runs. No effort is dropped.
- **P4.** At the hammer point $|r_i|$ and $|\rho_i|$ are $2.4\cdot10^{-4}$ to
  $9\cdot10^{-2}$, against $\psi_i = 0.125$ (`string-sleep/e1c`).

**Values at 48 kHz.** $R_s$ runs from 0.82 kg/s (C8) to 2.31 kg/s (C2);
$R_s/\sqrt{T_s\mu}$ is 0.14-0.57 undamped and 0.51-0.75 with DESIGN.md's damper loss
(`verify-energy/r2/s4`). For C4, 87% of $R_s$ is the warping part (1.057 of 1.214 kg/s),
which scales with $T$, so $R_s$ roughly halves at 96 kHz.

**Checks (double).** Closed form against the awake step from rest, 500 random states each
for C4 and A0: $\bar R$ to $3.3\cdot10^{-11}$, $f^+$ to $8.5\cdot10^{-15}$, removed energy
to $4.2\cdot10^{-14}$ and never negative (`string-sleep/e1b`). Wake continuity: reaction to
$2.4\cdot10^{-13}$, end flow to $1.3\cdot10^{-12}$ relative (`verify-energy/r2/s4`). The
draft's network check against a monolithic solve ran a different element ($G = -\psi$,
$Y = 0$); the verifier's rerun on this model (`s1`) supports the same conclusions, and the
monolithic comparison on this model is test T-S2.

**Accuracy against frozen modes, by register** (`string-sleep/e3`, corrected by the
verifier). Below a string's fundamental an awake string presents $M_{bb}s + K_{bb}/s$, which
frozen reproduces; above it about $\sqrt{T_s\mu}$ with resonances, which rest reproduces
($Ss + K_{bb}/s + R_s$). Change of a row's admittance when all its strings sleep, against
all awake, median per band (more negative is closer to awake):

| Row (keys) | Frozen, 40-200 / 200-1k / 1k-5k Hz | Rest, 40-200 / 200-1k / 1k-5k Hz |
| --- | --- | --- |
| 21-24 | −4 / −0 / −0 dB | −15 / −15 / −14 dB |
| 43-49 | −13 / −4 / −0 dB | −14 / −22 / −21 dB |
| 57-63 | −43 / −6 / −1 dB | −17 / −18 / −21 dB |
| 78-84 | −78 / −33 / −7 dB | −21 / −17 / −21 dB |

Rest is closer in the bass and tenor above 200 Hz; frozen is closer below each string's
fundamental and in the treble (rows 85-108 at 200 Hz-1 kHz: frozen −46 to −75 dB, rest −21
to −24 dB). For a sounding key whose row-mates sleep, the bridge loss of partials 1-8 is
0.27-1.14 times its awake value with frozen and 0.97-1.37 times with rest (A0+3, C4, C6).
Neither model is exact on a moving board, which is why both sleep behind the gate of 3.5.
**Rest is proposed for P1-P3, not for accuracy.**

**Frozen, for comparison.** It switches $Z_s$ to $Z_\text{fr} = M_{bb}/T + K_{bb}T/4$:
1.53 to 67.4 kg/s for C4 (44.0×), 31.14 to 4760.7 kg/s for A0 (152.9×), 1.03 to 3.3 kg/s for
C8 (3.2×) (`string-sleep/e1c`, matching the C++ probe on all 8 anchors). Each transition
then needs a host-block update, a contact or effort on a frozen string is wrong physics (a
hammer striking a rigid lever), its discard can be negative, and its wake step jumps
(−64 to −74 dB relative to the output when forced on a ringing bridge, `string-sleep/e6`).

### 3.4 Items, states and policies

**String.** State AWAKE or ASLEEP, plus $E_{\text{sleep},s}$, the hold (50 ms, DESIGN.md
L180, counted in host control ticks on the absolute sample counter), $\zeta_s$ for its
damper state (3.5) and the rest constants $R_s$, $r_i$, $\rho_i$ (computed in $O(NP)$ at
`prepare()` and at damper ticks).

*Sleep test*, at a control tick; all must hold:

- (a) sleep enabled and not locked;
- (b) $E_{\text{mod},s} < E_{\text{sleep},s}$ at this tick and at each tick of the hold
  (evaluated only once (d) has held over the tick, so it costs nothing while the board
  plays);
- (c) since the hold began, no interior port effort exceeded
  $e_{\text{wake},i} = \sqrt{2E_\text{sleep}/(TY_{0,ii})}$ (ADR-0001 §8, interior ports
  only); no contact of the string can close; its key's hammer is not in flight;
- (d) its row's bridge gate (3.5) held over the hold.

*On sleep:* book $E_\text{mod}$ as dissipation; take the string out of the per-sample runs;
add $w_s^2(S, K_{bb}, R_s, \zeta_s)$ to its row's sleeping sums (3.6); set
$u_b \leftarrow w_sU_h$, the rounding-level difference going into the discard.

*Wake triggers*, at any sample:

- **W1** note-on of its key, at the note-on sample, before the throw;
- **W2** note-on of any key while its own damper is not fully engaged; it wakes every such
  sleeping string, which guarantees T9's held half without relying on the gate and costs
  something only with the pedal down, when everything is awake anyway;
- **W3** gate trip on its row after a step; every sleeping string of the row wakes before
  the next free phase;
- **W4** a nonzero known interior effort: wake in that step's free phase, from rest;
- **W5** a nonzero solved interior effort: wake in that step's apply (P3);
- **W6** an explicit call: `set_sleep(<= 0)`, a lock, or a state change.

A $\beta$ effort never wakes a string; the rest model absorbs it. Damper and pedal moves do
not wake a string directly: at the damper's tick $\zeta_s$, $R_s$, $r_i$, $\rho_i$ and $Z_s$
are recomputed, and a rise of the row's error bound can trip W3 at once.

*On wake:* write $q = 0$, $v_n = -c_nv_b$ with $v_b = w_sf_h$ and $u_b = w_sU_h$; move $H_b$
from the row to the string (3.6); correct the string's contact gaps (3.8); rebuild the awake
runs.

**Host** (a bank with string rows) keeps `ModalBank` sleep (ADR-0001 §8).

- **Group policy (default).** It sleeps at a tick when every string on every row is asleep
  and its own quiet test holds. On sleep it books
  $E_\text{host} + \sum_h(\tfrac12S_hf_h^2 + \tfrac12K_hU_h^2)$ and sets $f_h = U_h = 0$. It
  wakes on any nonzero effort, or in the same sample as one of its strings, from rest,
  bit-identical to an awake bank at rest.
- **Independent policy (testing).** It sleeps by its own test only. On sleep every awake
  string gets the absolute-frame reset ($v_n \leftarrow v_n + c_nv_b$, then
  $v_b = u_b = 0$), whose discard is $H_b \ge 0$. A fixed-interface reset that keeps $v_n$
  also balances, but its discard can be negative ($-1.3\cdot10^{-13}$ J in
  `verify-energy/r2/s1` part D).

`Cluster::set_sleep_policy(group | independent)` is set before `prepare()` and is
cluster-wide; a group is a whole host bank, so the board sleeps only when all 468 strings
sleep. Guarantees: under group, a host never sleeps under an awake string and the whole
group sleeps in silence; under independent, each item sleeps and wakes by its own tests only,
which isolates "host asleep under awake strings" from "strings asleep under an awake host",
with no accuracy guarantee beyond each item's thresholds. Under both: exact audits, discards
$\ge 0$, no plan or matrix change, transitions at absolute sample indices, no allocation.

Verified (`verify-energy/r2/s1`: a 3-port dense host, 6 strings, junctions on the interior
ports of sleeping strings, wakes forced at arbitrary samples): worst per-step balance
$1.4\cdot10^{-15}$ (group) and $1.3\cdot10^{-15}$ (independent: 75 host sleeps with the
absolute-frame reset, 363 W5 wakes, 224 forced wakes); string-sleep discards at least
$+3\cdot10^{-3}$ of the string's energy; host discards at least $+6.3\cdot10^{-7}$ J.

**Amended 2026-12-23 by ADR-0017 (not built yet).** Strings and bridge fall asleep and wake at
the edges of a block of 16 samples; so does the bridge's gate (3.5).

### 3.5 Thresholds and the bridge gate

Let $g_h$ be the output per newton at row $h$ (until the virtual mics of B22 exist: output
gain times $|Y_{hh}|$). With $L_\text{sleep} = -110$ dBFS (DESIGN.md L180),

$$
F_{q,h} = 10^{(L_\text{sleep} - 6)/20}/g_h ,
$$

the $-6$ dB splitting the budget between the two errors below so that their coherent sum
stays at $L_\text{sleep}$.

**Energy threshold.** A free partial $n$ of energy $E$ pushes the bridge with amplitude
$\sqrt{T_s\mu(1 + Bn^2)}\sqrt{2E/m_n}$, so with $N$ the highest kept partial

$$
E_{\text{sleep},s} = \frac{L_s\,F_{q,h}^2}{4\,T_s\,(1 + BN^2)} ,
$$

up to 4.1 dB below the flexible-string value (C3; the stiffness factor is the verifier's
correction). It bounds the RMS bridge force; $N_p$ partials in phase reach $\sqrt{N_p}$
times it, so (b) is necessary but the gate is the binding test.

**Bridge gate.**
$Z_{\text{err},h} = \sum_{s\ \text{asleep on}\ h} w_s^2\zeta_s$ with

$$
\zeta_s = \max_n \frac{K_{bb}(1 + Bn^2)}{\sigma_n}
$$

over all kept partials: the analytic peak of $|Z_\text{awake} - Z_\text{rest}|$ at partial
$n$, tabulated per key, damped and undamped, at `prepare()`. (The draft sampled a 600-point
grid, which missed the peaks by a median of 16.6 dB and up to 32.6 dB;
`verify-energy/r2/s3`.) The gate holds at a step when
$(Z_{\text{err},h} + w_s^2\zeta_s)\max_\text{hold}|f_h| \le F_{q,h}$; W3 trips when
$Z_{\text{err},h}|f_h^+| > F_{q,h}$. One comparison per row per sample.

**Consequence** (`verify-energy/r2/s3`). Resolved $\zeta/\sqrt{T_s\mu}$ is 25-3856 (damped)
and 183-3856 (undamped). A whole row may sleep only when its output is below −140 to
−164 dBFS. While playing, C4 at velocity 64 on the M2 board peaks at 35 mm/s at the bridge
(about −17 dBFS) and is still at 0.22 mm/s RMS 1.0-1.5 s later (about −61 dBFS)
(`string-sleep/e4`), and on the plate stand-in every row moves within 0 to −13 dB of the
driven one (median per band, 50-1500 Hz; `string-sleep/e5`). So under this default **no
string sleeps while anything sounds**; strings sleep once the instrument is near silence
(Q2).

ADR-0001 §8's default threshold must not be used for a string's $\beta$ port: it would let
strings sleep at bridge velocities of 3.5 mm/s (A0), 2.7 mm/s (C4) and 0.27 mm/s (C8) at
$f_1$, mf-ff levels (`string-sleep/e4`, confirmed by the verifier).

**T9 under sleep.** The held C3 is undamped; W2 wakes it at C4's note-on, two samples before
the contact can close. A damped C3 wakes by W3 at the first samples of bridge motion. The
gate is checked after a step, so sleeping damped strings take the first moving step from
rest and the reset drops that step's $E_\text{mod}^+$: the output differs from a sleep-off
run from sample 4 on by at most −184 dBFS, and the held C3's energy at 200 ms by
$7.3\cdot10^{-11}$ relative (`verify-energy/r2/s2`). The draft's "bit-identical" was
refuted; T-S6 is a bound.

### 3.6 Energy ownership and audits

A sleeping string's boundary energy has **one owner, its row**. With both owning it, the
per-step balance was off by $1.8$-$3.6\cdot10^{-5}$ (verifier, `s1` part C).

- `Cluster::energy()` (today the sum over banks, `cluster.hpp:570-583`) skips sleeping
  strings and adds each row's $\tfrac12S_hf_h^2 + \tfrac12K_hU_h^2$. A wake moves $H_b$ from
  the row to the string and a sleep moves it back; neither is a discard.
- Per-row sleeping sums: $S_h = \sum w^2S$, $K_h = \sum w^2K_{bb}$, $R_h = \sum w^2R_s$,
  $Z_{\text{err},h}$, and $U_h$, advanced as $U_h^+ = U_h + \tfrac T2(f_h + f_h^+)$ and
  synced to $x_h$ at `prepare()`. Touched rows recompute their sums from their member lists
  in string order, so no drift accumulates.
- They add $R_hf_h + K_h(U_h + \tfrac T2f_h)$ to row $h$'s free reaction ($Z_s$ is already in
  $Z_H$), and each row books $TR_h\bar f_h^2$ as dissipation per step: $O(H)$ per sample
  whatever the number of sleeping strings.

| Transition | Removed energy |
| --- | --- |
| String sleeps (rest) | $E_\text{mod} \ge 0$ |
| String wakes (rest) | 0 |
| Host sleeps, group policy | $E_\text{host} + \sum_h(\tfrac12S_hf_h^2 + \tfrac12K_hU_h^2) \ge 0$ |
| Host sleeps, independent policy, per awake string | $\tfrac12Sv_b^2 + \tfrac12K_{bb}u_b^2 \ge 0$ |
| String sleeps (frozen, for reference) | $E_\text{mod} - \tfrac12(M_{bb} - S)v_b^2$, may be $< 0$ |

**Parametric work** (verifier, missing case M1). A damper must change only the loss: it acts
through the dashpot port (Q3) or, in the fallback, adds loss at fixed mapped stiffness
$m_n\Omega_n^2$ (8.3, B9). Either way it does no parametric work. Pole matching at fixed
$\omega_d$ would move $m_n\Omega_n^2$ by up to $2.5\cdot10^{-2}$ (A0, partial 3) and
$1.8\cdot10^{-3}$ (C4), which T3 sees at $10^{-9}$. Any change that moves a stored-energy
constant (tension at M4, which also moves $K_h$ of sleeping strings; the high-band element's
$m_c$, $k_c$) books the stored-energy change at its tick as parametric work in $W_k$.

**Amended 2026-12-23 by ADR-0013 (not built yet).** A sleeping string keeps the spring at
the bridge that it had when it fell asleep, and takes that of the new tension when it wakes.

### 3.7 Host-block updates

Under the rest model a transition changes nothing in the host blocks (P1). Damper changes,
the note-on lift (8.3, B5), tension at M4, and frozen sleep if kept, change $Z_s$. They go
through one rank-one service per changed row, with $\Delta Z_h = \sum_s w_s^2\Delta Z_s$
summed in string order:

$$
\mathcal M' = \mathcal M - c\,(\mathcal MY_H)_{:h}\mathcal M_{h:},\qquad
(\mathcal MY_H)' = \mathcal MY_H - c\,(\mathcal MY_H)_{:h}(\mathcal MY_H)_{h:},\qquad
c = \frac{\Delta Z_h}{1 + \Delta Z_h(\mathcal MY_H)_{hh}} .
$$

Measured on the M2 Pro (`string-sleep/e7`, three runs): one update 0.072-0.078 µs at
$H = 16$ and 0.263-0.271 µs at $H = 32$; a full rebuild (the `build_hosts` algorithm)
8.9-9.3 and 57-59 µs; Woodbury on k = 2/4/8 rows at $H = 32$: 1.0/2.3/6.3 µs; drift of
$\mathcal MY_H$ after $10^4$ toggles $\le 1.1\cdot10^{-14}$. The verifier's 1000 random
updates, decreases included, agree with a rebuild to $2.3\cdot10^{-15}$, smallest
denominator 0.495 (`verify-energy/r2/b3`). A full refresh follows topology or table changes,
or every 64 updates. The active contact blocks of ADR-0001 3.5 are then refreshed once.

**Amended 2026-12-23 by ADR-0013, ADR-0014 and ADR-0016 (the last built in M3).** While a plan runs
nothing changes $Z_s$ any more: a damper acts on the modes of its string alone, also at a
note-on, and a retune leaves $Z_s$ as it is. The updates above stay for strings without the
added partial.

### 3.8 Interactions

- **Contact gaps** (verifier, missing case M2). A contact's compression integrates its port
  flows (`cluster.hpp:1971-1985`). A sleeping string's port flow integrates to
  $r_i\Delta u_b$ while its point moves by $\psi_i\Delta u_b$ (each reset moves the
  interior; `verify-energy/r2/s4`: $-1.5\cdot10^{-9}$ m against $9.9\cdot10^{-8}$ m). At
  wake each of the string's contacts is corrected so that its compression again equals the
  hammer's position minus the string point's ($\psi_iu_b$, since $q = 0$). The contact is
  open while the string sleeps (test (c)), so the correction stores no energy.
- **Layout** (section 2): sleeping strings leave the runs; padded slots are untouched. A
  masked sleeping string would still cost about 17 ns per sample (estimate,
  `string-sleep/e8`).
- **Sub-stepped strings** (section 6). The rest constants come from the awake host-step map
  at rest. From rest in the absolute frame the held flow $\hat v$ produces the mean base
  force $\Gamma\hat v$ (6.4), so the sleeping string is {$S$, $R_s^{(K)}$, $K_{bb}$} with
  $R_s^{(K)} = -\Gamma = \frac1T\sum_n m_nc_n^2(1 - [A_n^K]_{vv})$ and the unchanged
  $Z^{(K)}$ (P1 holds); at $K = 1$, $R_s^{(1)} = R_s$. A sleeping sub-stepped key runs no
  sub-steps. Its hold and quiet thresholds use the host $T$ and tick: today
  `modal_bank.hpp:740, 774` use the bank's own $f_s$ and $T$, so a hold would last $K$ times
  too long.
- **Partial sleep** (fewer live modes on damped strings): not in M3. With 8-24 live modes
  the row error stays at −20 to −25 dB (`string-sleep/e3b`).

### 3.9 What sleep buys (estimates)

| Situation | Share of one 48 kHz M2 Pro core |
| --- | --- |
| All strings awake (pedal down, dense) | 88-99%, 32 host rows included at an assumed +1.0 µs (88-104% across 4.5's +0.9-2.0 µs, `review/numbers/budget_check`), from the layout branch's unverified benchmarks (`string-sleep/e8` and the verifier's range); section 2 replaces it |
| Continuous playing, strict gate | at least the same: the gates stay closed; with the pedal up, Q3's dashpot on the damped strings of keys not held adds about 5.5-22% or more (estimate, Q3: the damper port also takes strings out of the layout's fused kernel) |
| Silence, all asleep, no active lists | about 31%: idle contacts, ports and hammer banks still run (`verify-energy/r2/s5`: 12.8 ns per sleeping bank, 5.7 ns per port, 9.2 ns per contact, scaled to 556 ports, 234 contacts, 88 hammers) |
| Silence, all asleep, with active lists | $O(H)$ per sample, about 0 with the board asleep |
| Pedal-up playing with damped strings asleep, 4 or 8 keys sounding plus the 19 undamped (`string-sleep/e8` assumes them asleep; under 3.5's gate a tolerance of X ≈ 20 dB keeps them awake, Q2(b)) | 24% or 27%, plus contacts and ports in use (`string-sleep/e8`) |

Under accuracy-first rules sleep does not deliver the 25% typical-playing budget, and
PROGRESS question 10's "string sleep covers typical playing" does not hold (Q2). Sleep pays
in silence, and only with active lists (section 2, item 4).

---

## 4. Two-axis bridge

### 4.1 Degrees of freedom

Each segment $k$ has two velocity degrees of freedom, both host ports of the board bank:

- vertical, $v_k$: the bridge cap's velocity normal to the board;
- horizontal, $h_k$: the cap's velocity in the board plane along
  $\hat h_k = \hat z\times\hat s_k$, perpendicular to the segment's mean string direction
  $\hat s_k$ (pointing from the agraffe to the bridge).

So $H = 32$ bridge rows (35 with rim rows, Q7). The third direction, along the string in the
board plane, is the down-bearing and longitudinal path of M10 and is not modelled.

**Amended by ADR-0009 (2026-12-23).** From the end of M4 on the third direction is modelled:
each segment gets a third row, the cap's motion along its strings, and $H = 48$ (51 with rim
rows). Its weights are the cap's height over the board's middle times the board's slope along the
string, as 4.2 has it for the sideways motion, until the computed body's table (ADR-0010) gives
them. Every string, struck or not, holds the cap there with its stiffness $EA/L$ (ADR-0009 6).

### 4.2 Segment admittance and the rocking weights

Four mechanisms set the 2×2 admittance of a segment:

1. **Vertical: board bending.** The modal path with weights averaged along the segment's
   bridge line (8.3, B17), plus the high band (section 5).
2. **Horizontal: rocking of the bridge on the board.** The cap sits $\ell_k$ above the
   board's mid-surface, so by Kirchhoff kinematics it moves in-plane by $-\ell_k\nabla w$
   when the board bends. A horizontal force therefore drives the same board modes through
   their slopes:

$$
w_{v_kn} = \frac{1}{|\Gamma_k|}\int_{\Gamma_k}\phi_n\,ds,\qquad
w_{h_kn} = -\frac{s_r\,\ell_k}{|\Gamma_k|}\int_{\Gamma_k}\hat h_k\cdot\nabla\phi_n\,ds ,
$$

   with $\Gamma_k$ the segment's bridge line, $\ell_k$ = bridge height + $h/2$ = 29.5 mm
   (treble) and 54.5 mm (bass), and a global rocking scale $s_r = 1$. The heights (about
   25 and 50 mm) come from secondary technician sources: **placeholders**. The closed forms
   for the stand-in's $\sin\cdot\sin$ modes are in `bridge-hb/standin.py`; at M10 the FEM
   tables supply $\phi$ and $\nabla\phi$. Here $w$ is positive toward the cap, that is toward
   the strings. The stand-in's frame (`board_standin.hpp`: $x$ along the strings, $y$ from A0
   toward C8, $\hat z = \hat x\times\hat y$) measures $w$ along $\hat z$, away from the
   strings, so there the cap sits at $\zeta = -\ell_k$, moves by $+\ell_k\nabla w$, and
   $w_{h_kn}$ takes a plus sign. $\kappa_h$ and $|\rho|$ do not depend on the sign; the sign
   of $\rho$ against the hammer's tilt (4.3) does.
3. **Horizontal: in-plane membrane motion.** For a point force on an infinite plate,
   $\mathrm{Re}\,Y_\text{ip} = \frac{\omega}{8\rho h}(c_L^{-2} + c_S^{-2})$ (Cremer, Heckl
   and Petersson): 1.0%, 2.6% and 10% of the vertical mean $1/Z_\infty$ at 100 Hz, 262 Hz
   and 1 kHz, an upper bound since the bridge spreads the load. Not modelled; a series
   element can add it later.
4. **Pin and cap compliance.** Reactive, so it changes no decay. Not modelled.

The cross term needs no parameter: $Y_H(v_k, h_k) = \sum_n w_{v_kn}w_{h_kn}y_{0,n}$.
$\kappa_h = \mathrm{Re}\,Y_{hh}/\mathrm{Re}\,Y_{vv}$ checks against the infinite plate,
$\kappa_h \approx \ell^2k^2/2 = 0.073$ at C4's fundamental (Cremer-Heckl force and moment
mobilities). On the stand-in, medians over the 16 segments, modal part only
(`bridge-hb/tensor_and_highband`, the draft's geometry):

| Band [Hz] | 50-100 | 100-200 | 200-400 | 400-800 | 800-1400 |
| --- | --- | --- | --- | --- | --- |
| $\kappa_h$ | 0.039 | 0.053 | 0.120 | 0.215 | 0.416 |
| median $\lvert\rho\rvert$, $\rho = \mathrm{Re}\,Y_{vh}/\sqrt{\mathrm{Re}\,Y_{vv}\mathrm{Re}\,Y_{hh}}$ | 0.44 | 0.21 | 0.24 | 0.095 | 0.072 |

Over C2-C5 this matches DESIGN.md's "factor 0.1" (L197); it rises with $f$ as plate rocking
predicts, probably too fast, since the stand-in has no bridge stiffness. At C4 (261.6 Hz)
$|Y_{vh}|/|Y_{vv}| = 0.098$.

### 4.3 Attachment, hammer and detune

- **Attachment.** Each polarization is its own `CBString` on its own row:
  `add_string(s, board, v_k, 1.0)` and `add_string(s, board, h_k, 1.0)`
  (`cluster.hpp:319`). $Z_H$ stays diagonal and `CBString` does not change.
  `horizontal_admittance_factor` is retired for the piano ($w_h = 1$; the level comes from
  $\ell_k$ and $s_r$).
- **Down-bearing and fan angles** enter as $\cos\alpha \ge 0.99966$ (down-bearing 0.5-1.5°,
  technician practice), so $w_v = 1$ (admittance error $\le 7\cdot10^{-4}$); the along-string
  share ($\sin\alpha \le 0.026$) belongs to the M10 direction.
- **Hammer split** (ADR-0001 9.4), magnitude unchanged: the contact row is
  $\{(p_H, 1), (v\text{-port}, -\cos\theta), (h\text{-port}, -\sin\theta)\}$, $\theta$ now
  the hammer's tilt from the board normal in the segment frame. Its sign against the rocking
  matters (lumped tests: $\rho = +0.3$ puts the aftersound at −66 dB, $\rho = -0.3$ at
  −57 dB), so `horizontal_fraction` $h_f$ becomes signed in $[-1, 1]$, default $+0.05$, with
  $\theta = \operatorname{sign}(h_f)\operatorname{atan2}(|h_f|, 1 - |h_f|)$. Today's
  $\operatorname{atan2}(h_f, 1 - h_f)$ (`string_key.hpp:224`, limits at `:139-140`) is not
  odd: $\pm0.05$ gives $+3.01°/-2.73°$ (verifier).
- **`polarization_detune_cents`, new default 0.0** (Q5). It now means the termination
  asymmetry: the horizontal polarization ends at the front bridge pin, the vertical at the
  notch edge, and an offset $\Delta x$ detunes the horizontal by about
  $-1731\,\Delta x/L$ cents (−2.8 cents at C4, −20 at C7 for 1 mm), a source of false beats.
  M2's `StringKey` keeps its shared degree of freedom and 0.3 cent
  (`piano_tables.cpp:94`) as a legacy regression assembly.

### 4.4 Energy paths and the dark mode

Energy passes between the polarizations through $Y_{vh}$ (the rocking, reciprocal), through
the hammer during contact, and through other strings via the board's modes. There is no
shared degree of freedom.

**Why rocking.** The eigen-analysis uses a continuous-time Craig-Bampton model with the
engine's own strings, which reproduces the M2 key (2.300 s and 13.164 s in M2's windows;
13.67 s eigenvalue; `bridge-hb/m2_anchor`). Without the cross term the horizontal modes of
C4's unison are inaudible (−280 to −291 dB in the board's volume velocity, a radiation
proxy): ADR-0001's dark mode in another form. M2's shared degree of freedom is the case
$\rho = 1$ and needs the detune (−258 dB at 0 cent, −50 to −57 dB at 0.3 cent). Rocking is
passive by construction: $Y_H$ is a Gram matrix plus a positive diagonal for any weights
(strings on several ports of a dense host balance to $1.3$-$1.4\cdot10^{-15}$; Cholesky
pivots $\ge 1.002$; `verify-energy/r2/s1, b3`).

**All 88 keys** (`adr0002-final/a1`: the same model, one string per key, both
polarizations, rocking, $R_v = 377$ kg/s, $R_h$ = 904/265 kg/s, landing points moved 0.15 m
inside the rim; in the draft, segment 0 lay off the plate and its A0-C1 numbers were an
artifact, verifier R5):

| Detune | Aftersound/prompt $T_{60}$ | Keys below 1.5 | Aftersound level at its start, vs the prompt | Aftersound overtakes above −40 / −60 dB |
| --- | --- | --- | --- | --- |
| 0.0 cent | 0.67-10.23 (median 2.16) | 18 | −60.1 to +14.6 dB (median −28.7) | 27 / 43 keys |
| 0.3 cent | 0.58-10.24 (median 2.16) | 16 | −58.9 to +10.8 dB (median −28.9) | 26 / 44 keys |

"Overtakes" uses the crossing level $L_x = L_aT_a/(T_a - T_p)$, the level below the prompt's
start at which the aftersound becomes the louder stage. C4: prompt 3.53 s, aftersound
10.27 s, $L_a = -33.5$ dB, $L_x = -51.0$ dB. Every key from E6 (MIDI 88) up crosses below
−60 dB or never.

Reading: the separate degree of freedom removes the exact dark mode on every key, and the
detune no longer matters (0.3 cent moves the counts by one or two keys), hence its default
of 0.0. On this placeholder stand-in (no bridge stiffness, simply supported edges,
placeholder lever arms) an audible two-stage decay appears on about half the keys (43 of 88
cross above −60 dB) and on none from E6 (MIDI 88) up. That is a calibration target for M10's
FEM board, not a reason for a detune (Q5).

**The alternative of Q5: a local horizontal element.** Instead of rocking, each $h_k$ gets a
one-degree-of-freedom element of its own, not coupled to the board modes: a dashpot $R/0.1$
with a mass (placeholder: half the segment's bridge mass, 52 g) and a soft spring (corner at
20 Hz), its axis tilted by an angle $\beta$ out of the board plane, so that it also moves
$v_k$ with weight $\sin\beta$. At $\beta = 0$ the horizontal modes never reach the board's
volume velocity: the dark mode returns. With $\beta$ = 5°, 11° and 20°, C4's aftersound
mode (one string, detune 0) sits at −71.2, −64.7 and −60.1 dB against the prompt in the
volume velocity, where rocking gives −39.8 dB on the same draft geometry
(`bridge-hb/eig_polarization`). On the corrected stand-in rocking gives −33.5 dB (above);
the local element was not rerun there.

### 4.5 The 32-row segment system

**Algebra.** ADR-0001 3.4 verbatim with $H = 32$:

$$
(I + Y_HZ_H)\,\Delta = (f_\text{free} - f)_H + Y_H\big(e_{J,H} - R_{0,H} - \hat Ge_S\big),\qquad
Y_H = W\operatorname{diag}(y_{0,n})W^\mathsf T + \operatorname{diag}(y_{0,E}),
$$

with $Z_H = \operatorname{diag}_h\big(\sum_{s\in h}w_s^2Z_s\big)$; the rocking weights make
$Y_H$ dense.

**Factorization.** Order the host ports [string rows ($Z > 0$) | ports with $Z = 0$ (rim and
junction ports, `cluster.hpp:810-815`)]. Then $I + Y_HZ_H$ is block lower triangular and
only the string block needs a factor:

$$
S_{ss} = I + Z_s^{1/2}Y_{ss}Z_s^{1/2} = LL^\mathsf T,\qquad
\mathcal M_{ss} = Z_s^{-1/2}S_{ss}^{-1}Z_s^{1/2},\qquad
(\mathcal MY_H)_{ss} = Z_s^{-1/2}\big(I - S_{ss}^{-1}\big)Z_s^{-1/2},
$$

computed by triangular solves on $Z_s^{1/2}Y_{ss}$ (the closed form subtracts nearly equal
terms); the $Z = 0$ rows follow by substitution, and $\mathcal MY_H$ stays symmetric.
$S_{ss} \succeq I$, so positive pivots double as a passivity check. The block form matches
LU to $3.3\cdot10^{-16}$ (`verify-energy/r2/b3`). The draft's "$Z_H > 0$ on every port"
fails for rim and junction ports (verifier R3). Within the string block the rows are ordered
$[v_1..v_{16}\,|\,h_1..h_{16}]$: the leading factor is the vertical system's own, and with
zero rocking weights the system splits exactly (224 ns against 216 ns for 16 rows,
`bridge-hb/host_opt_probe`).

**Per sample, unchanged:** $\Delta^0 = \mathcal M(f_\text{free} - f) - \mathcal MY_HR_{0,H}$
and $\Delta = \Delta^0 + \mathcal MY_Hg_e$ (`cluster.hpp:1015-1037, 1859-1867`); the second
product is needed only on samples with contact efforts at strings on the bridge.

**Cost** (M2 Pro, Apple clang 21, -O3, kernel replicas; `bridge-hb/cost_probe`,
`board32_probe`, `host_opt_probe`):

| Part | 16 rows | 32 rows |
| --- | --- | --- |
| Board kernel, 300 modes, every port driven | 0.88-0.92 µs | 1.67-1.68 µs (35 ports: 1.86) |
| 32 high-band elements as dense board modes | — | +0.19-0.21 µs |
| Host loops as `cluster.hpp` writes them | 0.22 µs | 1.20 µs |
| Host loops with 4 accumulators | 0.17 µs | 0.65 µs |
| … on samples without bridge contact efforts | 0.09 µs | 0.32 µs |

The increase is +0.9 to +2.0 µs per sample (estimate; 4.3-9.6% of a 48 kHz core), consistent
with the layout branch's proxy, +1.5 µs (16.9 against 15.4 µs at 99ca351, verifier). At
control rate a full rebuild costs 48-58 µs at $H = 32$ (Cholesky form and `build_hosts`' LU;
7-9% of a 667 µs tick), so changes go through the rank-one service of 3.7.

### 4.6 Engine changes (after the layout lands)

- The board bank needs 32 ports (35 with rim rows, Q7) plus room for later rows:
  `milestone/m3` has `kMaxPorts = 16` (`modal_bank.hpp:45`), `m3/layout` 32 with a 32-bit
  mask. Proposal: 48 with a 64-bit quiet mask.
- The host block at $H$ = 32 or 35 with the block factor, the rank-one service and
  vectorized host matrix-vector loops.
- Nothing in `CBString` or `add_string`.

### 4.7 Known limit: coherence within a segment

Strings on one segment share its velocity (DESIGN.md L221), so two landing points 12-14 cm
apart see the same element and the same modal weights (0 dB transfer, correlation +1), where
the plate puts them 7-14 dB lower and uncorrelated above 1.5 kHz (real-part correlation −0.26
to +0.23; `verify-energy/r2/b6`). Accepted for M3 with DESIGN.md's 16 segments; revisit at
M10.

---

## 5. High-band loading

### 5.1 What the resistance stands for

The board bank holds modes up to $f_N$ = 1.5 kHz (DESIGN.md L223). The mobilities of the
unresolved modes **add** to the bank's (the same force drives every mode and the velocities
sum), so the missing part is a series element. In mean-value form (Skudrzyk), with modal
density $n$ per Hz and $\langle w^2/m\rangle = 1/M$ for board mass $M$:

$$
Y_{>N}(\omega) \approx \frac{n}{2\pi M}\int_{\omega_N}^{\infty}\frac{i\omega\,d\Omega}{\Omega^2 - \omega^2 + i0^+}
= \frac1R\Big[\mathbb 1(\omega > \omega_N) + \frac{i}{\pi}\ln\Big|\frac{\omega_N + \omega}{\omega_N - \omega}\Big|\Big],
\qquad R = \frac{4M}{n} .
$$

Below $\omega_N$, $Y_{>N} \approx i\omega/k_\text{res}$ with $k_\text{res} = \pi^2f_NR$. For an
isotropic plate $n = \tfrac A2\sqrt{\rho h/D}$ and $R = 8\sqrt{D\rho h}$, ADR-0001 §10's
formula. For an orthotropic plate with bending stiffness
$D(\theta) = D_x\cos^4\theta + 2H_c\cos^2\theta\sin^2\theta + D_y\sin^4\theta$ the density is

$$
n = \frac{ab}{\pi}\sqrt{\rho h}\int_0^{\pi/2}D(\theta)^{-1/2}\,d\theta ,
$$

and the closed form $8\sqrt{\rho h}\,(D_xD_y)^{1/4}$ holds only when $H_c = \sqrt{D_xD_y}$
(verifier R1). Values for the 1.9 × 1.3 m stand-in (DESIGN.md's spruce: $E_L$ 11 GPa, $E_R$
0.8 GPa, 430 kg/m³, 9 mm; $G_{LR}$ 0.7 GPa and $\nu_{LR}$ 0.37 are literature-scale values
DESIGN.md does not give; ribs smeared; `adr0002-final/a1`):

| Ribs ($D_y$ ×, $\rho h$ ×) | $R = 4M/n$, general | $8\sqrt{\rho h}(D_xD_y)^{1/4}$ | $8\sqrt{D_L\rho h}$ ("about 400") | $n$ [1/Hz] |
| --- | --- | --- | --- | --- |
| ×1, ×1.0 | 199 kg/s | 211 kg/s | 407 kg/s | 0.1920 |
| ×3, ×1.2 | 276 kg/s | 305 kg/s | 446 kg/s | 0.1664 |
| ×10, ×1.3 (stand-in) | **377 kg/s** | 428 kg/s | 464 kg/s | 0.1318 |
| ×30, ×1.4 | 507 kg/s | 585 kg/s | 481 kg/s | 0.1056 |

Checks: the stand-in has 195 modes between 1.5 and 3 kHz, against 198 from the general $n$
and 174 from the closed form (`verify-energy/r2/b1`); and $k_\text{res} = \pi^2f_NR$ =
$5.58\cdot10^6$ N/m matches the exact residual stiffness at the 16 segment centres (median
$5.57\cdot10^6$, range $4.5$-$6.0\cdot10^6$ N/m; `bridge-hb/tensor_and_highband`).

**Proposal (Q6):** the default $R_{v,k}$ is computed per segment from the board's own
parameters as $4M/n$ with the general density, and stays a per-segment parameter
(decision 5).

### 5.2 Why a series Kelvin-Voigt element

Band means of $\mathrm{Re}\,Y$ at the segment centres, relative to the full modal sum to
24 kHz (3108 modes; `bridge-hb/tensor_and_highband`, computed at 428 kg/s):

| Connection | Inside the modal band | Above it |
| --- | --- | --- |
| Truncated bank alone | — | 0.18 at 1.4-2 kHz, 0 above |
| Dashpot $R$ in parallel | 0.50, and every board mode overdamped 5-53× (`spec-gaps/s2`) | 0.01-0.46 |
| Dashpot $R$ in series | 1.86-1.97 | 0.86-1.05 |
| Spring $k_c$ in parallel with $R$, in series (Kelvin-Voigt) | 1.04-1.14 | 0.43-0.86 |

The Kelvin-Voigt element is the minimal passive network with both limits right, and it does
not touch the board modes.

### 5.3 The element and its parameters

One element per segment and axis $(k, a)$, $a \in \{v, h\}$: a heavily damped one-port mode
of the host with weight 1 at port $a_k$ and 0 elsewhere,

$$
Y_E(\omega) = \frac{1}{R + k_c/(i\omega) + i\omega m_c} .
$$

Each $(k, a)$ may hold a short list of elements, so a frequency-dependent $R$ can be stacked
later (decision 5's "flexible"); the default list has one.

| Parameter | Default | Basis |
| --- | --- | --- |
| $R_{v,k}$ | $4M/n$ from the board: 377 kg/s for the stand-in. **Amended 2026-12-23 (your decision):** three times $4M/n$ on the default board; since 2026-12-24 one and a half times from C3 to B5, see below | 5.1 |
| $k_c$ | $2\pi f_NR$: crossover at $f_N$ | below |
| $m_c$ | $R/\omega_w$, $\omega_w = \tfrac2T\tan(\pi\cdot16\,\text{kHz}\cdot T)$ | keeps the discrete element resistive to 16 kHz |
| $R_{h,k}$ | $R_{v,k}/\kappa_{hb,k}$, $\kappa_{hb} = s_r^2\ell_k^2k_{\hat h}(f_N)^2/2$ | continuity with the rocking modes at $f_N$: $\kappa_{hb}$ = 0.417 (treble), 904 kg/s; 1.424 (bass), 265 kg/s (`adr0002-final/a1`). DESIGN.md's factor 0.1 would give 3770 kg/s |

**Three times the plate's resistance** (amended 2026-12-23, your decision after our notes were
put beside recorded single notes of a grand: a Steinway B, University of Iowa Musical Instrument
Samples). $4M/n$ is what an endless smooth plate offers. A grand's bridge gives way less above $f_N$,
held by its own stiffness and mass and by the ribs, which the stand-in's plate does not have. With
$4M/n$ the board took two to three times too much from our strings up there, and their partials died
away too fast; with three times as much resistance they last about as long as the recorded ones. Medians in dB/s over the partials of loud notes from C3 to
E5 that stand out of the recordings' noise (44, 47 and 8 of them), with the strike points of 1.1:

| | 1.6-3.2 kHz | 3.2-5 kHz | 5-9 kHz |
| --- | --- | --- | --- |
| the recorded grand | 10.4 | 15.5 | 23.8 |
| $4M/n$ | 12.4 | 20.9 | 33.0 |
| three times $4M/n$ | 9.9 | 16.2 | 24.0 |
| the same two with the Steinway B's strings (1.1) | 12.3, 9.7 | 19.3, 14.2 | 30.8, 22.7 |

$k_c$ and $m_c$ scale with $R$, so the crossover stays at $f_N$ and the elements take a third: in the
terms of the next paragraph, on the board of 2026-12-23, 0.28-0.33 of each landing point's own
$\mathrm{Re}\,Y$ above $f_N$, where $4M/n$ gives 0.70-1.00, and 0.91-0.93 from 354 to 1414 Hz, where it
gives 1.01-1.18. The network's level rule (B22) stays as well, so for the same force the elements and
the network have 4.8 dB less. At the microphones a loud note is only 1.3 to 1.7 dB softer above $f_N$
in its first 50 ms, since the modes below $f_N$ still move up there and are heard about as loud as the
network, and 1.6 to 5 dB louder between half a second and a second, since its partials keep their
energy longer (medians of eight keys from C3 to C6). The factor (`HighBandRules::resistance_scale`,
`kStandinHighBandScale`) stands in for what this board leaves out. The full board (ADR-0004) carries
its bridge in its modes and does not take it.

**Half of that from C3 to B5** (amended 2026-12-24, your decision, once a second grand was
measured beside the first: a Yamaha C5, Salamander Grand Piano V3, Alexander Holm, CC BY 3.0). The
strings lost too much by themselves (1.1), and the threefold resistance had made up for it in the middle
of the keyboard, where the table above was taken. With the strings' losses put right the middle rang
too long. So the segments of the keys C3 to B5 take one and a half times $4M/n$
(`HighBandRules::middle_scale`, `kStandinMiddleScale` = 0.5; a segment across an end of the range
$0.5^p$, with $p$ the share of its keys that lie in it), the bass and the keys from C6 up three times as
before. Medians in dB/s over the partials of loud notes, every third key, that stand out of the noise
of both recordings for at least 0.6 s, on the Steinway B's strings:

| | A0-B2: 0.5-1.6 | 1.6-3.2 | 3.2-5 kHz | C3-B5: 1.6-3.2 | 3.2-5 | 5-9 kHz |
| --- | --- | --- | --- | --- | --- | --- |
| Steinway B | 6.1 | 8.5 | 13.3 | 10.5 | 15.5 | 23.8 |
| Yamaha C5 | 5.1 | 7.0 | 8.4 | 12.7 | 15.3 | 26.9 |
| the old losses, three times everywhere | 7.6 | 11.7 | 15.9 | 10.7 | 14.9 | 24.5 |
| the new losses, three times everywhere | 6.0 | 8.2 | 12.1 | 9.7 | 12.8 | 20.1 |
| the new losses, half of it from C3 to B5 | 6.0 | 8.2 | 12.1 | 10.8 | 15.3 | 24.4 |
| the same with the wound strings' bare ends (1.1) | 4.4 | 6.4 | 12.2 | 10.8 | 15.4 | 24.4 |

In the top two octaves only 13 partials last that long, too few to tell the factors apart.

**Crossover.** $f_c = f_N$ rather than the residual rule $\pi f_N/2$ (where
$k_c = k_\text{res}$): line-averaged segment weights lose part of a landing point's own
in-band $\mathrm{Re}\,Y$, and $f_c = f_N$ recovers part of it. Medians over the 88 landing
points of the segment model's $\mathrm{Re}\,Y$ relative to each point's own, 354-1414 Hz:
0.83-0.90 with $f_c = f_N$, 0.52-0.73 without the element, 0.72-0.78 at $\pi f_N/2$, and
1.03-1.21 (overshoot) at $f_N/2$ (`bridge-hb/segment_vs_point`, the draft's geometry and
428 kg/s).

**Discrete band** (verifier R2). With the bilinear design (5.4) the discrete mobility equals
the continuous one at the warped frequency $\tfrac2T\tan(\omega T/2)$, to $10^{-15}$
(`bridge-hb/kv_design_check`). Sized at the physical 16 kHz, as drafted, $m_c$ leaves the
element resistive ($\mathrm{Re}\,Y_E \ge 0.5/R$) only up to 12.5, 13.0 and 15.8 kHz at
44.1, 48 and 96 kHz ($R\,\mathrm{Re}\,Y_E$ at 16 kHz: 0.22, 0.28, 0.49). Sized at the warped
frequency it stays resistive to 16.2, 16.3 and 17.0 kHz (0.53, 0.53, 0.54 at 16 kHz), with
the fast pole at $z \approx -0.37$, $-0.27$, $+0.27$, well damped (`adr0002-final/a2`;
$k_c = 2\pi f_NR$, whose warping at 1.5 kHz is 0.3% at 48 kHz). The lower edge is about
1.4 kHz.

### 5.4 Bilinear design for synthetic elements (Q6)

The target poles are the bilinear images $z_i = (1 + s_iT/2)/(1 - s_iT/2)$ of the roots of
$m_cs^2 + Rs + k_c$, fed into ADR-0001 2.2's formulas (`from_eps_sums`,
`core/src/resonators/mode_design.cpp:12-27`). This realizes $2\Sigma m_c = R$ and $m_c\Omega^2 = k_c$ to
all printed digits, and the poles are frequency-warped. With the $m_c$ of 5.3, sized at the
warped 16 kHz, pole matching (`design_physical_mode`, `mode_design.cpp:54`) would realize
0.497, 0.595 and 0.925 $R$ (0.468, 0.567 and 0.917 $k_c$) at 44.1, 48 and 96 kHz, whatever
$R$ (`review/numbers/kv_warped_polematch`); with the drafted unwarped $m_c$ it realizes 0.780,
0.805 and 0.940 $R$ (`bridge-hb/kv_design_check`, confirmed by the verifier). ADR-0001 2.3
reserves for its own ADR a different design: a mass correction that restores the level at the
cost of moving the error into the mass-controlled band. The bilinear design departs from 2.3
and from DESIGN.md's "per-mode pole matching" (L71), for synthetic, non-modal elements only
(Q6(c)), and, from M6 on, for heavily damped physical elements with two real poles (amended by
ADR-0005 Q6). Board, string and case modes keep pole matching, with ADR-0005's anchors: the
strings' transverse modes the resonance anchor at the dampers' ports and at the bridge
coupling, the board's modes at every port and mic (the dampers; ADR-0004 Q9 and Q10), the
board's port spring the kept modes' static correction; case modes plain until M10's case table
names their roles.

### 5.5 Absorbed power, FDN drive, passivity

The element's update is ADR-0001 2.1's trapezoidal step with the port effort $e_g$; its exact
discrete balance (2.3) is

$$
H_E^+ - H_E = T\,e_g\bar v_E - T R\,\bar v_E^2,\qquad H_E = \tfrac12m_cv_E^2 + \tfrac12k_cq_E^2 .
$$

- **Absorbed energy** per step: $D_E = TR\bar v_E^2 \ge 0$, in double. With
  $u_E = \sqrt R\,\bar v_E$ the audit books $D_E := Tu_E^2$, so the audit and the FDN see
  the same number to the bit.
- **Passivity:** $m_c > 0$, $R \ge 0$, $k_c \ge 0$ give $H_E \ge 0$, $D_E \ge 0$; $Y_H$ stays
  PSD.
- **In-band absorption** (verifier, missing case M1). Below $f_c$,
  $\mathrm{Re}\,Y_E \approx (f/f_c)^2/R$, while the mean-value residual has no real part
  there. The element takes 1.7% (vertical) and 14.5% (horizontal) of C4's fundamental bridge
  loss and 38% / 47% at C6; over the keys with $f_1 < f_N$ the median is 4.3% / 20.8% and
  the maximum 56% / 77% (`verify-energy/r2/b2`, at 428 kg/s and $m_c$ unwarped; somewhat
  more at 377 kg/s, estimate). **Proposal (Q6):** the FDN is driven by $u_E$ high-passed at
  $f_N$, outside the cluster; the cluster still books the whole $D_E$, and the in-band part
  leaves as heat. Otherwise in-band string energy would ring on at the high band's decay.
  The in-band absorption itself stays (on the vertical axis it partly restores the landing
  point's in-band $\mathrm{Re}\,Y$, 5.3); its share per key is a reported diagnostic.
- **One-way FDN.** The FDN does not feed back into the bridge: the resistance already is the
  diffuse field's reaction at the bridge (diffuse-field approximation).
- **Audit terms.** The host energy includes the elements;
  $D_B = D_\text{board} + D_\text{hb}$ with $D_\text{hb} = T\sum_{k,a}u_{k,a}^2$, reported as
  `high_band_dissipated`; the gross work adds
  $T|e_g|\max(|v_E|, |v_{E,\text{free}}|, |v_E^+|)$ per element; the host's sleep discard
  includes its elements; `sync_boundaries` uses port displacements that include $q_E$.
  Changing $(m_c, k_c)$ at control rate books the stored-energy change as parametric work.

### 5.6 Effect on treble decay (estimates)

One string, weak-coupling estimate
$\sigma_n = b_1 + b_2\omega_n^2 + (T_s/L)(1 + Bn^2)\,\mathrm{Re}\,Y(f_n)$ with
$\mathrm{Re}\,Y$ averaged over ±1/6 octave; $R_v$ = 377 and $R_h$ = 904 kg/s; landing points
on the plate (`adr0002-final/a2`). $T_{60}$ in seconds; "landing point" uses the string's own
point admittance as the reference:

| Partial | String only | V: landing point | V: no high band | V: with element | H: rocking only | H: element, continuity | H: element, factor 0.1 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| C6 n1, 1047 Hz | 7.32 | 0.61 | 1.17 | 0.75 | 2.62 | 1.71 | 2.33 |
| C6 n2, 2105 Hz | 6.43 | 0.58 | 6.22 | 0.83 | 6.35 | 1.68 | 3.81 |
| F#6 n1, 1480 Hz | 6.08 | 0.42 | 1.27 | 0.56 | 2.21 | 1.15 | 1.81 |
| F#6 n2, 2990 Hz | 4.92 | 0.40 | 4.85 | 0.52 | 4.90 | 1.08 | 2.66 |
| C7 n1, 2093 Hz | 5.03 | 0.43 | 4.73 | 0.49 | 4.95 | 1.03 | 2.58 |
| C7 n2, 4261 Hz | 3.60 | 0.30 | 3.58 | 0.35 | 3.60 | 0.74 | 1.87 |
| F#7 n1, 2960 Hz | 4.07 | 0.41 | 3.99 | 0.28 | 4.05 | 0.61 | 1.73 |
| F#7 n2, 6054 Hz | 2.47 | 0.27 | 2.46 | 0.24 | 2.47 | 0.51 | 1.28 |
| C8 n1, 4186 Hz | 3.15 | 0.17 | 3.12 | 0.18 | 3.14 | 0.39 | 1.18 |
| C8 n2, 8609 Hz | 1.56 | 0.15 | 1.56 | 0.18 | 1.56 | 0.37 | 0.88 |

Without the element, vertical partials above $f_N$ ring 9.1-18.4 times longer than with the
landing point's admittance (ADR-0001 9.6's concern, quantified); with it, 0.68-1.43 times.
The element shortens F#7's two partials below the reference (0.68 and 0.89 times).

### 5.7 Storage, cost and the FDN

- Each element is a one-port mode of the host: $Y_H(g, g) \mathrel{+}= y_{0,E}$ and nothing
  else changes. In the dense board kernel it costs +0.19-0.21 µs per sample (measured,
  `bridge-hb/board32_probe`); as a sparse one-port list in the new layout about 0.05 µs
  (estimate). Proposal: the sparse list.
- FDN (8.3, B21): total delay $n f_s$, 6326 samples at 48 kHz for the stand-in (9216 for the
  bare plate); loss filters for $T_{60}(f) = 2.2/(\eta f)$, i.e. 73, 28 and 11 ms at 1.5, 4
  and 10 kHz with $\eta = 0.02$; 16 lines per axis with Hadamard feedback; the 32 drives
  injected isometrically, one line per element. About 200 flops per sample (estimate).

---

## 6. Top-octave sub-stepping

### 6.1 Problem

PROGRESS "Contact aliasing", reproduced exactly by both designs (`multirate-A/t1`,
`multirate-B/experiment`): C7 (MIDI 96), velocity 127, one string, 48 kHz against 96 kHz
decimated: +2.29 dB at 2-4 kHz, +8.20 dB at 8-12 kHz, −5.49 dB at 12-16 kHz; contact 1.083 ms
(52 samples) against 1.094 ms. The 96 kHz render is itself up to 1.70 dB off a 384 kHz
render. Over the keyboard (table unison, velocity 127, octave bands within 40 dB of the
loudest, against a 4× render), 18 keys (F#6-C8) differ by more than 2 dB at 48 kHz, 23 by
more than 1 dB and 36 by more than 0.5 dB; at 44.1 kHz, 19, 26 and 40 (`spec-gaps/s5`). With
the table unison, ff contacts at 48 kHz last 52 (C6), 43 (F6), 34 (C7) and 23 (C8) samples
(`spec-gaps/s4`).

### 6.2 The scheme: held step-mean flow with an impulsive node jump

**Partition.** A sub-stepped key advances in $K \ge 2$ equal sub-steps $\tau = T/K$ per host
step: its hammer bank, the fixed-interface banks of all its strings (every unison, both
polarizations), its contacts and its dampers. Its modes are designed by ADR-0001 2.2 at
$Kf_s$; its mode set is the host rate's (the 16 kHz limit binds at every
$f_s \ge 35.6$ kHz). Everything else runs at $T$, including each string's boundary state
$(u_b, v_b)$, so ADR-0001 3.4's $v_b = wf_h$ and $u_b = wx_h$ hold at every host node. No new
state is created, so no parasitic interface mode can appear.

**Amended 2026-12-23 by ADR-0016 (built in M3).** Each string gets one more partial, which
dies within 2 ms and has a weight of its own at every point that is touched, and the lever
$\psi$ may differ from sub-step to sub-step, with the same mean. Together they keep a touch
inside its string for the host step in which it acts.

**Coordinates.** $c_n = M_{qb,n}/m_n$, $S = M_{bb} - \sum_n m_nc_n^2$,
$\kappa_i = \psi_i - \sum_n c_nw_{in}$, $k_n = m_n\Omega_n^2$ and $d_n = 2\Sigma_nm_n$ at the
sub-rate, $F_B = \sum_n c_n(k_n\bar q_n + d_n\bar v_n)$ per sub-step, and
$\langle x\rangle = \frac1K\sum_j x^{(j)}$ the host-step mean of sub-step means.

- **Fast side** (the key, at $\tau$). Within a host step the modes see the held boundary
  velocity $\hat v = v_b + \delta/2 = w\bar f_h$, the current host step's mean flow, so there
  is no unit delay. At each host node they take the impulse
  $v_n \leftarrow v_n - c_n(\hat v - \hat v_\text{prev})$, which keeps $v_n + c_n\hat v$
  continuous; then $K$ ordinary ADR-0001 2.1 updates with interior efforts only (no
  $\beta$ effort) and interior port flows $f_i = \sum_n w_{in}v_n + \psi_i\hat v$.
- **Slow side** (the boundary, at $T$, slaved to the host as in 3.4):

$$
\bar R = \frac{S\,\delta}{T} + K_{bb}\Big(u_b + \tfrac T2v_b + \tfrac T4\delta\Big) - \langle F_B\rangle - \sum_i\kappa_i\langle e_i\rangle .
$$

- **Energy at host nodes:**
  $H_s = \sum_n\big(\tfrac12m_n(v_n + c_n\hat v)^2 + \tfrac12k_nq_n^2\big) + \tfrac12Sv_b^2 + \tfrac12K_{bb}u_b^2$;
  the node jump leaves it unchanged.

**The two designs are one scheme** (`verify-multirate/v1`). Variant A kicks the modes by
$-\tfrac\delta2M_{qb,n}/m_n$ at both ends of the step in ADR-0001's relative coordinates; its
kick-out followed by the next kick-in is the node jump above with $\hat v = \bar v_b$, and its
reaction and energy coincide with this slow equation. Run to convergence with their own
codes, the two agree to $5.7\cdot10^{-13}$ in output and $1.8\cdot10^{-14}$ in energy. What
matters is that the jump is an impulse: spread over a sub-step through the $\beta$ port it
leaves a sign-indefinite residual (`multirate-B`, X.6, analysis). This ADR specifies the
fast/slow form, whose energy splits and whose balance is one line.

**$K = 1$ is ADR-0001's step** in other variables: outputs equal to $1.2\cdot10^{-13}$
(variant A's code) and $7.6\cdot10^{-15}$ (variant B's) relative.

### 6.3 Power balance

With $\hat v$ fixed, ADR-0001 2.1 gives
$m_n\Delta v_n = \tau(-k_n\bar q_n - d_n\bar v_n + \sum_iw_{in}\bar e_i)$ and
$\Delta q_n = \tau\bar v_n$ per sub-step, hence

$$
\Delta\sum_n\big(\tfrac12m_n(v_n + c_n\hat v)^2 + \tfrac12k_nq_n^2\big)
= \tau\Big[\sum_ie_i\bar f_i - D^{(j)} - \hat v\Big(F_B^{(j)} + \sum_i\kappa_ie_i\Big)\Big].
$$

Multiplying the slow equation by $T\bar v_b$ and summing the $K$ sub-steps:

$$
H_s^+ - H_s = W_c - D + T\bar R\,\bar v_b + T(\bar v_b - \hat v)\Big(\langle F_B\rangle + \sum_i\kappa_i\langle e_i\rangle\Big),
$$

with $W_c$ the contact work and $D$ the modal dissipation. It is exact if and only if
$\hat v = \bar v_b$; the host's $-Tw\bar R\bar f_h$ then cancels $T\bar R\bar v_b$, the
lossless attachment of 3.4.

### 6.4 Hybrid relation

With the contact forces frozen the key is affine in $\hat v$:
$\langle F_B\rangle = F_B^\circ + \Gamma(\hat v - \hat v^\circ)$, where $\Gamma$, the mean base
force per unit change of $\hat v$, is a control-rate constant from a $K$-sub-step unit
response:

$$
\Gamma = -\frac1T\sum_n m_nc_n^2\big(1 - [A_n^K]_{vv}\big),
$$

$A_n$ being mode $n$'s 2×2 homogeneous update at $\tau$ (state $[q_n; v_n]$). With an interior
dashpot $d$ engaged (a damper, 6.8; amended on 2026-12-08 by your A6 review, decision 2),
$\Gamma$ ($x_r = -T\Gamma$) is the coupled $K$-step response of the string to a unit change of
$\hat v$: the jump and the dashpot's $K$ efforts, which depend on $\hat v$ through $2\psi_d\hat v$
in each sub-step's $s$ (6.6): $x_r = X' - TE'$, $X' = \sum_n m_nc_n(c_n + r_{K,v,n})$,
$E' = \psi_d\langle\partial e_d/\partial\hat v\rangle$, with $r_{K,v,n}$ mode $n$'s velocity after
the $K$ coupled sub-steps per unit change of $\hat v$. The per-mode formula above is the case
without a dashpot ($r_{K,v,n} = -c_n[A_n^K]_{vv}$, $E' = 0$). Then

$$
Z^{(K)} = \frac ST + \frac{K_{bb}T}{4} - \frac\Gamma2 \;\ge\; \frac ST > 0,\qquad
R_0^{(K)} = K_{bb}\big(u_b + \tfrac T2v_b\big) - F_B^\circ - \Gamma(v_b - \hat v^\circ) - \sum_i\kappa_i\langle e_i\rangle ,
$$

the bound because $|[A_n^K]_{vv}| \le 1$ (from $(0, v)$ the mapped energy cannot grow). At
$K = 1$, $\tfrac12(1 - [A_n]_{vv}) = 1 - 1/\Delta_n$, so $Z^{(1)} = Z_s$ and
$R_0^{(1)} = R_0$ of ADR-0001 3.3. Both enter $Z_H$ and $R_{0,H}$ unchanged in form, and the
32-row elimination of 4.5 is unchanged. Without contact,
$\bar R - Z^{(K)}\delta - R_0^{(K)} \le 1.1\cdot10^{-14}$ N against $|\bar R|$ up to 16 N
(`multirate-A/t4`, rerun in `verify-multirate`). C7 at 48 kHz: $Z^{(1)}$ = 1.0013 kg/s,
$Z^{(4)}$ = 1.0012 kg/s, $\Gamma = -0.8313$ kg/s, $\kappa$ = +0.0270 (`multirate-B/constants`).

### 6.5 Contacts and the pass solve

**Amended 2026-12-23 by ADR-0016 (built in M3).** With the levers of that ADR the contacts
of hammers and dampers do not depend on $\hat v$: one pass solves them, before the host. The
scheme below stays for touches close to the bridge.

With a live or closable contact the key is not affine in $\hat v$: the held lever changes
the contact kinematics. Per host step:

1. **Predict** $\hat v^\circ$: the exact linear part plus the extrapolated contact remainder
   $\hat\rho = 2\rho_{n-1} - \rho_{n-2}$ (variant A's predictor).
2. **Pass:** run the $K$ sub-steps at $\hat v^\circ$, solving each sub-step's contacts by
   ADR-0001 5.4 at step $\tau$ with the key's own Schur complement
   $B_\tau = C\,\mathcal Y_\mathcal K(\tau)\,C^\mathsf T$ (hammer and string driving-point
   admittances only; the bridge enters through $\psi_i\hat v$ and the jump). The scalar
   solve with its retries, the joint Newton with 16 evaluations and the checked fallback are
   unchanged.
3. **Host solve** with those contact forces frozen, giving $\hat v^*$; host-rate contacts
   are re-solved inside this loop.
4. **Superpose** the key's state onto $\hat v^*$: per mode a precomputed $K$-step response
   (2 multiply-adds), plus $K$ compression offsets per contact.
5. **Accept** if every contact meets 5.4's joint tolerance ($10^{-9}$ plus the rounding
   term) at the superposed motion in every sub-step. Otherwise the next pass starts from
   $\hat v^*$ with warm starts, up to $P_\text{max} = 4$ passes. In double, stricter (amended
   on 2026-12-08 by your A6 review, decision 3): while another pass can follow, a pass is
   accepted only when every contact meets $10^{-12}$ of its force plus the rounding term, so
   that a rerun from $\hat v^*$ polishes the forces as 5.4's last Newton step does; the last
   pass is judged by 5.4's $10^{-9}$, whose miss is item 6's Newton failure. At the letter
   ($10^{-9}$ on every pass) $K = 1$ matched ADR-0001's step only to $2.6\cdot10^{-10}$ (9.4
   asks $10^{-12}$) and the balance reached $1.9\cdot10^{-9}$; so built, $2\cdot10^{-13}$ and
   $6.3\cdot10^{-14}$, for about 10% more passes on single keys and 22-36% in chords and
   fast-thrown clusters. The optional float build judges every pass by 5.4's tolerance.
6. A step that still misses, or whose inner solve fell back, **counts as a Newton
   failure**. It is committed once $\hat v$ has converged to $10^{-12}$ relative (so a
   fallback's passivity check holds at the committed motion; superposition would otherwise
   shift it, about $10^{-8}$ of the scale after one pass, estimate), or after $P_\text{max}$
   passes, and its contacts' actual work $F\Delta d - \Delta V$ is checked and reported as
   in 5.4.

**Why this commit** (variant B's, over variant A's). The superposed state is
energy-consistent to rounding whether or not the loop converges: superposition matches a
frozen-force rerun to $2\cdot10^{-16}$ in state, and the committed step's energy
consistency (stored-energy change against modal dissipation and contact work) holds to
$1.2\cdot10^{-15}$ of the scale on every step (`verify-multirate/v8`). A failure is therefore a 5.4-type law residual whose passivity can
be checked. Variant A commits the pass's own $\bar R$, which leaves an unsigned defect
(accepted up to $10^{-12}$ of the scale) and no passive fallback. Cost: $K$ extra law
evaluations per contact per pass for the check, about +10% (estimate). With variant A's
predictor one pass sufficed on 6 of 53 one-string contact steps; with variant B's, on 1 of
547.

**Measured** (`verify-multirate/v4, v4b, v5`; 48 kHz host). 48 stress configurations: onset
at four sub-step phases, throws of 0.05-100 m/s, $\lambda$ = 0.1 and 1 s/m, restrikes in
contact and bursts, chords and 6-key clusters on one degree of freedom, host-rate and
sub-stepped keys in contact on one segment, a coupled 4-row and a 32-row two-axis host, light
hosts, sleep and wake, emulated inner-solve failure. No failed step, contact work never
negative, at most 3 passes, per-step balance $\le 1.9\cdot10^{-11}$. In variant B's own runs,
two passes met the joint tolerance on all 547 contact steps (worst $3.6\cdot10^{-10}$,
`multirate-B/pss2`).

**Amended by ADR-0006 (2026-12-23).** From M4 on, the sub-steps of a loud string carry the force
of its stretching, and then no superposition gives the state at the solved $\hat v^*$: the key's
sub-steps are run again at it, two runs being the least, and the last run is the step (ADR-0006
2.7). A string too soft for that force (ADR-0006 2.8) steps as written here.

### 6.6 Idle path

**Amended 2026-12-23 by ADR-0016 (built in M3).** An engaged dashpot then changes the map
of its own string only. $Z^{(K)}$, and with it what the bridge feels of the string, stays
that of the string without its damper.

Without a live or closable contact the $K$ sub-steps of a mode are exactly $A_n^K$ applied to
$(q_n, v_n)$, and $\langle F_B\rangle$ is an exact linear functional of the state. Per mode
and host step that is about 7 multiply-adds (2 for $F_B^\circ$, 1 for the jump, 4 for the
2×2 map), against about 11 for a host-rate string with hammer and $\beta$ ports (op-count
estimate), so idle sub-stepped keys cost no more than host-rate ones.

- Store $A_n^K$ computed in double: in float32 the $\sigma$ error is $\le 0.04\%$ on C7's
  partials and 0.28% on a 100 Hz mode with a 30 s $T_{60}$ (`verify-multirate/v7`). The
  shortcut $A_\tau^K = DA_TD^{-1}$ is rejected: with damping its diagonal entries differ by
  up to $2.7\cdot10^{-4}$ (C7's 15 kHz partial, $K = 4$) and its $Z^{(K)}$ would not match.
- $A_n^K$, the jump response, the $F_B$ functional, $\Gamma$ and the compression offsets are
  recomputed at control rate on tension or damper changes, with the host-block update of 3.7.
- A **conservative "can close within the step" predicate** decides when explicit sub-steps
  run. A closure it missed would store $V(d)$ with no audit record, so it errs towards
  explicit sub-steps; its exact form is fixed at implementation and tested by T3 with throws
  at every onset phase.
- **An engaged dashpot** (a damper on interior port $d$ with coefficient $c$, 6.8; amended on
  2026-12-08 by your A6 review, decision 2) couples the modes, and the idle path is the
  collapsed coupled map: $A_n^K$ plus a rank-$K$ correction through the dashpot's $K$ efforts.
  With $x$ the modes' state after the jump, the one-sub-step map $A_n$,
  $a_n = w_{dn}\big([A_n]_{vq}, 1 + [A_n]_{vv}\big)$, $\beta_n = w_{dn}y_{0,n}(\tau/2, 1)$
  (ADR-0001 2.2's $y_0$ of mode $n$ at $\tau$), $g = (c/2)/(1 + cY_{dd}/2)$ at $\tau$,
  $\Phi_j = (A^\mathsf T)^ja$, $U_j = A^{K-1-j}\beta$ and $\ell_m = a\cdot A^m\beta$, the $K$
  sub-steps are $x_K = A^Kx + \sum_jU_je_j$ with $e_j = -g\,s_j$,
  $s_j = 2\psi_d\hat v + p_j + \sum_{i<j}\ell_{j-1-i}e_i$ and $p_j = \Phi_j\cdot x$. The
  $c$-independent vectors are formed at prepare, the rest at $O(K^2)$ per change of $c$ with
  the host-row update, and the active path's coupled tables ($O(NK)$) at its first run after
  it. The "can close" predicate adds $\sum_t|\text{coeff}_t|W_t\sqrt{Tc/2}\,|\psi_d\hat v|$:
  an engaged dashpot feeds the modes at most $Tc(\psi_d\hat v)^2/4$ per host step.

**Amended by ADR-0006 (2026-12-23).** With the force of stretching, energy passes between a
string's modes and between its two directions, so the "can close" predicate takes the energy of
the whole string, both directions and the stretch together. The ringing string of a sub-stepped
key holds the force over the host step, with weights of its own (ADR-0006 2.7 and 2.9).

**Amended 2026-12-23 by ADR-0017 (not built yet).** Blocks of 16 samples take the place of
this path. For a string that nothing touches, its small steps are one map per sample, whatever
their number, and sixteen samples go at once. The felt of a resting damper is solved within
its string by short sums, or, as the last step, folded into the string's own partials
(ADR-0017, 3.3 and 3.4).

### 6.7 Selection rule

Offline, per key and supported host rate (44.1, 48, 88.2 and 96 kHz), a table of $e(K)$: the
worst octave band (bands within 40 dB of the loudest, 250 Hz-16 kHz) of a velocity-127
strike at $K$ against $K = 16$ at the same host rate, which isolates the contact error from
the board's. Then $K = \min\{K \le K_\text{max} : e(K) \le e_\text{tol}\}$, integer, fixed
per plan (changing $K$ changes the mapped energies), re-selected in `prepareToPlay` when the
rate changes, and regenerated whenever the hammer, felt, string or board tables change.

**Amended 2026-12-23 by ADR-0013 (not built yet).** The tolerance holds within 300 cents of
the plan's tension, from a table that is measured over two and a half octaves of tension.
$K$ stays fixed per plan.

Measured (`verify-multirate/v6, v6b`, table unison, ff):

- The error falls about as $1/K^2$: B7 at 48 kHz is 1.19, 0.73, 0.48 and 0.23 dB at
  $K$ = 4, 5, 6, 8.
- It is not monotonic across keys (A7 at $K = 1$: 14.2 dB; C8: 5.6 dB; A5 needs $K = 2$ while
  A#5 and C#6-D#6 do not), so every key needs its own entry.
- $e_\text{tol}$ = 1 dB needs $K$ up to 5 at 44.1 and 48 kHz; 0.5 dB needs 6 at 48 kHz and
  about 7 at 44.1 kHz (estimate).
- At 48 kHz and 1 dB this sub-steps 24 keys: $K = 2$ for A5, B5, C6, E6-G#6, A#6, B6;
  $K = 3$ for A6 and C7-G7; $K = 4$ for G#7, A#7, C8; $K = 5$ for A7 and B7 (1.04 and 1.19 dB
  at $K = 4$). Integer $K$ costs less than powers of two ($\sum K$ = 67 over these keys at
  $K \le 4$, against 82 over 27 keys for $K \in \{1, 2, 4\}$).
- Both designs' own rules missed their tolerance at the top: variant A measured against an
  unconverged $K = 4$ reference (understating by up to 2×), and variant B's anchors skipped
  A7 and B7. Both are rejected for this one.

Proposal (Q8): $e_\text{tol}$ = 1 dB, $K_\text{max}$ = 8. At 1 dB, C4 at 48 kHz (0.78 dB at
$K = 1$) counts as resolved, as PROGRESS calls it.

**Amended by ADR-0006 (2026-12-23).** The rule stands; its table is made anew with M4's strings
and with the corrected weights at the hammer's port. At 48 kHz and 1 dB, read in the force on
the bridge, it then sub-steps 32 keys, $\sum K$ = 71; read in the same way, M3's strings ask for
37 keys and 92 (ADR-0006 7).

### 6.8 Interactions

- **Sleep** (3.8): rest constants $R_s^{(K)} = -\Gamma$; holds and quiet thresholds at the
  host $T$ and tick; the key's strings wake at the note-on sample (W1), before the throw.
- **Two-axis bridge.** Each polarization contributes its own $Z^{(K)}$, $R_0^{(K)}$ to its own
  row; the hammer row couples the polarizations inside the sub-steps only. Measured exact:
  balance $1.05\cdot10^{-15}$ (one string) and $8.5\cdot10^{-16}$ (unison 3)
  (`multirate-B/diagnostics`).
- **Restrikes.** `strike()` acts at host nodes, the throw gap stays $2v/f_s$ of the host rate
  (onset latency as for host-rate keys), and the contact history is cleared; bursts and a
  restrike in contact balance to $7$-$8\cdot10^{-16}$.
- **Dampers.** F#6-C8 have none (DESIGN.md L214). At 48 kHz and 1 dB the M3 key sub-steps 30
  damped keys, G2 to F6, all at $K = 2$. The per-mode loss fallback (B9) fits the collapsed
  map; the exact dashpot (Q3) couples the modes, so while it is engaged the idle path uses the
  collapsed coupled map of 6.6, the $N\times N$ map in factored form ($O(NK)$ per host step,
  $O(K^2)$ per change of $c$), and runs step the dashpot in the fast cluster. A sub-stepped
  string takes its damper's commits through A2's host-update service (3.7). As built it departs
  from the damper design in three places: (1) `update_string_impedances` commits a sub-stepped
  string as a value, without running its hook (the design: staged as a hook), so the damper
  driver's hook cannot overwrite a damping value set outside it; a hook already pending still
  runs. (2) No base copies of A6's tables: a lift recomputes the per-mode response at the next
  run in A6's arithmetic (bit for bit), and the coupled $Y$ and $R$ come from the per-mode
  response; a damped string takes $4K$ doubles per mode more, not $2 + 5K$ (G2, unison 3, at
  $K = 2$: 33 kB more arena, not the design's 50 kB). (3) A dashpot port moved outside
  prepare() (a configuration change) leaves the group's dashpot lifted from the string's next
  commit until prepare(): that string runs undamped until then. (Amended on 2026-12-08 by your
  A6 review, decision 2: the keys read "A5, B5, C6, E6 and F6", the idle path "an $N\times N$
  macro map (at most 18 modes per polarization there: $16\,\text{kHz}/880\,\text{Hz}$) or
  explicit sub-steps"; the commits and the three departures are new.)
- **Chords** (8.3, B6): a sub-stepped key's contacts are internal; keys couple only through
  the host solve, inside the pass loop.
- **Case contact for hammer return** (B20), if adopted for these keys: another multirate
  interface, with held flow and no jump (a rigid hammer has no light modal end), outside
  6.10's amended contract. Not yet designed. It comes back to you as an amendment before it
  is built; until then sub-stepped keys keep today's backcheck (`string_key.hpp:371-377`)
  (Q13).
- **Telemetry:** step-mean force; contact time at sub-step resolution; counters for passes
  and failures.

### 6.9 Cost (estimates from bdsmcore Release float proxies on the M2 Pro)

C7, unison 3, velocity 127 (`verify-multirate/v9`):

| Option | Worst band against 384 kHz, one string / unison 3 | CPU per ff strike | Idle |
| --- | --- | --- | --- |
| 48 kHz, single rate | 9.90 / 3.13 dB | 54 µs | 355 ns per host sample |
| Whole piano at 96 kHz | 1.70 / 1.10 dB | 97 µs | 769 ns (2.2×, every string, always) |
| $K = 2$ at a 48 kHz host | 2.28 / 1.77 dB | 159-187 µs | about unchanged (collapsed map) |
| $K = 4$ at a 48 kHz host | 0.68 / 1.09 dB | 295-347 µs | about unchanged |

$K = 2$ reproduces the 96 kHz contact exactly (1.094 ms, 106.63 N peak); $K = 4$ matches or
beats the 96 kHz render against 384 kHz. What remains (0.2-0.9 dB; $K = 8$ gives
0.75 / 0.90 dB) is the 48 kHz board, which sub-stepping the key cannot change; the M3 board
needs its own check. Under the 1 dB rule at 48 kHz an in-range ff strike costs about
0.19 ms more on average, at most 0.24 ms (`verify-multirate/v6_rules`, $K \le 4$), about
0.2% of a core in dense ff playing (20 notes/s, about 38% in range). **The risk is the worst
block:** $n$ simultaneous in-range ff strikes add $n\times$0.19-0.34 ms, so five add 36-64% of
a 128-sample block (2.67 ms). `BM_TopChordFF` measures it (Q8).

### 6.10 Amendment to ADR-0001 section 1 (proposed text, Q12)

Added after "Two consequences shape the rest of this ADR" and its list:

> **Sub-stepped components (ADR-0002).** A component may advance its state in $K \ge 2$
> equal sub-steps $\tau = T/K$ per host step. Its modes are designed by 2.2 at $Kf_s$; its
> mode set is the host rate's.
>
> Toward the host, each host step still ends with one effort per host port, paired with the
> host's step-mean flow (question 9.1). Each string boundary of the component, on host port
> $h$ with weight $w$, presents the hybrid relation $\bar R = Z^{(K)}\delta + R_0^{(K)}$ with
> $\delta = w\Delta_h$, and the host eliminates it as a Craig-Bampton string (3.4), with
> $v_b = wf_h$ and $u_b = wx_h$ at every host node. While none of the component's contacts is
> live or can close within the step, the relation is affine and the host solves the step
> once; otherwise the component is not affine in $\hat v$, and the host solves the step once
> per pass (below), each time with that pass's contact forces frozen in $R_0^{(K)}$.
>
> Inside the step the component sees the current host step's mean flow
> $\hat v = v_b + \delta/2$, held over all $K$ sub-steps; there is no unit delay. At each
> host node its fixed-interface modes take the impulse
> $v_n \leftarrow v_n - c_n(\hat v - \hat v_\text{prev})$, $c_n = M_{qb,n}/m_n$, which keeps
> $v_n + c_n\hat v$ continuous. Inside the step they receive no $\beta$ effort, and its
> interior port flows are $f_i = \sum_n w_{in}v_n + \psi_i\hat v$. Its boundary obeys
> $\bar R = S\delta/T + K_{bb}(u_b + \tfrac T2v_b + \tfrac T4\delta) - \langle F_B\rangle - \sum_i\kappa_i\langle e_i\rangle$
> (ADR-0002 6.2). Its stored energy at host nodes is
> $H_s = \sum_n\big(\tfrac12m_n(v_n + c_n\hat v)^2 + \tfrac12m_n\Omega_n^2q_n^2\big) + \tfrac12Sv_b^2 + \tfrac12K_{bb}u_b^2$,
> and its power balance over the host step is exact for the committed state, which is
> superposed onto the host's solved $\hat v$; a pass held at any other flow leaves the
> defect $T(\bar v_b - \hat v)(\langle F_B\rangle + \sum_i\kappa_i\langle e_i\rangle)$ of
> ADR-0002 6.3 and is never committed. Here
> $F_B = \sum_n c_n(m_n\Omega_n^2\bar q_n + 2\Sigma_nm_n\bar v_n)$ per sub-step,
> $\kappa_i = \psi_i - \sum_n c_nw_{in}$, and $\langle x\rangle$ is the host-step mean of
> sub-step means.
>
> While none of its contacts is live or can close within the step, $Z^{(K)}$ and $R_0^{(K)}$
> are those of ADR-0002 6.4. Otherwise the step is solved by passes: (1) starting from the
> predicted $\hat v^\circ$ (ADR-0002 6.5), solve the contacts of every sub-step by 5.4 at step
> $\tau$ with the component's own admittances, the host held at $\hat v$; (2) solve the host
> step with those contact forces frozen, re-solving its host-rate contacts; (3) superpose the
> component's state onto the host's $\hat v$. The step is accepted when every contact meets
> 5.4's joint tolerance at the superposed motion in every sub-step; otherwise the next pass
> starts from that $\hat v$, up to $P_\text{max} = 4$ host solves (passes), plus at most one per
> sub-stepped key first found closable at the $P_\text{max}$-th solve or a later one. A step
> that still misses, or whose inner solve fell back, counts as a Newton failure; it is
> committed with the superposed motion once $\hat v$ has converged to $10^{-12}$ relative or
> after $P_\text{max}$ passes, and its contacts' actual work is checked and reported as in 5.4.
>
> At $K = 1$ this is the contract above, to $10^{-12}$ relative (measured $1.2\cdot10^{-13}$).

The new worst case per host sample, in a cluster where a sub-stepped component runs passes,
becomes $P_\text{max}$ host solves (passes), plus at most one per sub-stepped key first found
closable at the $P_\text{max}$-th solve or a later one, $P_\text{max}K$ times 5.4's
law-evaluation bound per sub-stepped contact and that bound per host-rate contact once per host
solve, plus the acceptance checks (ADR-0001 §6 then repeats its step 3 per host solve, and §7
also records the superposed trajectory's modal dissipation and the law dissipation at the
committed motion; both are listed in 1.4). (Amended on 2026-12-08 by your A6 review, decision
5, here and in the quoted text. The quoted text read "up to $P_\text{max} = 4$ passes", and
this paragraph "$P_\text{max}$ host solves", "$P_\text{max}$ times that bound per host-rate
contact" and "per pass": a contact first found able to close at the last solve still runs, and
the host is solved once more for all keys so found, its host-rate contacts solved again; a key
first found closable at that extra solve adds one more. Such a sample is judged by 5.4's
tolerance like any other, and `substep_max_solves()` reports the extra solve. Only constructed
edge cases reach it.)

**Amended 2026-12-23 by ADR-0016 (built in M3):** see the note of that date in ADR-0001,
section 1. One pass serves hammers and dampers; the quoted text goes on to hold for contacts
near a boundary.

### 6.11 Rejected alternatives

- **Held effort** (the component sees one force per host step). Exact, but a string end has
  only the residual mass $S$ (0.0115 g for C7), so under a held force it moves freely inside
  the step: partials go flat by 0.15-14.9 cents at C7 with $K = 4$ even on a rigid bridge,
  the end velocity departs from the bridge's by up to 0.97 m/s, the 12-16 kHz band is off by
  +3.5 to +4.0 dB, and contact steps need up to 12 passes (`multirate-B`, X.4).
- **Interpolated flow.** Any fixed interpolation of the host's node velocities leaves the
  residual $\tau\sum_k\eta^{(k)}\phi^{(k)}$ (the covariance of effort and flow
  fluctuations): $1.6\cdot10^{-5}$ to $8.9\cdot10^{-5}$ per step against T3's $10^{-9}$
  (`multirate-B`, X.3). Holding the $\beta$ effort $-\delta/T$, node-matched interpolation,
  and one Newton over all (contact, sub-step) forces fail likewise or break 5.4's validated
  rules (`multirate-A`, N.12).
- **The whole piano at 96 kHz:** 2.2× the per-sample cost of every string, always (6.9).
- **Switching rates between $K = 1$ and $K$:** the energy-preserving remap makes the base
  spring force jump (about 33% for a 15 kHz partial between 48 and 192 kHz); the collapsed
  map gives the same idle cost without a switch.

---

## 7. Benchmark gate

### 7.1 Today

- `bench/compare.py` compares the median `real_time` per benchmark and fails only with
  `BDSM_BENCH_STRICT=1`, on a regression above the threshold or on an empty comparison
  (`compare.py:1-12, 62`).
- No `bench/baseline.json` is committed.
- `scripts/ci_local.sh` leaves `bench` out of its default jobs (line 49) and runs it without
  strict mode (line 103, `--threshold 0.15`).
- GitHub Actions runs the same comparison report-only (`.github/workflows/ci.yml:221-235`).

So T19's "CI flags regressions above 15%" (DESIGN.md L578) and the CI job "benchmarks (fail
on regressions above 15% on a stable runner)" (L642) are not met (PROGRESS question 18).

### 7.2 Proposal (decision 7)

1. **Reference machine: the M2 Pro.** `bench/baseline.json` is generated there with the
   bench job's flags plus `--benchmark_repetitions=5` (compare.py already takes medians) and
   committed. The committed file keeps Google Benchmark's machine context (CPU count,
   frequency, caches, build type) but not the host name, since the repository will be public.
2. **Strict locally.** `scripts/ci_local.sh bench` joins the default job list and sets
   `BDSM_BENCH_STRICT=1` when the machine context matches the baseline's; elsewhere it reports
   and warns. It fails on a regression above 15% or an empty comparison (compare.py's
   existing rules). It runs before every commit that touches `core/`, `bench/` or the build,
   with ctest and pytest (CLAUDE.md).
3. **Refresh rule.** The baseline changes only in a commit whose message gives the before and
   after numbers of the benchmarks that moved (CLAUDE.md), regenerated on the reference
   machine on a quiet system (on mains power, no other heavy jobs). If the suite's
   run-to-run spread there exceeds 5% when the baseline is made, the repetition count goes
   up before the gate is switched on.
4. **Hosted CI reports only** (`ci.yml:221-235` unchanged) until a stable runner exists;
   then the strict job moves there and DESIGN.md's CI text applies as written.
5. **Budgets are a separate check.** `bench/check_budgets.py` (new) measures the T19 piano
   scenarios (9.6) against DESIGN.md's budgets, as revised under Q2, strict on the reference
   machine and report-only elsewhere. `bench/check_counters.py` keeps the benchmark names
   stable (it pins `BM_PianoScaleCluster<float>/230/48`).

### 7.3 Reconciliation with DESIGN.md (replacement text)

PROGRESS question 18 noted that changing this text needs an ADR; this is it.

- L578, T19: "benchmarks within the budgets; regressions above 15% fail the strict benchmark
  job on the reference machine (`scripts/ci_local.sh bench` with `BDSM_BENCH_STRICT=1`);
  hosted CI reports them".
- L642, the benchmark job: "benchmarks (fail on regressions above 15% on a stable runner:
  the reference machine through `scripts/ci_local.sh` until a stable hosted runner exists;
  hosted runners report only)".

The meaning of "stable runner" is unchanged: a machine whose timings are comparable across
commits. The M2 Pro is that machine; a hosted runner is not.

---

## 8. M3 scope against DESIGN.md

### 8.1 Amendments to DESIGN.md for JUCE 9.0.6 and the license

Your decision (1.3). Replacement text:

- L76 (stack table): "JUCE 8 through CMake: VST3, AU, Standalone. CLAP later" becomes "JUCE 9
  through CMake (9.0.6 at M3), under its AGPLv3 option: VST3, AU, Standalone. CLAP later".
- L501: "JUCE 8 through CMake (FetchContent or a pinned submodule)." becomes "JUCE 9 through
  CMake, pinned (9.0.6 at M3: FetchContent with a URL hash; `FETCHCONTENT_SOURCE_DIR_JUCE`
  for offline builds)." The rest of the line (formats, CLAP later, no AAX) is unchanged.
- L502: "JUCE is dual-licensed (open-source copyleft or commercial): choose before
  distributing binaries." becomes "JUCE is used under its AGPLv3 option. The project is
  AGPL-3.0-or-later (LICENSE), so plugin binaries are distributed under the AGPLv3 with
  their source."
- L506: "a custom UI in JUCE 8's WebView" becomes "a custom UI in JUCE's WebView".
- L660 (risks): the JUCE-terms half of the Licensing risk is decided (AGPL-3.0-or-later).

The core still never includes JUCE (L602). To check at step I1, not assumed: JUCE 9's CMake
API (`juce_add_plugin`), the generic editor, the VST3 and AU wrappers, whether `MidiBuffer`
delivers a VST3 host's float velocity as 7 bits (B4), and whether `JUCE_WEB_BROWSER=0` and
`JUCE_USE_CURL=0` still cut the Linux dependencies (B29).

### 8.2 Other DESIGN.md text this ADR changes

| Line | Today | Proposed | Where |
| --- | --- | --- | --- |
| L71 | "Bilinear transform with per-mode pole matching" | adds: synthetic high-band elements use the bilinear design without pole matching | Q6 |
| L199, L529 | "about 12k string modes" | "about 18.3k" (rule unchanged) | B1 |
| L197 | horizontal "through a reduced bridge admittance (default factor 0.1)" | horizontal on its own bridge degree of freedom, coupled by rocking through the board modes | §4 |
| L222 | "leaving a 16 x 16 system. Its inverse is recomputed at control rate when tensions change (16^3 operations is trivial)" | a 32 × 32 system (two axes per segment; 35 with rim rows), kept current by rank-one updates at control rate (3.7) | §4 |
| L224 | FDN "driven by the segment forces" | driven by the high-band elements' absorbed power, high-passed at $f_N$ | Q6 |
| L213 | per-mode loss $\Delta\sigma_n = \kappa_dw_n(x_d)^2$ | a dashpot over a span | Q3 |
| L216, L461 | sostenuto holds the dampers of keys down; damping amounts in Tier A | by your answers to Q3 | Q3 |
| L568 | T9 damped: "more than 80 dB below" | the criterion of Q4 | Q4 |
| L578, L642 | benchmark text | 7.3 | §7 |
| L529-537 | piano budgets | revised after step A8 | Q2 |
| L282 (M5) | safety limiter | built in M3 | Q9 |
| L591 (M4 row) | — | adds piano-string tension modulation (L169-171, L441) | Q9 |

### 8.3 Gaps and proposals

The specification map (`spec_map.md`, part B; numbers in `spec-gaps/`) found these gaps between DESIGN.md
and an M3 build. "Here" means approval of this ADR settles it; "Qn" needs your answer.

| # | Gap | Proposal | Decision |
| --- | --- | --- | --- |
| B1 | DESIGN.md's "about 12k string modes" | The table gives 18 300 over both polarizations at 44.1-96 kHz; 22 keys (A0-F#2) hit the 96 cap, whose purpose L657 states (A0's 48th mode is at 1433 Hz, its 96th at 3458 Hz). Keep the rule, correct the estimate, size every M3 benchmark on the real table (+32% against the 13 866 string modes benchmarked; PROGRESS's 14 166 includes the 300 board modes) | here |
| B2 | Pickup ports on every M2 string | Piano strings get hammer (and damper) ports only; pickups through a spec flag where a test asks. About −25% string work per sample (estimate) | here |
| B3 | Una corda (L209) | CC67 ≥ 64, latched per key at the throw; triples strike 2 (leftmost missed), pairs 1, single strings only the softer felt ($F_1 \times 0.6$, placeholder). The felt law changes only while the contact is open, since $V(d)$ depends on $k$ | here |
| B4 | Touch curve and CC88 | $u = \min(1, (128\,vel + cc_{88})/(127\cdot128))$, $v = v_\min(v_\max/v_\min)^{u^\gamma}$, $\gamma$ a host parameter (default 1); CC88 applies to the next note-on or note-off on its channel, then clears | here |
| B5 | Damper lift and wake before the contact | Event time: the struck key's damper lift is a rank-one host update at the note-on sample (about 0.5 µs per key: two rows at 0.26-0.27 µs each, 3.7; about 1 µs with `bridge-hb/cost_probe`'s 0.525 µs per update; estimate); sleep wakes are exact at any sample (3.3). No pre-roll and no added latency. *Amended 2026-12-23 by ADR-0016: the lift changes its string alone, nothing at the host* | here |
| B6 | Chords: simultaneous contacts across keys | **Decided (Q11): one joint Newton over all active contacts, ADR-0001 5.4 unchanged; the per-key solve proposed here is withdrawn.** Its cost on ff chords is measured at step A5 (`BM_PianoChordFF`, worst block); if it does not fit real time, the options come back to the user. *Amended 2026-12-23 by ADR-0016: each key's contacts are solved together, and nothing is left within the sample that couples one key's to another's, unless a touch close to the bridge or a preparation over two keys does* | Q11 |
| B7 | Hammer width (ADR-0001 9.17) | A per-key column; changes the top octave | Q8 |
| B8-B10 | Damper law, tier, position and strength | Exact dashpot over a span, Tier B per tick, placeholder table columns | Q3 |
| B11 | Release velocity | Ramp $t = 100\,\text{ms}\cdot0.3^{rv/127}$ (rv 0, 64, 127 give 100, 54.5, 30 ms) with a smoothstep; a note-on with velocity 0 is a release at 64 (today `tools/bdsmtools/render/midi.py:159` reports 0) | here |
| B12-B13 | Half-pedal and sostenuto defaults | Bite and width placeholders; "mechanical" sostenuto | Q3 |
| B14 | Damper-less keys | MIDI 90-108 (F#6-C8) are exactly DESIGN.md's top 19 keys | — |
| B15 | "Not piano-specific engine code" (L185) | The damper is a generic dashpot or loss element on any resonator port (M6's damping patch and drum hand-damping reuse it); a data-driven pedal map in `core/control` drives it; `assemblies/` only wires data | here |
| B16 | Bridge geometry and assignment | Placeholder geometry from the scale (landing at $L$ from the agraffe line, 14 mm per key), equal-arc segments per bridge, landing points at least 0.15 m inside the rim (4.4); the treble/bass split is a table parameter (10/6 naive; about 12/4 for an overstrung bass, estimate) | here |
| B17 | Point or region weights | Mode shapes averaged along each segment's bridge line (a 0.149 m segment spans 0.6-1.2 bending wavelengths at 1.5 kHz) | here |
| B18 | The analytic stand-in | Simply supported orthotropic plate, ribs smeared into $D_y$ and $\rho h$, area and rib factor for 200-300 modes below 1.5 kHz (1.9 × 1.3 m with $D_y$ × 10 gives 182; to adjust), a shallow-shell crown term to lift the lowest modes above A0 (a 20 m radius adds about 40 Hz in quadrature, estimate), $\eta$ = 0.02; computed in C++ with a Python mirror. **Amended 2026-12-23 (your yes to ADR-0012's question 6, by ear):** the plate's three moduli are seven times spruce's, at the same weight, so that the impedance at the bridge and the density of modes are near those measured on uprights: 81 modes below 1.5 kHz instead of 200-300 (227 as built at step I5), the first at 42.7 Hz, $R$ = 1002.5 kg/s | here |
| B19 | Board-case coupling at the rim (L229) | Defer to M10 | Q7 |
| B20 | Case and action noise (L229-230, L447) | One 64-mode case bank (80 Hz-4 kHz, $\eta$ 0.02-0.05, placeholders); key bottoming, hammer return (today the backcheck discards the hammer's energy, `string_key.hpp:371-377`) and pedal-lyre impacts as Hunt-Crossley contacts with the case; a sub-stepped key's hammer return waits for its own amendment (6.8) | here; Q13 for sub-stepped keys |
| B21 | High-band FDN (L224) | 5.7: delay from the modal density, isometric drives, one-way, seeded. **Amended 2026-12-23 (minor, approved under the owner's permission of that day):** the total delay is at least 2,800 samples. The stiffer plate (B18's note) has fewer modes per hertz, and below 45.8 kHz its share would be too short for 32 lines of different prime lengths | here, drive Q6 |
| B22 | Output at M3 | Two virtual mics with analytic baffled-plate radiation weights on board modal acceleration, plus the FDN and case outputs; per-mic outs wait for M10 with the bus layout fixed now; the safety limiter | here, limiter Q9 |
| B23 | Sleep's output bound (ADR-0001 §8, deferred) | Banks with output taps (board, case) use the −110 dBFS bound; strings keep the energy test and the gate (3.5) | here |
| B24 | Event timing and determinism | Events at their sample offsets; control ticks on the absolute sample counter; output independent of how the host splits blocks | here |
| B25 | MIDI edge cases, render path | Omni; notes outside 21-108 ignored; a note-on on a held key restrikes; CC120 clears state (booked as dissipation), CC123 releases all keys, CC121 resets the pedals; `control` events in the scene schema (today `scene.py:314-319` drops CCs and `engine.py:191` ignores note-off) | here |
| B26 | Host parameters at M3 | A first stable list (JUCE `ParameterID`, version 1): output gain; $\gamma$, $v_\min$, $v_\max$; damper strength and ramp limits; half-pedal bite and width; una corda felt factor; sostenuto mode; case and high-band levels; sidechain monitor. Reserved IDs for M4's tension, stiffness, detunes, strike offset, board material and segment resistance | here |
| B27 | Plugin state | `juce::JSON` in the plugin layer: `{"schema": "bdsm-piano-state/1", "scene": "builtin:grand-placeholder/1", "params": {...}, "meta": {}}` with migrations keyed by schema; at M3 `setStateInformation` changes parameters only; a sample-rate change rebuilds in `prepareToPlay` | here |
| B28 | Sidechain at M3 | Declare the optional stereo sidechain bus, off by default; a `sidechain_monitor` parameter routes it to the output through a core function, so the Live check has an audible result | here |
| B29 | JUCE in the build | `BDSM_BUILD_PLUGINS` (off in the core presets, on in a `plugins` preset); JUCE 9.0.6 pinned (8.1); the core still builds without JUCE | here |
| B30 | Plugin identity | Placeholders, as you decided (1.3); the final values when you choose (section 10, unresolved list) | — |
| B31 | Other sample rates | Report T19 at 44.1 and 96 kHz too; gate 48 kHz only; the sub-stepped set depends on $f_s$ (6.7) | here |
| B32 | T9's damped half cannot pass | New criterion | Q4 |
| B33 | The piano part of T19 is undefined | 9.6 | here |
| B34 | T18 in CI | A `plugins` job per OS: pluginval from a pinned release checked by SHA-256, strictness 8, VST3 on all three OSes and AU on macOS; `auval -v aumu <subtype> <manufacturer>`; a headless harness running `processBlock` under RTSan and the allocation hook (T5 for the plugin layer) | here |
| B35 | "Tested in Live" | Your checklist, 9.7 | — |
| B36 | Regressions on the full piano | T3, T5, T6, T7 on the assembly (9.6) | here |
| B37 | Piano-string tension modulation has no milestone (L169-171, L441; M7 names only membranes) | Assign to M4 | Q9 |

Out of M3, as DESIGN.md schedules them: tuning and the Tier-B controls (M4); resonator-mode
injection (M5); preparations (M6); FEM and wood tables, lid and mics, calibration (M10); SIMD,
HQ mode, presets and the WebView UI (M11); damper-felt noise, CLAP and 97 keys ("later").

### 8.4 Order of work

"Indep." marks work that does not depend on this ADR and can proceed now. Every step keeps
the embedded build green and benchmarks before and after any DSP change (CLAUDE.md).

| Step | Work | Depends on | Indep. | Status (2026-12-05) |
| --- | --- | --- | --- | --- |
| I1 | Plugin scaffold: `BDSM_BUILD_PLUGINS`, JUCE 9.0.6, shared plugin template, BDSM Piano (VST3, AU, Standalone), generic editor, stereo out, sidechain bus, stable parameter IDs, JSON state v1, engine facade with sample-accurate events over a stub engine | placeholder identity (1.3) | yes | done: merged as cab701f (pluginval 8 passes on the macOS VST3; the AU only in CI) |
| I2 | Control layer: MIDI decoding, CC88 and touch curve, release velocity, pedal and damper map, una corda latch, absolute-sample scheduling, edge cases | — | yes | done: merged as 8dba018 |
| I3 | CI `plugins` job: pluginval 8, auval, RTSan harness; the same job in `ci_local.sh` | I1 | yes | done with I1 (first GitHub run pending) |
| I4 | Python: piano scene schema, `control` events, CC passthrough, velocity-0 note-on as release 64, synthetic T19 MIDI files, T9 helpers | — | yes | done: merged as 85db871 |
| I5 | Board stand-in: modes, line-averaged weights, on-plate placeholder geometry, crown term, radiation weights, $R = 4M/n$; Python reference and C++ generator with tests | — | yes | done: merged as 684b938 (227 modes below 1.5 kHz; recomputed tables in PROGRESS.md) |
| I6 | FDN tail as a standalone resonator with energy tests and a benchmark | — | yes (not its drive) | done: merged as ea4be35 (the bridge does not drive it yet) |
| I7 | Case bank and action impactors with T3 and T5, no rim coupling | — | yes | done: merged as bba6862 |
| I8 | Safety limiter in `core/output` | Q9 | yes | done: merged as adb5b74 |
| G | This ADR approved | — | — | |
| L | Contiguous layout merged; section 2 completed | — | — | done: merged as d423ea6 (head 5800b24) |
| A1 | Two-axis segment system ($H$ = 32 or 35, block factor), high-band elements feeding I6 | G, L, I5, I6 | no | done: merged as e06a798 on a synthetic board, wired to the stand-in and the FDN as 1b1c45e |
| A2 | Control-rate host-block update service (3.7): dampers, note-on lifts, later M4 tension | A1 | no | done: merged as c133816 |
| A3 | Dampers in the cluster | A2, I2, Q3 | no | done: merged as 1c1b5e9; physical dampers everywhere (decided 2026-12-06), being made faster (36.1 µs per sample on the typical scene at merge) |
| A4 | String sleep: rest model, gate, policies, active lists | A2, A3 | no | |
| A5 | Piano builder: 88 keys, una corda, damper tables, segment assignment, case, active contact blocks and the per-key contact solve (B6), output | A1-A4, I5-I8, Q11 | no | |
| A6 | Top-octave sub-stepping and its selection table | A1 (interfaces), Q12; joins A5 | no | |
| A7 | Bindings and bdsmrender piano scenes; T9; T3, T5, T6, T7; block-size invariance; listening renders in `artifacts/m3` | A5, A6, I4 | — | |
| A8 | T19 scenarios, budgets, working set; the strict local gate and its baseline (§7) | A7, I3, I4 | — | |
| A9 | Plugin on the real engine; pluginval and auval green; your Live checklist; PROGRESS.md; PR; stop for review | A7, I1, I3 | — | |

Critical path: G → A1 → A2 → A3 → A4 → A5 → A7 → A8 and A9. Cost is measured after A1, A4,
A5 and A6, so budget drift shows early.

---

## 9. Tests that will prove each part

Tolerances are in double unless stated. "Measured" gives the number found in the design
work; the test pins a bound with margin.

### 9.1 String sleep

| Test | Requirement | Measured |
| --- | --- | --- |
| T-S1 Constants | Frozen constants are the $y_0 \to 0$ limit; the rest closed form matches the awake step from rest ($\bar R$, $f^+$, start flow, removed energy) to $10^{-10}$ relative; $R_s = 2\Delta M_w/T$; full table at 44.1, 48, 96 kHz | $3.3\cdot10^{-11}$ |
| T-S2 Elimination | Against a monolithic solve, with at least 2 host rows, strings in every state and junctions on string ports: $10^{-12}$ per step | not yet on this model |
| T-S3 Audits | T3, $10^{-9}$ per step: sleeps at ticks; wakes at arbitrary samples (gate, note-on) and inside apply; host sleep under both policies, including a host asleep under ringing strings; damper and pedal moves with no parametric work; every discard $\ge -10^{-12}$ of the step scale | $1.3$-$1.4\cdot10^{-15}$ |
| T-S4 Wake continuity | First awake step equals the counterfactual sleeping step to $10^{-11}$ relative (float: $10^{-6}$) | $2.4\cdot10^{-13}$, $1.3\cdot10^{-12}$ |
| T-S5 No clicks | In the T19 scenarios and a sparse scene, fork the state at every transition: difference $\le -110$ dBFS over the next 10 ms | forced transitions −61 to −74 dB relative at the first sample, −24 to −35 dB within 10 ms, on rows gated below −140 dBFS |
| T-S6 T9 with sleep | Held half within $10^{-9}$ relative energy and −140 dBFS output of sleep off; damped half within 0.01 dB; zero contacts closing on a sleeping string | $7.3\cdot10^{-11}$, −184 dBFS |
| T-S7 Full keyboard | Pedal down in silence, one key struck: every string awake at the note-on sample. Pedal up: every row's gate trips within the first samples of motion (count reported) | — |
| T-S8 Policies | Independent: host asleep under awake strings and strings asleep under an awake host; group: a debug check at every step that no host sleeps under an awake string | — |
| T-S9 Determinism | Block sizes 1, 7, 32, 128, 1024 and random splits bit-identical with sleep on | — |
| T-S10 Real time | T5 on every sleep path, including a mass wake of 468 strings in one sample | — |
| T-S11 Mutants | Each caught: discard not booked; frozen $Z$ with the rest state; wake writes $v = 0$; a $\beta$ effort wakes a string; row dissipation omitted; $U_h$ not advanced; host sleep without the boundary reset; group rule ignored; $H_b$ counted twice; contact gap not corrected at wake | — |
| T-S12 Benchmarks | `BM_PianoAsleep` (board awake and asleep), `BM_PianoSparse` (strict and relaxed), `BM_SleepMassWake` | — |

### 9.2 Two-axis bridge

1. **No dark mode on the engine**, output = virtual mics plus the FDN path: C4 one string,
   detune 0, velocity 90, M2's windows: late $T_{60} \ge 1.5\times$ early $T_{60}$ (M2's
   criterion, `test_m2_string.py:173`) with the late stage above the numerical floor; unison
   3: every polarization mode above −80 dB in the output (today, shared degree of freedom at
   0 cent: −258 dB). The 88-key crossing levels of 4.4 are reported, not gated, until M10.
   Amended 2026-12-23 (minor, approved under the owner's permission of that day): on the
   stiffer plate (B18's note) one string's first stage takes 11.3 s to fall by 60 dB, and the
   second (49 s) starts about 40 dB below it and leads from about 10 s on, so on the default
   board the late window is 12 to 18 s; on the draft's board M2's windows stay.
2. **Regression:** zero rocking weights with the horizontal attached at the vertical port at
   $\sqrt{0.1}$ reproduce M2 (2.300 / 13.164 s); with zero rocking weights the vertical
   output is bit-identical to a vertical-only bridge.
3. **Algebra:** T3 below $10^{-9}$ per step with 32 (35) ports, the elements and rank-one
   updates; $\mathcal MY_H$ symmetric to $10^{-15}$; Cholesky pivots $\ge 1$; rank-one
   updates against a full rebuild to $10^{-12}$ after 1000 random updates (measured
   $2.3\cdot10^{-15}$); the block factor against LU with $Z = 0$ ports (measured
   $3.3\cdot10^{-16}$).
4. **Signed tilt:** $\theta(-h_f) = -\theta(h_f)$ exactly.
5. **T9's held half on two axes:** the linear check gives C3/C4 energy at 200 ms of −19.8 dB
   (two axes), −22.3 dB (shared degree of freedom), −21.8 dB (no rocking), about 20 dB inside
   the 40 dB limit (`bridge-hb/t9_linear`); the engine run is T9 itself.
6. **Benchmarks:** `BM_PianoScaleCluster` before and after with 32 (35) host ports and 32
   elements; `BM_HostRebuild32`; `BM_HostRank1`.

### 9.3 High-band loading

1. **Element:** $R$ and $k_c$ realized to $10^{-12}$ relative; discrete mobility equal to the
   continuous one at the warped frequency to $10^{-12}$ (measured $10^{-15}$); $R\,\mathrm{Re}\,Y_E \ge 0.5$
   from 1.5 to 16 kHz at 44.1, 48 and 96 kHz.
2. **Default $R$:** $4M/n$ from the board's parameters predicts the stand-in's mode count
   between $f_N$ and $2f_N$ within 5% (measured 198 against 195).
3. **Audit:** `high_band_dissipated` equals $\sum Tu^2$ bit-exact; with $\eta = 0$ and
   $R = 0$ a 10 s run conserves energy within $10^{-7}$; the T4 generator draws hosts with up
   to 35 ports and one-port damped modes.
4. **FDN:** orthogonal feedback with lossless filters conserves energy; per-band decay
   within 10% of target; its input energy equals that of its high-passed drive bit-exact;
   below $f_N/2$ the drive is at least 20 dB below the elements' dissipation in that band.
5. **Treble:** the engine's partial $T_{60}$ for keys from C6 up, above $f_N$, within a
   factor of 2 of the weak-coupling estimate from the engine's own segment admittance; at
   least 3× shorter than with the elements removed; monotone in $R$. (Amended 2026-12-23,
   approved under the owner's permission of that day for minor changes: 3× holds for $4M/n$;
   with the three times that of the default board (5.3) at least 2×. Measured: 5.3× to 13×
   and 2.4× to 5.1×, and the estimate within 0.2% in both.)

### 9.4 Top-octave sub-stepping

| Test | Requirement | Measured |
| --- | --- | --- |
| $K = 1$ identity | Output equal to ADR-0001's step within $10^{-12}$ relative | $\le 1.2\cdot10^{-13}$ |
| Linear condensation | Without contact, $\bar R = Z^{(K)}\delta + R_0^{(K)}$ to rounding | $1.1\cdot10^{-14}$ N of 16 N |
| Superposition | Against a frozen-force rerun, $10^{-13}$ | $2\cdot10^{-16}$ |
| Consistency | Committed step's energy consistency every step, $10^{-13}$ of the scale | $1.2\cdot10^{-15}$ |
| T3 matrix | Balance $< 10^{-9}$, zero failures, passes $\le P_\text{max}$: C6-C8, unison 1-3, velocities 10, 64, 127, $\lambda$ 0.1-1 s/m, $K$ = 2-8, 44.1-96 kHz; onset phases, restrikes in contact, bursts, 50 and 100 m/s; chords and clusters on one segment; host-rate keys in contact on the same segment; the 32-row coupled host. (Amended 2026-12-23, approved under the owner's permission of 2026-12-23 for minor changes: of six keys thrown at one segment at 20 to 100 m/s with $\lambda$ = 1 s/m, one step in 10,000 may miss the last pass's $10^{-9}$, by less than ten times. With the strings' ends at their level (ADR-0004's question 9) the passes converge a little more slowly there: with the hammers still at 1/8 of every string 5 of 160,000 steps missed, by up to 5.8 times, and none for blows of 1 to 7 m/s; with that day's strike points (1.1) none does. ADR-0016's step has no passes, and with it this amendment goes.) | $\le 1.9\cdot10^{-11}$, 0 failures, $\le 3$ passes |
| Fallback | With capped iterations (a testing aid): counted, consistent, contact work $\ge -10^{-12}$ of the scale, energy never rises | 0 outer failures |
| T4 | Fuzz with random sub-stepped components | — |
| Contact pulse | Against single rate at $Kf_s$, within $10^{-4}$ of the peak | $\le 8.8\cdot10^{-5}$ |
| Collapsed map | T1 and T6 in float32: $T_{60}$ within 1%, partials equal to the host-rate string's | $\sigma$ within 0.28% |
| Selection | Every selected key at or below $e_\text{tol}$ at each host rate | — |
| Sleep | Holds of 50 ms ± one tick at $K$ = 1, 2, 4; thresholds equal to the host-rate key's | — |
| Real time | Zero allocations; the new law-evaluation bound held | — |
| Benchmarks | `BM_SubsteppedKey` (idle; strike window per $K$), `BM_TopChordFF` ($n$ = 1-10 strikes in one block), T19 dense | — |

### 9.5 Benchmark gate

`bench/test_compare.py` gains: strict mode fails above 15% and on an empty comparison
(existing); a foreign machine context runs report-only; a baseline carrying a host name is
refused. `ci_local.sh bench` returns non-zero in strict mode on a seeded regression.

### 9.6 DESIGN.md's M3 tests

- **T9** (Q4). Energy $= \sum H_s$ over the key's strings, $10\log_{10}$, 200 ms after C4's
  contact onset, velocities 112 and 127, float and double builds, through `bdsmcore` (MIDI
  cannot express a silent key-down: a damper lift without a throw). Held half: within 40 dB
  (measured −1.9 dB on the M2 board, −14.0 dB on the plate stand-in, −10.6 dB ribbed:
  margins 26-38 dB; `spec-gaps/t9_sim`; the M2-board and plate runs reproduce in
  `adr0002/a3_t9_rerun`).
- **T18.** pluginval strictness 8, VST3 on three OSes and AU on macOS; auval; the RTSan
  harness.
- **T19, piano part.** Two synthetic MIDI files, 48 kHz, 128-sample blocks, on the M2 Pro:
  *typical* (30 s, about 8 notes/s over C2-C6, velocities 40-90, sustain 1.5 s down and 0.5 s
  up, release velocity 64, sleep on) and *dense* (10 s, sustain down, 20 notes/s ff across
  the keyboard plus 10-note ff chords every 2 s). Reported: mean and worst block (the worst
  below 100%), bytes touched per sample ($\le 1$ MB; estimate today 0.59-0.73 MB,
  `spec-gaps/s6`), also at 44.1 and 96 kHz. Budgets per Q2. Micro-benchmarks: a pedal
  release, a 32-row rebuild, a 10-key chord contact window, `BM_TopChordFF`.
- **Regressions.** T3 on a 5 s piano performance in double (ramps, pedals, sleep
  transitions, una corda, sub-stepped keys), zero Newton failures; T5 on the piano's process
  path; T6 and T7 on the piano's strings (C4 at velocity 127: 1.85 ms contact with three
  strings, 2.98 ms with one, both inside T7's 1.5-5 ms; `spec-gaps/s4`); block-size
  invariance (B24): one MIDI file at block sizes 1, 7, 32, 128, 1024 and random splits,
  bit-identical.

### 9.7 "Tested in Live" (you run it; results go to PROGRESS.md)

1. Load the VST3 and the AU in Live 12 at 48 kHz, 128-sample buffer.
2. Play from a keyboard with sustain, half-pedal, sostenuto and una corda.
3. Export a MIDI clip with CC88, release velocity and pedals twice and null-test the two
   exports; null-test against a real-time freeze.
4. Switch the buffer to 64, 256 and 1024 samples and the rate to 44.1 and 96 kHz with the
   plugin loaded.
5. Automate two host parameters; save, close and reopen the set: state restored.
6. Route an audio track into BDSM Piano's sidechain in both formats with `sidechain_monitor`
   on: pass or fail per format (DESIGN.md L505).
7. Compare Live's CPU meter on the T19 files with the benchmark numbers.

---

## 10. Questions for you

Each needs a yes, a no, or another choice. Everything not listed here is settled by
approving this ADR.

1. **Sleeping model (amends ADR-0001 §8 item 1).**
   - Proposal: absolute rest (3.3); frozen modes stay only as a test reference.
   - Decision: replace §8 item 1's frozen constants by the rest model, with items 2, 3 and 5
     following (no host-block rebuild at a transition, discards $\ge 0$ by construction,
     exact wakes at any sample instead of a look-ahead).
   - Why it matters: frozen modes change $Z_s$ by 3-153× (C8 to A0), so every transition
     rebuilds host blocks, a contact on a frozen string is wrong physics, the discard can be
     negative (to $-201\,E_\text{mod}$ at A0) and the wake step jumps. Rest changes no
     matrix. Neither is more accurate across the keyboard (3.3), and both sleep only behind
     the gate. Cost: it departs from the approved text, $R_s$ depends partly on the sample
     rate, and each string stores three more constants.

2. **Sleep accuracy and the piano budgets.**
   - Proposal: (a) the strict gate of 3.5 is the default, in place of ADR-0001 §8's default
     quiet threshold on a string's $\beta$ port. (b) A `sleep_tolerance_db` parameter, off by
     default, lets the sleeping error rise to X dB below the current output, for
     experiments. No X is derived yet: under 3.5's gate the sleeping error relative to the
     row's output is $Z_{\text{err},h}|Y_{hh}|$, independent of level, and is −2 to +23 dB
     for one sleeping damped string and +24 to +39 dB for a whole row of them ($|Y_{hh}|$
     from 1/377 to 1/211 s/kg, $\zeta_s$ from `verify-energy/r2/s3`;
     `review/numbers/relaxed_gate_check`), so X ≈ 20 dB would keep every damped string
     awake. Letting them sleep while playing needs an error measure less conservative than
     the peak $\zeta_s$, designed and measured first (step A4, with `BM_PianoSparse`
     relaxed). With a row's damped strings asleep under the rest model, a sounding key's
     partial bridge losses are 0.97-1.37 times awake (3.3). (c) DESIGN.md's piano budgets
     (25% typical, 70% dense) are revised after step A8 measures the assembled piano, with a
     cost breakdown, as L529 allows; until then the piano part of T19 reports against them
     and gates regressions only.
   - Decision: accept (a)-(c), or set another tolerance or budget.
   - Why it matters: under (a) no string sleeps while anything sounds, so typical playing
     costs at least what all-awake costs, more with Q3's dashpot: 88-99% of a core with the
     two-axis bridge already counted at an assumed +1.0 µs (88-104% across 4.5's
     +0.9-2.0 µs; 90-101% with the layout branch's measured +1.5 µs proxy), before contacts,
     the FDN and sub-stepping (estimates, `review/numbers/budget_check`; section 2's
     measured layout gives about 94% for strings and the two-axis bridge alone). PROGRESS question 10's "string sleep covers typical playing" does not hold,
     and M3's definition of done says "the piano part of T19 pass[es]".

3. **Dampers and pedals (DESIGN.md L213-216).**
   - Proposal: the physical damper instead of DESIGN.md's per-mode loss: a dashpot
     $e_d = -c\,\bar f_d$ on an interior port with weights averaged over the felt's span,
     eliminated inside the string's hybrid relation with
     $g = \frac{c/2}{1 + cY_{dd}/2}$: $Z_s' = Z_s + gG_d^2$, $G_i' = G_i - gG_dY_{di}$,
     $Y_{ij}' = Y_{ij} - gY_{id}Y_{dj}$, $R_0' = R_0 - gG_d(f_d + \tilde f_d)$,
     $\tilde f_i' = \tilde f_i - gY_{id}(f_d + \tilde f_d)$ (derived from ADR-0001 3.3's relation;
     $Z_s' \ge Z_s$, dissipation $Tc\bar f_d^2 \ge 0$), skipped while $c = 0$. Engagement is
     Tier B, constant per control tick (a 30-100 ms ramp is 45-150 ticks at 48 kHz, 41-138
     at 44.1 kHz and 90-300 at 96 kHz), except the lift at note-on, applied at the note-on
     sample (B5). Table columns, placeholders:
     `damper_pos` 0.12-0.14 $L$, `damper_t60_s` from 0.5 s (A0) to 0.1 s (F6),
     `damper_width_m` 0.015, `has_damper` false from F#6. Pedal defaults, placeholders and
     host parameters: half-pedal bite 0.5 and width 0.25; sostenuto "mechanical" (it
     catches every damper lifted at least 50% at CC66's rising edge, as a real sostenuto
     rod does), with DESIGN.md's literal "keys down only" as an option.
   - Decision: the dashpot or DESIGN.md's per-mode loss; the tier exception (L461 makes
     damping amounts Tier A); the defaults.
   - Why it matters: at the proposed placeholder table (damped $T_{60}$ from 0.5 s at A0 to
     0.1 s at F6), $c/Z_0$ runs from 1.81 (A0) through 0.73 (C3) and 0.48 (C4) to 0.18 (F6),
     and the per-mode loss is off in decay by up to 359% at A0, 22.5% at G2, 14.5% at C3,
     5.6% at C4 and under 1% at F6, missing pitch shifts of up to 199, 26 and 11 cents at
     A0, C3 and C4 (`review/numbers/damper_table_check`, a rerun of `spec-gaps/s3`'s
     comparison against exact complex eigenvalues); with a 0.1 s damped $T_{60}$ at C3
     ($c$ = 4.22 kg/s = 1.94 $Z_0$) it is off by 393% and 268 cents (`spec-gaps/s3`).
     Cost: about +4 multiply-adds per mode on awake damped strings while engaged (+25% of a
     3-port string kernel, +33% of a 2-port one, estimate: ADR-0001 2.4's $4 + 4P$), and a
     rank-one host update per changed row per tick (a pedal release touching all 32 rows:
     8.4-8.7 µs, 1.3% of a 48 kHz tick, from 3.7's measured updates; 17 µs, 2.5%, with
     `bridge-hb/cost_probe`'s slower 0.525 µs update). Under Q2's strict gate every damped
     string whose key is not held stays awake with its damper engaged whenever anything
     sounds with the pedal up, so typical playing pays the multiply-adds on up to 17 706 of
     the 18 300 string modes: about +1.5 to +4.7 µs per sample, 7-22% of a 48 kHz core on
     top of the all-awake estimate (the +33% two-port figure; 5.5-17% with the +25%
     three-port one). Both understate it with section 2's layout: a damper port is a second
     interior port, and the layout's fused one-pass kernel serves only strings with one or
     two ports (hammer and $\beta$), so a damped string runs in the two-pass form, at least
     while its damper is engaged; step A3 measures it against the fallback (estimate, with `verify-energy/r2/s4`'s 0.26-0.79 ns per
     mode; `review/numbers/dashpot_typical`); the per-mode-loss fallback costs nothing per
     sample. Fallback: the per-mode loss at fixed mapped stiffness with
     $\Delta\Sigma_n = \Delta\sigma_n(1 + (T\Omega_n/2)^2)$
     (poles within 0.26 cent and 0.018% in $T_{60}$ of the damped oscillator, no parametric
     work; `spec-gaps/s3`).
   - Amended 2026-12-23 (your decision): the felt is as long as a real one and resists the string
     along its whole length. `damper_width_m` is 0.060 from A0 to F#2 and 0.048 at G2, falling
     evenly to 0.034 at F6. A damper is two dashpots with the same $c$: one with the mode shapes
     averaged over the felt, as before, one with what the average leaves of the felt's loss, the
     root of the mean square less the square of the mean. Until ADR-0016 is built it is one
     dashpot with the root of the mean square. (Built in M3 on 2026-12-25, after ADR-0016's step;
     `DamperKeySpec::two_points` false gives the one dashpot.)
     Why: a damper lies at about an eighth of its string, where partial 8 has a node, and the
     average of its shape over the felt is zero however long the felt is. On 23 of the 69 damped
     keys a partial below 4 kHz rang on for more than 10 s; it is 1.2 s at most now (strings with
     both ends held still). The lengths are two felts in line of those sold for grands: 25 to
     30 mm for the wound strings, 24 to 17 mm above. That one damper carries two is read off the
     numbers in a set (60 for some 30 notes, 84 for some 40), and no maker says so. With one, a
     partial would ring for up to 2.6 s, in the bass after a dry chord.

4. **T9's damped half (DESIGN.md L568).** *Decided: the new criterion (section 11).*
   - Proposal: replace "with C3 damped, more than 80 dB below" by "with C3 damped, at least
     20 dB below the held-C3 run, and C3's partial 2 (coincident with C4's fundamental) at
     least 30 dB below the held run's"; energy as in 9.6; starting thresholds, re-measured
     with the damper of Q3.
   - Decision: the new criterion (a change to a DESIGN.md test).
   - Why it matters: on the core, with a 0.1 s damper, the damped C3 sits 35.6-39.6 dB below
     C4 at 200 ms (−36.3 dB at velocity 127; 39.6 dB on the ribbed plate at velocity 127,
     `review/numbers/t9_dump3`): 40-44 dB short of the 80 dB. A damped string
     on a moving bridge keeps a forced response proportional to $v_b^2$, and the partial
     nearest a node of the damper point (n = 8) held 73-88% of the damped C3's kinetic energy
     on the M2 board and the plate (93% on the plate with a 0.03 s damper), but only 7% on
     the ribbed plate (velocity 112), where partials 3 and 2 held 41% and 30%
     (`spec-gaps/t9_sim`, rerun in `review/numbers/t9_dump`). Measured separations under the
     proposal: 22-34 dB on the total and 34-39 dB on partial 2 on the two plates (41 dB on
     the M2 board, `review/numbers/t9_abs`), so margins of only 2-14 dB over the 20 dB
     threshold (about 2 dB on the plate stand-in, at velocities 112 and 127) and 4-9 dB over
     the 30 dB one (11 dB on the M2 board).
   - Amended 2026-12-23 (minor, approved under the owner's permission of that day): 20 dB for
     partial 2 as well. The 30 dB came from a faster damper than the one of B8-B10; measured
     23.9 dB.

5. **Two-axis bridge model (decision 4).**
   - Proposal: the horizontal degree of freedom couples by rocking through the board modes
     (4.2), lever arms 29.5 mm (treble) and 54.5 mm (bass) with $s_r = 1$ as placeholders
     recalibrated at M10 with FEM modes that include the bridge;
     `horizontal_admittance_factor` retired for the piano; `polarization_detune_cents`
     default 0.0, kept as a termination-asymmetry control; `horizontal_fraction` signed in
     $[-1, 1]$ with an odd tilt map, default +0.05.
   - Decision: approve, or choose a local horizontal element per segment instead: on each
     $h_k$ a dashpot $R/0.1$ with a small mass and a soft spring, not coupled to the board
     modes, tilted by an angle $\beta$ that must be nonzero to avoid the dark mode (it keeps the board-coupled system at 16 rows, since each horizontal element is local; on the draft geometry C4's aftersound sits at −71 to −60 dB for
     $\beta$ = 5-20°, against −40 dB with rocking, which gives −33.5 dB on the corrected
     stand-in; `bridge-hb/eig_polarization`, not rerun on the corrected stand-in). Section
     4.4 describes it.
   - Why it matters: rocking removes the exact dark mode on every key without a detune and
     is passive by construction, for +0.9-2.0 µs per sample (estimate). On the placeholder
     stand-in the audible two-stage decay appears on about half the keys (43 of 88 above
     −60 dB) and not from E6 up: a calibration target for M10, not a reason for a detune.

6. **High-band element (decision 5).** Item by item:
   - (a) the default $R_v = 4M/n$ from the board's own modal density, which departs from
     decision 5's formula $8\sqrt{D\rho h}$: on today's stand-in 377 kg/s, against 464 kg/s
     from that formula with $D_L$ (428 kg/s in its orthotropic form); on a bare 9 mm plate
     199 against 407 kg/s (5.1). The stand-in value moves when step I5 retunes it to 200-300
     modes;
   - (b) instead of decision 5's bare resistance, a Kelvin-Voigt element per segment and
     axis (a resistance $R$ in parallel with a spring $k_c$, crossover at $f_N$, plus a mass
     $m_c$ sized at the warped 16 kHz): a bare dashpot in series gives 1.86-1.97 times the
     in-band $\mathrm{Re}\,Y$, and in parallel it overdamps every board mode 5-53× (5.2, at
     428 kg/s);
   - (c) for synthetic elements only, the bilinear design instead of pole matching: target
     poles at the bilinear images of the element's continuous poles, so $R$, $k_c$ and $m_c$
     are exact and the poles are frequency-warped (with (b)'s warped $m_c$, pole matching
     would realize 0.50, 0.60 and 0.93 $R$ at 44.1, 48 and 96 kHz; the 0.78-0.94 $R$ of
     `bridge-hb/kv_design_check` is for the drafted unwarped $m_c$). It departs from
     DESIGN.md's "per-mode pole matching" (L71) and from ADR-0001 2.3; board, string and
     case modes keep pole matching;
   - (d) $R_h = R_v/\kappa_{hb}$ (904 kg/s treble, 265 kg/s bass) rather than DESIGN.md's
     factor 0.1 (3770 kg/s): C7's first horizontal partial then decays in 1.03 s instead of
     2.58 s;
   - (e) the FDN driven by $\sqrt R\,\bar v$ high-passed at $f_N$, with the in-band part
     booked as heat. This departs from decision 5's letter ("whose absorbed power drives
     the FDN"): the element absorbs some in-band power (median 4.3% vertical and 20.8%
     horizontal of the fundamental's bridge loss over the 70 keys with $f_1 < f_N$, up to
     56% and 77%, on the draft stand-in at 428 kg/s with $m_c$ unwarped,
     `verify-energy/r2/b2`; somewhat more at 377 kg/s, estimate; recomputed at step I5),
     which should not ring on at the high band's decay.
   - Why it matters: without the element, treble partials above $f_N$ ring 9-18 times too
     long; with it, 0.68-1.43 times the landing-point reference (5.6; F#6's and F#7's
     partials give 9.1-12.1 times without and 0.68-1.30 times with the element: the element
     shortens F#7's below the reference).

7. **Board-case coupling at the rim (DESIGN.md L229).**
   - Proposal: in M3 the case bank radiates action noise and is not coupled to the board;
     the rim coupling is designed in its own ADR with the FEM board at M10.
   - Decision: defer, or design and build it in M3.
   - Why it matters: a fixed-edge board has zero mode weights at its rim, so coupling needs
     rim boundary degrees of freedom on the board. The rigid-body shapes $\{1, x, y\}$ are
     exact static constraint modes of a plate ($K_{bb} = 0$), but they make the board a
     Craig-Bampton component that hosts strings and is itself attached: an extension of
     ADR-0001 3.4 and of the junction contract (CLAUDE.md: ask first), with three more rows
     (35). On a simply supported stand-in the rim does not move, so M3 would gain little
     for that change.

8. **Top-octave sub-stepping parameters.** *Decided: 1 dB, kept flexible (section 11).*
   - Proposal: $e_\text{tol}$ = 1 dB with integer $K \le 8$ (24 keys at 48 kHz, 6.7); hammer
     width (ADR-0001 9.17) added in M3 as a per-key table column with placeholder widths,
     before the selection table is generated; the worst-block risk accepted for now and
     measured by `BM_TopChordFF` at step A6.
   - Decision: $e_\text{tol}$ (1 dB, or 0.5 dB with $K$ up to 6-7 and about 30 keys);
     hammer width in M3 or not; the worst-block risk. The scheme itself, with 6.10's
     amendment to ADR-0001 §1, is Q12.
   - Why it matters: $e_\text{tol}$ sets the cost and how many keys take the second code
     path. Hammer width multiplies mode $n$ by $\operatorname{sinc}(n\pi b/2L)$ (C7's sixth
     mode: −1.9 dB for 1 cm, −8.9 dB for 2 cm), which lowers exactly the errors the table
     measures. Five simultaneous in-range ff strikes add 36-64% of a 128-sample block
     (estimate), on top of an already high load (Q2).

9. **M3 scope adjustments.**
   - (a) Pull the safety limiter (DESIGN.md L282, built with M5's output stage) into M3, in
     `core/output`: identity below −1 dBFS, smooth saturation up to 0 dBFS, no lookahead
     (L283). Without it, ff chords in Live can exceed 0 dBFS at M3.
   - (b) Assign piano-string tension modulation (L169-171; L441, "ff starts sharp and
     settles"), which no milestone names, to M4, which builds the Tier-B machinery it needs.
     Not in M3.
   - Decision: yes or no to each.

10. **Plugin identity (B30).** No longer a question: you decided on placeholders (1.3). It
    is in the unresolved list below.

11. **Chord contact solve (B6; amends ADR-0001 5.4).** *Decided: the alternative (section 11).*
    - Proposal: a joint Newton per key (5.4's rules unchanged inside a key, at most 3
      contacts); cross-key terms, about $2\cdot10^{-8}$ of the diagonal (estimate), taken
      from the previous iterate; one joint-residual check across keys; a miss counts as a
      Newton failure.
    - Decision: approve, or keep one joint Newton over all active contacts. That
      alternative solves up to 30 live contacts jointly in a 10-key ff chord, at a cost per
      iteration growing as $C^3$ (spec map B6); ADR-0001 9.23 measured worst steps of 254 µs
      at 32 contacts on its failing light-body scene (the fallback path).
    - Why it matters: it changes the solver you accepted (ADR-0001 §10, questions 18-21 and
      23), and it stays unmeasured until step A5 (`BM_PianoChordFF`, T3 on 10- and 20-key ff
      chords, where T3 allows no failures).

12. **Top-octave sub-stepping scheme (decision 6; amends ADR-0001 §1, and for sub-stepped
    keys 5.4, §6, §7 and §8's hold).**
    - Proposal: the scheme of 6.2-6.6 and the amendment text of 6.10. Held step-mean flow
      with an impulsive node jump, rather than the held effort or interpolated flow of 6.11.
      With a live or closable contact, up to $P_\text{max} = 4$ passes per host step, each
      solving every sub-step's contacts by 5.4's rules at step $\tau$ with the key's own
      admittances, then the host step with those forces frozen and its host-rate contacts
      re-solved. A step that still misses is committed with the superposed motion and
      counted as a Newton failure. The worst case per host sample becomes $P_\text{max}$
      host solves, $P_\text{max}K$ times 5.4's law-evaluation bound per sub-stepped contact
      and $P_\text{max}$ times it per host-rate contact (6.10).
    - Decision: approve the scheme and 6.10's amendment, or keep these keys at the host rate
      (6.1's errors remain). Its parameters are Q8.
    - Why it matters: decision 6 says you approve this change to ADR-0001 §1's port contract
      before it is built, and CLAUDE.md asks first for any port-contract change. With passes
      the host solves a step up to $P_\text{max}$ times, so ADR-0001 §6 repeats its step 3
      per pass. Measured: no failed step in 48 stress configurations, at most 3 passes,
      per-step balance $\le 1.9\cdot10^{-11}$ (6.5); at $K = 1$ the scheme is ADR-0001's step
      to $1.2\cdot10^{-13}$ (6.2).

13. **Hammer return of sub-stepped keys (6.8, B20).**
    - Proposal: in M3 no hammer-return contact with the case for sub-stepped keys; they keep
      today's backcheck (`string_key.hpp:371-377`), which discards the hammer's energy (B20).
      That contact is another multirate interface (held flow and no jump: a rigid hammer has
      no light modal end), outside 6.10's amended contract and not yet designed. It comes
      back to you as an amendment to ADR-0001 §1 before it is built.
    - Decision: agree, or ask for that amendment within M3.
    - Why it matters: it would be a second change to the port contract (CLAUDE.md: ask
      first).

**Unresolved, but needing no decision from you** (each is closed at the step named, where one is named):

- The assembled piano's cost: section 2 measures the strings and the two-axis proxies, but
  contacts, dampers, the FDN and sub-stepping are estimates until steps A5-A8 measure them.
- T-S2, the monolithic check of the rest model, has not been run on this model (step A4).
- The "can close within the step" predicate (6.6) is not yet designed (step A6).
- The $\kappa_h$ table (4.2), the connection comparison (5.2), the crossover medians (5.3) and
  the in-band shares (5.5) were computed with the draft's geometry and 428 kg/s; they are
  recomputed on the corrected stand-in, whose mode count (182 below 1.5 kHz) must also be
  brought into DESIGN.md's 200-300 (step I5). Done at step I5 (merged as 684b938): 227
  modes on a 2.1 x 1.45 m plate, $R$ = 379 kg/s. The recomputed values are in PROGRESS.md
  (board stand-in) and supersede the draft values in those four places and in 5.7 (total
  delay 7763 samples at 48 kHz). The signs of $\rho$ behind 4.3 and 4.4 are rerun in the
  stand-in's frame at step A1. Since 2026-12-23 the plate is seven times as stiff (B18's note):
  81 modes, $R = 4M/n$ = 1002.5 kg/s (the piano's elements take three times that, 5.3), total
  delay 2934 samples at 48 kHz; `bdsmtools.fem.standin_tables` prints the four tables for it.
- JUCE 9's API details (8.1) are checked at step I1.
- Plugin identity (B30): placeholders, as you decided (1.3), marked as such in one CMake
  file. When you choose: product name, manufacturer name, the four-character AU manufacturer
  code (not all lowercase) and subtype, and the bundle ID; a unit test then pins them. They
  are permanent once released: hosts key saved sets and automation on them, and the VST3
  class IDs derive from them.
- The evidence lives in `artifacts/m3-design/`, which git ignores, so it exists only on the
  machine that ran it. Proposal:
  copy the scripts the tests will reuse into `tools/analysis/` when their steps are built.

---

## 11. Decisions (2026-12-05)

The user's answers to section 10, all given on 2026-12-05. Approving the ADR accepts
everything not listed there.

| Q | Decision |
| --- | --- |
| 1 | As proposed: strings sleep at absolute rest (3.3); ADR-0001 §8 item 1 is amended (1.4) |
| 2 | As proposed: (a) the strict gate is the default; (b) `sleep_tolerance_db`, off, for experiments once an error measure is designed; (c) the piano budgets are revised after step A8 measures the assembled piano, and until then the piano part of T19 reports against them and gates regressions |
| 3 | As proposed: the dashpot damper, Tier B per control tick with the lift at the note-on sample, and the placeholder table and pedal defaults. Its cost is measured at step A3; if it breaks the budget, the per-mode loss from C4 up (where its error is under 6%) with the dashpot in the bass comes back to the user. Addendum (2026-12-06, your answer): the damper port's span-averaged weights are warp-compensated by default, $\sqrt{1 + (T\Omega_n/2)^2}$ per mode, which brings partials 1-12 within 0.21% in $T_{60}$ (plain span weights: up to 187% at C6). Decision (2026-12-06, your answer): physical dampers on every damped key whatever they cost, for accuracy and flexibility, with no idealized assumption; the per-mode loss and the per-register mix are withdrawn, and the work goes into making the dashpot faster. Amended 2026-12-23 (your decision): felts of real length, which resist the string along their whole length (question 3's note). DESIGN.md L213-216, L461 and T9 (question 4) amended. Amended 2026-12-23 by ADR-0016 (your answer): the dashpot acts on its string's modes only and leaves the bridge's matrix alone |
| 4 | As proposed, after an explanation: T9's damped half becomes "with C3 damped, at least 20 dB below the held-C3 run, and C3's partial 2 at least 30 dB below the held run's" (amends DESIGN.md L568); the thresholds are re-measured with the damper of Q3 at step A7 (done, and partial 2's amended: question 4's note of 2026-12-23) |
| 5 | As proposed: the rocking model, detune 0.0, signed hammer tilt |
| 6 | As proposed: (a)-(e), every value a parameter. Decision (2026-12-06, your answer): the board's full modal set up to the top of the audio band replaces the high-band elements and the FDN (built in A1, I6 and their wiring), for accuracy, with no statistical stand-in; the design and its cost go into ADR-0003, and DESIGN.md's soundboard text says so |
| 7 | As proposed: deferred to M10 |
| 8 | 1 dB with integer $K \le 8$ for now, and kept flexible: $e_\text{tol}$ is a parameter and the selection table is regenerated from the measured $e(K)$, so a smaller tolerance later is a data change. Hammer width in M3; the worst-block risk measured at step A6 |
| 9 | As proposed: (a) the safety limiter in M3, in `core/output`; (b) piano-string tension modulation in M4 |
| 10 | Settled earlier: placeholders until the user chooses (1.3) |
| 11 | **The alternative:** one joint Newton over all active contacts, as accepted in ADR-0001 5.4, chosen for accuracy. The per-key solve of 8.3 B6 is withdrawn; table 1.4's row for ADR-0001 5.4 now covers only the sub-stepped keys' passes (Q12). Amended 2026-12-23 by ADR-0016 (your answer): once a touch stays in its string for the sample in which it acts, there is nothing left to solve jointly, and each key solves its own contacts, exactly |
| 12 | As proposed: the sub-stepping scheme of 6.2-6.6 and the amendment text of 6.10 to ADR-0001 §1 |
| 13 | As proposed: no hammer-return contact for sub-stepped keys in M3 (today's backcheck); the interface comes back for approval before it is built |
| — | ADR-0001 5.4's note on the freeze LCP now names the builds without FMA (housekeeping, approved) |

## Appendix: evidence by section

All paths are relative to `artifacts/m3-design/` (see the header). Python ran as
`uv run python <script>` from the repository; C++ probes were built with Apple clang 21
against the repository headers.

| Section | Files |
| --- | --- |
| 1, 8 | `spec_map.md`; `spec-gaps/s1_mode_counts.py`, `s2_board.py`, `s3_damper.py`, `s4_contact.py`, `s5_aliasing.py`, `s6_estimates.py`, `t9_sim.cpp`, `ctl_cost.cpp` |
| 3 | `string-sleep/` (`cbsleep.py`, `e1`-`e8` with outputs); verification `verify-energy/r2/` (`r2lib.py`, `s1`-`s5`) |
| 4, 5 | `bridge-hb/` (`standin.py`, `eigsys.py`, `m2_anchor`, `eig_polarization`, `u3_matrix`, `tensor_and_highband`, `segment_vs_point`, `kv_design_check`, `t9_linear`, `cost_probe.cpp`, `board32_probe.cpp`, `host_opt_probe.cpp`); verification `verify-energy/r2/` (`b1`-`b6`); corrected sweep and treble table `adr0002-final/a1_resistance_and_sweep`, `a2_treble` (identical to `adr0002/`) |
| 6 | `multirate-A/` (`t0`-`t17`), `multirate-B/` (`mrlib.py`, `experiment.py`, `pss2.py`, `diagnostics.py`, `constants.py`, `sweep_*`); judgement `verify-multirate/` (`syn.py`, `v1`-`v9`, reruns) |
| 7 | `bench/compare.py`, `scripts/ci_local.sh`, `.github/workflows/ci.yml` in the repository |
| Review | `review/numbers/` (`budget_check`, `damper_table_check`, `dashpot_typical`, `kv_warped_polematch`, `relaxed_gate_check`, `t9_abs.cpp`, `t9_dump*`, `t9_rerun`): the reviewers' reruns behind the corrections in 3.9, 5.4 and Q2-Q4, Q6 |
