# Bounded Dissipative Solver and Modeler (BDSM) — Design & Claude Code Brief

Nov 29, 2026 · @Alberto Serrano-Calva

## How to use this brief

This doc is the source of truth for one physical-modeling engine that plays a prepared grand piano, a drum kit and wind instruments, with live MIDI, automation and external audio as an exciter. Hand it to Claude Code in four steps:

1. Create an empty git repo. Export this doc as Markdown and save it as `docs/DESIGN.md`.
2. Copy the CLAUDE.md block at the end of this doc into `CLAUDE.md` at the repo root.
3. Start Claude Code in the repo and paste the kickoff prompt below.
4. Review at each milestone stop: listen to the renders in `artifacts/` and answer the open questions in `PROGRESS.md`.

### Kickoff prompt

```text
You are implementing a physical-modeling instrument engine and its plugins.
docs/DESIGN.md is the source of truth; CLAUDE.md holds the working rules.
Read both completely before writing code.

Scope of this session: milestones M0, M1 and M2 only (DESIGN.md, "Milestones").

Step 1 - before any code, write docs/adr/0001-numerical-core.md:
- restate the port contract (effort/flow, flow_free, Y0) in your own words;
- derive the per-mode update for the pole-matched bilinear discretization,
  including flow_free and the instantaneous admittance y0 of a mode seen at a port;
- derive the Craig-Bampton string-to-bridge coupling (fixed-interface modes plus
  the static constraint mode) and the per-sample solve for strings on one bridge segment;
- derive the discrete-gradient Hunt-Crossley contact and its Newton solve,
  nested with the linear cluster solve;
- list every question or disagreement with DESIGN.md. Do not silently deviate.

Step 2 - implement M0, M1 and M2 with the tests their "definition of done" lists.
Keep CI green. Commit in small steps.

Step 3 - stop after M2. Update PROGRESS.md with what was built, test results,
benchmark numbers, open questions, and the paths of these renders in artifacts/:
- velocity ladder (MIDI velocity 10, 30, 50, 70, 90, 110, 127) on A0, C4 and C7:
  single string with hammer and one bridge segment;
- the same C4 ladder loudness-normalized, with spectrogram PNGs.
Then wait for my review.
```

## Product summary

One modal physics engine (`bdsm`) drives three instrument assemblies and an effect, all built from the same parts: resonators with ports, exciters, and junctions solved every sample. Nothing is sample playback; every sound is computed from physical parameters.

**Goals**

- Prepared grand piano: string tension and stiffness, soundboard wood type, lid open or closed, objects placed on any string, full pedals.
- Percussion: kick, snare, toms, hi-hat, crash, ride and china cymbals, mallet percussion, hand drums.
- Winds: single and double reeds, flutes and flue pipes, brass, pipe organ, and an 8-voice poly mode in the spirit of [Erica Synths Steampipe](https://www.ericasynths.lv/shop/synthesizers/steampipe).
- Resonator mode: any assembly can take sidechain audio as its exciter.
- Live play from MIDI and MPE; host automation and internal modulation of any parameter.
- Dynamics come from physics: velocity sets one physical input, and nonlinearities make loud notes sound different, not just louder.
- The DSP core also builds for a Cortex-M7 eurorack module (single-voice assemblies).

**Non-goals for v1**

- Sample playback, convolution with recorded instruments, learned timbre models.
- AAX, iOS/AUv3, and Linux plugin distribution (Linux builds and tests run in CI only).
- Room reverb beyond an optional simple feedback delay network.
- A custom UI before M11; generic editors until then.

**Settled decisions (change only through an approved ADR)**

| Area | Decision |
| --- | --- |
| Synthesis method | Modal: every resonator is a bank of damped second-order modes. No waveguides or finite-difference grids in the core |
| Interaction model | Ports exchange effort and flow (force and velocity, or pressure and volume flow). Every coupling is a junction solved each sample, with no unit delay inside a cluster. On the full soundboard played live the junction of strings and board is solved for 32 samples at once, with no delay either (ADR-0021). A travel time that the physics has, of sound between bodies or along a jet, is not such a delay; it is as long as the way it stands for (ADR-0015) |
| Mode discretization | Bilinear transform with per-mode pole matching, so every port stays passive and every mode's frequency and decay are exact. Each mode's level is set at plan time by an anchor, a gain that leaves its poles bit for bit, chosen by where its role drives it (ADR-0005): the ports that drive modes at their resonances (the dampers', the hammers', the strings' coupling to the bridge, the board's ports) and the board's mics have their weights compensated for the frequency warping, the modes keeping their modal mass; the stretch force has weights of its own (ADR-0006); modes driven far below resonance through an internal coupling take a corrected mass, with the exact static stiffness (the strings' own motion along, whose end moves with the bridge, takes factors on its weights instead: ADR-0009). A bank's port spring also carries its kept modes' static correction, projected to stay passive: the ports' static compliance is exact wherever the projection does not bind, and the plan reports the residual. Synthetic, non-modal elements (ADR-0002's high-band elements while they remain), and heavily damped physical elements with two real poles built from M6 on, use the bilinear design without pole matching instead: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6; ADR-0005). The port springs are carried by modes just below 0.45 of the sample rate that fall by 60 dB in 10 ms, because a bilinear spring would ring at half the sample rate (ADR-0012). The M2 lumped board keeps pole matching (ADR-0001 2.3). Tables whose modes overlap, a wind's bore, have all their levels fitted together (ADR-0015) |
| Boundary coupling | Craig-Bampton: fixed-interface modes plus static constraint modes |
| Nonlinear contacts | Hunt-Crossley law in discrete-gradient form, solved by Newton, above some thirty contacts on one body group by group to the same tolerance (ADR-0015); energy quadratisation (SAV) only as a later optimization |
| Runtime structure | JSON scene graph, compiled off the audio thread into a flat execution plan, swapped in atomically |
| Languages | Core: C++20 with no dependencies and no JUCE. Tools: Python 3.12 through pybind11 |
| Plugin framework | JUCE 9 through CMake (9.0.6 at M3), under its AGPLv3 option: VST3, AU, Standalone. CLAP later |
| Precision | double in the audio path and for coefficient math and tests; a float configuration is kept compiling and tested as a non-default option; the Cortex-M7 build's precision is chosen for that target when it is measured, double preferred for consistency (decided 2026-12-07, ADR-0003) |
| Units | SI everywhere inside the core |

## Engine architecture

Heavy physics runs offline or on a background thread; the audio thread only runs a compiled plan.

```text
Off the audio thread
  Python tools (FEM, bore impedance, calibration -> .bdsmt tables)
    -> Scene graph (JSON: assembly, objects, params; tables referenced by hash)
    -> Compiler (background: flat arrays, junction matrices, atomic swap)
       == plan swap ==>
Audio thread (compiled plan, solved every sample)
  Control and sidechain (MIDI, MPE, host params, mod matrix, sidechain audio)
    -> Exciters (hammer, stick, hand, brush, reed, lips, jet, bow, audio)
    <-> Junction solver (all port efforts within the sample; Newton on active contacts)
    <-> Resonators via ports (modal banks: strings, heads, plates, bars, bores, board)
    -> Radiation and mics (bridge forces filtered by each mic's transfers; lid, rim, floor, travel time, air absorption)
    -> Outputs (stereo and multi-outs; safety limiter)
```

Each sample, resonators predict their free flows, the junction solver sets every port effort within the same sample, and the efforts are applied. Exciters feed efforts into the solver; the output stage takes the ports' forces, or the modes' motion, to the mics. Bodies that nothing but their boundary touches, most strings and the simplified board, predict 16 samples at once and take in the 16 samples' efforts afterwards; what those efforts cause within the block comes from short tables (ADR-0017). The coupled system is solved in every sample all the same.

## Numerical core contract

Every instrument is a network of linear modal resonators joined at ports and driven by exciters, solved each sample in three phases: free response, junction solve within the sample, apply. Get this layer right first; every assembly is only data on top of it.

**Vocabulary**

- **Resonator**: a bank of modes. Strings, membranes, plates, bars, bores, air cavities, the soundboard and the case are all resonators.
- **Port**: a point or weighted region of a resonator where it exchanges effort e and flow f. Mechanical ports use force \[N\] and velocity \[m/s\]; acoustic ports use pressure \[Pa\] and volume flow \[m^3/s\]. The port of an air bank takes a volume flow as its push and answers with a pressure (ADR-0008).
- **Exciter**: a stateful element that turns port flows, its own state and control inputs into efforts (hammer, mallet, hand, brush, bow, reed, lips, jet, audio injection).
- **Junction**: a constraint between ports: rigid, spring-damper, air joint (a body's flow enters an air bank, whose pressure acts on the body; lossless; ADR-0008), or nonlinear: gap contact, valve, quadratic resistance, friction, moving wall (ADR-0015). Linear junctions are precomputed; nonlinear ones are solved per sample.
- **Cluster**: a set of ports linked by junctions and solved together.
- **Plan**: the compiled, immutable execution form of a scene.

**Mode model**

Each mode n of a resonator obeys the equation below, and a port's flow is the weighted sum of modal velocities, f\_p = sum over n of w\_pn times dq\_n/dt.

```latex
\ddot q_n + 2\sigma_n \dot q_n + \omega_n^2 q_n = \frac{1}{m_n}\sum_p w_{pn}\, e_p
```

- w\_pn is the mode shape at the port: sin(n pi x / L) for a point on a string, J\_m(j\_mn r / a) cos(m theta) for a point on a membrane, the shape's area integral for a volume port.
- m\_n is the modal mass for the chosen shape normalization; the offline tools write it into every mode table. A static-anchored mode runs with m'\_n = m\_n omega\_n^2 / Omega\_n^2, computed at plan time; the table keeps m\_n (ADR-0005). The strings' partials along themselves run with m\_n (ADR-0009).
- State is stored as physical (q, dq/dt) per mode, never as direct-form filter memories, so retuning and energy are well defined. A string under a resting damper is kept by the modes that string and damper have together; place and speed of each free mode follow from them by a table and the bridge's speed (ADR-0017). A mode whose mass changes while it rings keeps its place q and its momentum m dq/dt (ADR-0014).

**Discretization (fixed)**

- Trapezoidal (bilinear) rule per mode, with pole matching: choose the continuous parameters so the discrete poles land exactly on exp((-sigma\_n +/- i omega\_dn) T). Frequency and decay are exact. Away from its poles a pole-matched mode is warped (x\_n = omega\_n T / 2): with its modal mass and plain weights its static stiffness is (tan x\_n / x\_n)^2 times the physical one and its conductance at resonance cos^2 x\_n times (in the lossless limit; x 2.74 and 0.25 for a 16 kHz mode at 48 kHz); far above resonance its mass line is exact only relative to a trapezoidal mass. The poles depend on neither the mass nor the weights, so each mode's level is set at plan time, at no run-time cost, by the exactness anchor of its role, a gain that leaves the poles bit for bit (ADR-0005):
  - resonance, at the ports that drive modes at their resonances (the dampers' ports, decided 2026-12-06; the strings' coupling to the bridge, and the board's ports and mics for its modes up to 16 kHz, ADR-0004 Q9 and Q10): the modal mass; each port weight and each mic velocity weight multiplied by sqrt(1 + (T Omega\_n / 2)^2), Omega\_n the mapped frequency the pole design realizes, sqrt(stiffness / mass) (1 / cos x\_n in the lossless limit); each weight read through an acceleration (a string's coupling to its bridge, a mic's acceleration term) multiplied by x\_dn / sin x\_dn, x\_dn = omega\_dn T / 2 = pi f\_dn / fs from the damped frequency f\_dn the table stores (ADR-0004's x\_n), fs for a string the rate of its bridge, also where the string runs in small steps (2026-12-23). Conductance, power and velocity at resonance are exact in the lossless limit; with loss the peak conductance is sigma\_n T / tanh(sigma\_n T) times the continuous one (1 + 2.7e-4 at 0.45 fs for loss factor 0.02). The hammer's contact port takes it too, with x\_n at the rate of its contact steps (ADR-0006). The stretch force's weights are kappa'\_n = kappa\_n tan x\_n / (x\_n cos^2 x\_n), x\_n at the rate at which the force acts, so that every partial's pitch follows the tension as the string's does. Held over the K sub-steps of a ringing sub-stepped string: kappa\_n (tan x\_s / x\_s)^2 2 x\_n / sin 2 x\_n, x\_s = x\_n / K;
  - static (modes driven far below resonance through an internal coupling: the strings' longitudinal modes, the plates' in-plane modes of the nonlinear core; and at its ports the full board's modes above 16 kHz, where no string has a partial, their mic weights making up for the level at resonance: 2026-12-23, ADR-0004 Q10): the mass m'\_n = m\_n omega\_n^2 / Omega\_n^2 (Omega\_n the mapped frequency the pole design realizes, omega\_n^2 = omega\_dn^2 + sigma\_n^2). The poles stay exact, bit for bit, and the static stiffness is the physical one for any damping; the energy uses m'\_n and the physical stiffness. For the strings' partials along themselves, whose end moves with the bridge, the anchor is not a corrected mass but a factor Omega\_n / omega\_n on the weight through which the stretch drives them. Their mass stays, and their coupling to the end takes x\_dn / sin x\_dn like every string's (ADR-0009).

  - together (tables whose modes overlap: a wind's bore): all levels, a resistance and an inertance fitted once to the table, none negative, the static part held, the poles bit for bit (ADR-0015). For a bore with many openings these two are small tables between its ports (ADR-0019).

  Synthetic, non-modal elements, and heavily damped physical elements with two real poles (overdamped) built from M6 on, take the bilinear design without pole matching instead, which is not an anchor: their resistance, spring and mass are exact and their poles frequency-warped (ADR-0002, question 6; ADR-0005). For such a physical element T1 covers each real pole with abs(s) T / 2 up to 0.17, whose decay the bilinear design keeps within 1%. A physical element with an underdamped resonance, however damped, keeps pole matching with its role's anchor. The M2 lumped board keeps pole matching (ADR-0001 2.3).

  A bank whose ports carry a spring (ADR-0004's residual compliance on the board's tables; a cavity bank where the air ADR adds one) puts into it the omitted modes' compliance plus the kept modes' static correction, the physical static compliance minus the discrete one, projected onto its positive semidefinite part at plan time so that it stays passive: the ports' static compliance is exact wherever the projection does not bind, and the plan reports the residual. A bank driven below resonance through ports carries its static part the same way. A Craig-Bampton component's static part at its boundary is exact through its constraint mode. A mode table names each mode's role. A board table that names none is resonance-anchored up to 16 kHz and static-anchored above (ADR-0004 Q10); any other table that names none keeps the modal mass and plain weights. Tables are tested by mobility at their anchors, not only by their poles.
- Why: the bilinear transform keeps every port admittance positive-real. Passive parts joined by lossless or dissipative junctions cannot go unstable. Impulse-invariant and zero-order-hold modes lose that guarantee once interconnected.
- Each mode exposes per step its free-response velocity and its instantaneous admittance y0\_n: the change in end-of-step velocity per unit effort applied during the step.

**Port contract (every port, every step)**

- `flow_free(p)`: the flow at the end of the step if no new effort is applied.
- A linear body may also answer for a block of B samples: `flow_free` for each of the next B samples, and lag tables, what a unit push at one port does at another r samples later. Both forms give the same step (ADR-0017).
- `Y0(p, q)` = sum over n of w\_pn w\_qn y0\_n: instantaneous admittance between ports p and q of the same resonator (p = q is the driving point). Constant while a plan runs wherever bodies are coupled; at a string's own ports, hammer and damper, it follows the string's pitch at control ticks (ADR-0014), except in small clusters that are solved anew in every sample, and at a contact that moves, which takes its compression from displacements (ADR-0015).
- A resonator with a global nonlinearity (a loud string) adds to its flows a part that is not affine in the efforts. Its `Y0` stays the constant one. The rest enters the solve as a known term and is asked again until the energy it leaves out is under the step's tolerance (ADR-0006).
- `apply(p, e)`: adds effort e to every mode through w\_pn.
- `energy()`: kinetic plus potential energy, exact in double builds.

**Per-sample schedule**

1. Exciters and injections read their smoothed control inputs.
2. Every awake resonator computes `flow_free` at its ports.
3. Each cluster solves all its port efforts within the sample. A felt or another soft contact that lies far from the boundary its component hangs on has port weights that keep its push inside the component for that sample: it does not feel the boundary's motion of the same sample, and on the sample's mean passes nothing on to it (ADR-0016). It is solved first, by Newton, with its own component and the junctions on it; the coupled system after it. Linear junctions go through precomputed matrices. Which contacts lie far enough, the plan tests, by the size of those weights and by how much they soften the component there; the others are solved together with the boundary. More than some thirty contacts on one body are solved group by group (ADR-0015). A loud string is asked for its answer again until the step is good (ADR-0006).
4. Efforts are applied, states advance, outputs are tapped.

In blocks (ADR-0017) steps 2 and 4 are done for 16 samples at once by the strings that nothing touches and by the simplified board. Step 3 stays in every sample. A key whose hammer is in play, and a string loud enough to stretch, go sample by sample.

No unit delays inside a cluster. Clusters that only air connects hear each other after the sound's travel time, by a fractional delay. What one loses to the air and what the other hears come from one element of air at its port, and the plan checks that this air is passive at every frequency (ADR-0015).

**Boundary ports (Craig-Bampton)**

- A port on a component boundary (string end at the bridge, membrane rim) sits on a node of the fixed-boundary modes, so its mode-shape weights would be zero. (A bore's modes are those with every opening shut. Its ends and holes are antinodes, so it needs no boundary mode; ADR-0019.)
- Use fixed-interface modes plus one static constraint mode per boundary degree of freedom; for a string that mode is the shape x/L.
- The constraint mode carries the boundary motion. The fixed-interface modes keep analytic frequencies and converge fast.

**Linear junctions**

- A cluster's solve is e = K times the constraint residual of the free flows, where K comes from the cluster's Y0 blocks and its constraint matrix.
- K belongs to the plan: it is computed off the audio thread, and no control tick changes it (ADR-0014), except in small systems that are solved anew in every sample (ADR-0015).
- Use Schur-complement and Woodbury forms wherever a block is diagonal or low rank.

**Nonlinear contacts**

- Law (Hunt-Crossley): F = k d^a + c d^a (dd/dt) for compression d > 0, else zero.
- Elastic part in discrete-gradient form (energy-conserving). Damping part evaluated so its dissipated power is never negative.
- Newton: warm start from the previous force, at most 6 iterations, relative tolerance 1e-9. On non-convergence keep the last iterate and count the event; tests require zero events.
- Active set: skip contacts that are open and cannot close within the step.
- Further laws: valve, quadratic resistance, friction, a prescribed moving wall (ADR-0015). A law that can have two solutions names the condition for one and the rule for its branch.

**Global nonlinearities (per resonator)**

- Stretch of strings and drumheads (every sample, ADR-0006): S = 1/2 sum kappa'\_n q\_n^2, for a string over both directions and with u\_b^2 / (2 L) for its bridge end; energy V = c S^2 / 2, and beyond a rise of the tension that the table sets (T0 for strings) a straight line; force -tau kappa'\_n (step-mean q\_n) with tau = (V(S+) - V(S)) / (S+ - S). It conserves energy exactly and has one solution (proved but for the sub-steps under a hammer). A string under 1e-4 T0^2 / c of energy steps without it.
- Uneven stretch of strings (every sample, ADR-0009). V = (EA - T0) L (p\_0^2 / 2 + b\_0 p\_0 + 1/2 sum (p\_k^2 / 2 + b\_k p\_k)), without the cap, on every string. p\_0 is half the mean squared slope of all partials (S / L), b\_0 the stretch of the string's end along itself, p\_k the cosine components of half the squared slope (quadratic forms in the partials below 8 kHz), b\_k those of the motion along. The sum runs over the string's partials along itself: those below 12 kHz, and the first one in any case if it lies below 18 kHz (3/8 fs if that is less, for the highest value a control can give it), both counted at the key's nominal string; from D#6 up there are none. Discrete gradient, solved in rounds until the energy the step is off by, which is known exactly, is under 1e-10 of the note's. Under small contact steps the uneven part is held over the sample. A string under ADR-0006's gate drops all of it; when it is loud again, after a retune and with a new plan the densities are formed anew from the partials' places, and the change of V is booked.
- A change of the rest tension by a control: mode frequencies are recomputed from the resonator's own dispersion relation at the new tension; the stiffness term does not scale with T. Update every 32 samples and interpolate coefficients per sample. With state carried over, slow changes conserve E/omega, as a slowly retensioned real string does.
- Plate geometric nonlinearity (cymbals, gongs): the same core, with tables of products of two bending modes instead of cosines (ADR-0009 section 8); spike M8.

**Energy audits**

- Every resonator and contact reports energy; every junction and exciter reports power. In double builds, E(k+1) - E(k) must equal input minus dissipated energy over the step to 1e-9 relative. On the full soundboard played live no block gains energy instead (ADR-0021, LF4).
- Release builds keep a cheap per-resonator energy estimate for sleep and wake and for the safety monitor.

**Sleep and wake**

- A resonator sleeps when its output contribution stays below the equivalent of -110 dBFS for 50 ms and its ports receive no effort.
- Any incoming effort above threshold wakes it. Sleeping resonators stay in their clusters with zero free flow, so plans never change on sleep.

## Piano assembly

A grand piano is 88 keys driving about 230-240 strings, all coupled to one soundboard through its bridge. There are two to choose from (ADR-0010): `grand_211`, with the strings of a Steinway B, and `grand_274`, a concert grand with its own strings and a computed body. A scene names which one it plays. Every item below is scene data and parameters, not piano-specific engine code.

**Strings**

- 1-3 unison strings per key from a per-key table: single in the lowest octave, pairs in the low tenor, triples above.
- Physical inputs per string: speaking length L, diameter d (core plus winding in the bass), density, Young's modulus E, tension T, the winding's diameter, the copper's bare length at either end and by how much it stiffens the core, the shear modulus and four loss constants.

```latex
f_n = n f_0 \sqrt{1 + B n^2}, \qquad f_0 = \frac{1}{2L}\sqrt{\frac{T}{\mu}}, \qquad B = \frac{\pi^3 E d^4}{64\, T L^2}
```

The engine uses the frequencies of the string as a thin rod: hinged Timoshenko, with the winding's rotary inertia (ADR-0006). With copper up to the pins they lie 33 cents below the formula at the 96th partial of A0. Where the copper of a wound string stops short of the pins the rod is solved in three parts: its high partials are sharper than that and pull less on the bridge (ADR-0006 4.1).

- Loss per mode: the sum of air drag, bending, thermoelastic, dislocation and winding losses and what the string's ends take, which grows with T0 / L (ADR-0006 section 3), from the string's geometry, its tension and four constants, calibrated at M10.
- Two polarizations per string. Vertical couples to the bridge strongly and decays fast; horizontal couples through its own port at the string's landing point (the bridge cap's motion in the board's plane, across the strings), which the bridge's rocking on the board ties to the board's modes, and decays slowly (ADR-0002, section 4). Hammer force goes 95% vertical, 5% horizontal (user control). Result: the double decay.
- Unison detuning 0-3 cents (user control). With bridge coupling this gives beating and the two-stage decay. Every key's strings have offsets of their own, some 1.4 cents apart, and each string its own stiffness, about 1.5% rms from its neighbors' (decided 2026-12-23): the same unison on every key would make all partials beat together, which sounds like a flanger.
- Modes: every partial below min(16 kHz, 0.45 fs), and one more per polarization that dies within 2 ms and keeps a touch in its string (ADR-0016). About 24.5k string modes in total (236 strings, two polarizations each). A plan may set a lower number for live playing (off by default).
- Controls: **Tension** (pitch follows the rod's law; B falls as 1/T), **Stiffness** (B only, pitch held), length, material (steel, copper-wound, gut, nylon, fantasy), per-register scaling.
- Partials along the string below 12 kHz, the first one up to 18 kHz (3/8 fs if that is less), 840 on A0 to D6, with losses of their own (ADR-0009). They make phantom partials and the wave that reaches the bridge first.

**Hammer**

- Mass per key from a table (11 g at A0 to 4.5 g at C8). Hunt-Crossley felt: exponent 2.5 up to E3, then rising to 3.5 at C8; loss 0.8 s/m; the whole hammer's force at 1 mm A0 50 N, C2 80, C3 100, C4 175, C5 350, C6 900, F#6 2,500, C7 5,000, C8 15,000, straight in the logarithm between them, shared by the key's strings. Up to F#6 the curve lies midway between a recorded Steinway B and a recorded Yamaha C5; above, it is lower than both, held by the contact time measured at C7 of a third piano. Each key deviates from it a little and for good (1% rms in mass, 5% in force, 0.3 mm in the place struck). M10 fits this law and a felt with a memory, F = Q0 (u^p + alpha d(u^p)/dt), to more recordings and keeps the one that leaves less over (ADR-0011).
- Voicing (`hammer_hardness`, 0.4 to 2.5, 1 by default): one factor on the force of all felts, or of one key's, read at each strike. 0.6 is the recorded Steinway, 1.6 the Yamaha. The numbers of small steps are the most that any of five voicings over this range asks for (ADR-0011).
- Strike position per key, with a user offset. By default about 1/8.5 of L in the bass, 1/8.6 at C4, and nearer the end in the treble, to 1/16 at C8 (decided 2026-12-23: at exactly 1/8 on every key, partials 8, 16 and 24 of every note are missing).
- Velocity to hammer speed: v = v\_min (v\_max / v\_min)^(vel / 127), default 0.5-6 m/s, user touch curve, CC88 high-resolution velocity.
- The hammer stays in contact until it rebounds by itself; there is no fixed pulse shape.
- Una corda (CC67): the hammer misses one string of each pair or triple and strikes a softer felt region (lower k); the strings it still strikes keep their share of the force (ADR-0011).

**Dampers and pedals**

- A damper is a physical felt dashpot on the string (ADR-0002, question 3): e\_d = -c f\_d at two points, interior ports with the same c: the one's weights are the string's mode shapes averaged over a felt as long as a real one, the other's what the average leaves of their root mean square (decided 2026-12-23), folded into the string's relation. Engaging it changes its string alone; the bridge's matrix stays (ADR-0016). The ports' weights are compensated for the bilinear rule's frequency warping, so every partial keeps its physical decay. Its strength c comes from the damper table; engagement ramps in over 30-100 ms on key release (release velocity sets the ramp) and changes at control ticks, and the lift at note-on lands on the note-on sample. Modes with a node near the felt ring on briefly, as on a real piano. Physical dampers on every damped key, whatever they cost (decided 2026-12-06): no per-mode-loss approximation.
- No dampers above about F6 (top 19 keys); per-model table.
- Sustain (CC64) is continuous: half-pedal scales the dampers' engagement with an adjustable bite point and width.
- Sostenuto (CC66) catches every damper lifted at least halfway when it is pressed, as a real sostenuto rod does; holding only the dampers of keys down is an option.
- Later: the short burst of damper-felt contact noise when all dampers lift.

**Bridge and soundboard**

- Each string's bridge end is a boundary port at its own landing point on the bridge, with three axes: vertical, horizontal across the string ($\hat h$), and along the string. The motion along is the bridge's height times the board's slope in the string's direction until the computed body's table (ADR-0010) gives it (ADR-0009). Every string holds it there with its stiffness EA / L, struck or not. The bridge is part of the board's modal body (an explicit beam on the stand-in; a body of its own in the finite-element board of ADR-0010), so each port's weights are the body's motion where the string presses on the cap (ADR-0004, ADR-0010). Each string's coupling to its port is compensated for the bilinear rule's frequency warping, as the dampers' ports are, so every partial keeps its physical loss to the bridge and its physical pull from it.
- Per sample the host system of the full board has three rows per string (708 for 236 strings, plus rim rows at M10), that of the simplified board three for each of its 16 segments, 48; that of the live board (ADR-0012) has one per shared point, about 140, and each string reads its port's motion from at most four of them and from its key's local modes. Played live, the full board has 176 points, and the system is solved once in 32 samples (ADR-0021). The live board has no row for the motion along the strings yet and plays with ADR-0006's strings until it has (ADR-0009). The full board played live has the motion along on 24 points more, if its plan asks for it, and loud strings are stretched there in a form made for playing (ADR-0009, 4.6). Its inverse belongs to the plan. Tensions and dampers leave it alone (ADR-0013, ADR-0016). Tension automation needs no recompile as long as every string's end keeps some mass: as a rule from two octaves below the plan's tensions to an octave above. Beyond that, and once the strings have come to rest 200 cents away, a new plan lands unheard.
- Soundboard: orthotropic plate modes from the FEM tool. Spruce defaults: E along the grain about 11 GPa, across about 0.8 GPa, density about 430 kg/m^3, thickness about 9 mm, ribs across the grain, loss factor 0.01-0.03. Until those tables come, the stand-in's plate takes seven times these stiffnesses at the same weight, because a plain rectangle with smeared ribs has too many modes and gives way too easily at the bridge (ADR-0012, question 6). Keep every mode up to the top of the audio band (0.45 fs; a few thousand at 48 kHz, as many as the board's modal density gives), each coupled to the strings at their landing points and radiating to the mics (decided 2026-12-06). The computed board's modes end at 21.6 kHz at every sample rate (ADR-0010). Board modes are Mindlin (thick-plate) modes until the finite-element tables of ADR-0010 replace them: first the board with its ribs and bridges, in M10 the rim, the case and the frame. The omitted modes' residual compliance, plus the kept modes' static correction projected to stay passive (ADR-0005), is added at every rate. The board's table carries its air: the modes of board and air together, one table per state of the lid from M4 on (ADR-0008). The mics' weights come from the near-field Rayleigh integral at the mic positions (ADR-0004) until M4; from M4 on the mics hear the board through the filters of ADR-0007. Port and mic weights are compensated for the bilinear rule's frequency warping; above 16 kHz, where no string has a partial, a mode is exact at rest at the ports instead (ADR-0004 Q10).
- Above about 1.5 kHz the modes overlap (each mode's bandwidth exceeds the spacing to the next), but every one is still carried as a mode: the board's own modes, not a statistical stand-in, load the bridge and radiate, so the high band keeps the board's real spatial coupling. Decided 2026-12-06, replacing ADR-0002 question 6's high-band elements and feedback delay network; the design and its cost are in ADR-0004. The full board is the reference, and offline renders use it by default. For live playing the plugin has two lighter boards, and the player chooses (ADR-0012): the live board, which keeps the full board's modes up to 10 kHz and carries the bridge's motion by about 140 shared points, with a few broad modes per key above, an approximation made for live playing, used offline only when asked for by name; and the simplified board (16 bridge segments, high-band elements and feedback delay network), for machines with fewer than eight performance cores and for projects that need their cores for other tracks. New projects start with the simplified board. Since ADR-0021 there is a third choice, at 44.1 and 48 kHz: the full board in blocks of 32 samples, its modes to 16.2 kHz and a spring for those above, with a difference from the exact step that lies 45 to 54 dB below the sound. From M4 the mics hear the full board through ADR-0007's filters whichever board carries the strings, and the simplified board's delay network is no longer mixed into the output.
- Note of 2026-12-25 (approved under the owner's permission of 2026-12-23 for minor changes): the live board needs 128 shared points, not about 140. What the bridge does between them, and what a band of modes does between its own points, is no longer read from a smooth curve but by weights fitted to the board's modes (ADR-0012, note at the end of 3.2).
- Note of 2026-12-26 (the owner's decision, ADR-0010, question 2): the computed board scaled to the Steinway B is `grand_211`'s soundboard, offline and live, in the place of the stand-in's plate. The plate stays as a test case.
- Wood type: precomputed tables per material (Sitka spruce, European spruce, maple, mahogany, aluminum, glass, carbon fiber) and a morph control that runs through versions prepared between neighboring tables (ADR-0014).

**Case and action noise**

- A small modal case resonator (rim, keybed, frame; 50-100 modes) couples to the board at the rim.
- Key bottoming, hammer return and pedal mechanics are Hunt-Crossley impacts into the case, scaled by velocity. They are physics, not samples. The key lands later than the hammer is thrown by 12 ms log2(2 m/s / v), at least 0 and at most 20 ms (ADR-0011).

**Lid and mics**

From M4 on (ADR-0007; until then two mics with a pair of weights per mode, ADR-0004):

- A mic reads the air's pressure and velocity at its place; its pattern and direction are mixtures of these four signals, its kind two curves over frequency. Eight mono mics, linked as four pairs, of eight kinds.
- The mics hear the board through transfers from every string's landing place on the bridge, computed off the audio thread with the lid, the rim, the floor, the air's push on the board and its absorption (boundary elements by reciprocity below 2 kHz, geometry above, until the elements reach further), and applied by a one-way partitioned convolution whose delay lies within the travel time. The same filters carry the strings' own sound. The case's sound enters as further inputs.
- Mic positions at M4: hammers, tail, open side, audience, player, under, each with a left, a middle and a right point; the lid and the floor for boundary mics, the board for contact mics; any place with M4b. No room: the mics hear the piano on a hard floor in the open.
- Lid states: shut, short stick, long stick, off; any angle with M4b. A change of mic or lid fades in at the mics. Each lid state has its own board table, which takes over the board's motion in one step, so the strings feel the lid too (ADR-0008); under the shut lid the air's own tones to 1 kHz act back on the board, and one pair of mics can stand inside the case.
- Outputs: stereo, plus four optional stereo outputs, one per mic pair.

**Preparations**

An object sits on one or more strings at position x (0-1 along L):

| Type | Physics | Sound |
| --- | --- | --- |
| Fixed (rubber, eraser, weatherstrip) | added mass and local damping at x | mutes partials that move at x, keeps those with a node there; gamelan-like |
| Rattle (bolt, nut, washer) | free mass with a gap contact to the string | thunk when soft, buzz and clank when loud |
| Buzz (paper, foil) | fixed obstacle beside the string, one-sided contact | sitar-like buzz above a threshold |
| Between unison strings (Cage-style) | wedge tying two strings of a unison | mutes one string, changes the beating |
| Damping patch (felt, towel) | distributed damping over a span | darker, shorter |

- Per-object parameters: strings touched, position, mass \[g\], stiffness, damping, gap \[mm\].
- Preparations are generic junctions: the same objects work on drum heads and plates.
- Moving an object or changing its mass is control rate; adding or removing one recompiles the plan.

## Resonator mode

Any assembly can use sidechain audio as its exciter with zero added latency. What makes it playable: in this mode MIDI notes open resonators instead of striking them.

**Piano**

- Notes lift dampers instead of striking (option: strike too). Sustain opens every string.
- Injection points:
  - **Soundboard transducer** (default): the input is a force at a chosen (x, y) on the board; undamped strings pick it up through the bridge.
  - **Direct string**: the input is a force at the strike point of every undamped string.
  - **Trigger**: an onset detector fires hammers, with velocity from the transient level.
- Later: auto-damper, which lifts the strings that match the input's detected pitches.

**Kit**

- Inject into a drum head, a cymbal, or the air at a place in the kit, as a source that the heads hear (ADR-0015).
- Trigger mode doubles as a physical drum replacer: onsets strike chosen drums.

**Winds**

- Inject into the bore, so the bore resonates the input.
- Or add the input to mouth pressure: the growl of singing into the instrument.

**Conditioning and safety (all assemblies)**

- Input: 40 Hz high-pass, gain, soft limiter before injection.
- Energy monitor: when total energy passes a ceiling, raise global damping briefly instead of clipping.
- Output: safety limiter, transparent below -1 dBFS; above that each channel saturates smoothly toward a 0 dBFS ceiling, with no lookahead or latency. Built in M3, on every engine output (ADR-0002, question 9).
- No lookahead anywhere in the audio path, and no FFT except in two places: the one-way microphone stage, whose delay lies within the sound's travel time (ADR-0007), and the transforms within a sample by which a loud brass tube works out its air (ADR-0019).
- Bus setup per plugin target: see Plugin shell and hosts.

## Percussion assembly

Drums reuse the same parts: membranes and plates are 2D resonators, snare wires and hi-hats are gap contacts, sticks and beaters are the hammer's contact law. The one new hard problem is the cymbal's nonlinear bloom (spike M8).

**Resonators**

| Resonator | Model | Used for |
| --- | --- | --- |
| Membrane | circular, radius a, tension T \[N/m\], areal density sigma, bending stiffness, per-mode air loading | kick, snare, toms, timpani, hand drums |
| Air cavity | the modes of the enclosed air as a bank (pushed by volume flow, answering with pressure), the omitted ones as mass on the walls and between them; openings as plugs, a mass without a spring (ADR-0008) | two-head coupling, kick port |
| Shell | cylindrical shell modes per material: maple, birch, mahogany, steel, brass, aluminum | drum body color (M10) |
| Plate | Kirchhoff plate modes from FEM: free edge, clamped center, bell profile | cymbals, gongs, tam-tam |
| Bar | Euler-Bernoulli free-free modes, undercut profiles from FEM | marimba, xylophone, vibraphone, glockenspiel |
| Tube | the wind bore model | mallet-percussion resonators |

**Membranes**

Ideal mode frequencies follow the Bessel zeros j\_mn:

```latex
f_{mn} = \frac{j_{mn}}{2\pi a}\sqrt{\frac{T}{\sigma}}
```

- Ratios to f01 for (0,1), (1,1), (2,1), (0,2), (3,1), (1,2), (4,1), (2,2), (0,3), (5,1): 1.000, 1.593, 2.136, 2.295, 2.653, 2.917, 3.155, 3.500, 3.598, 3.647.
- The weight of the air outside is folded into the head's modes by the Python tools, less the part that the element of outer air at the head brings; from that element come the head's loss into the air and the push on its neighbors (ADR-0015, ADR-0008). Bending stiffness raises the high modes, a correction per mode from the same tools.
- Every m >= 1 mode is a cos/sin pair. A lug-imbalance control splits each pair slightly: the slow beating of real toms.
- Strike point (r, theta) sets the weights J\_m(j\_mn r / a) cos(m theta). Center hits excite only m = 0 modes (boomy); edge hits bring in the ringing overtones.
- Every mode to 0.45 fs per head; offline where that does not fit (ADR-0015).
- The stretch force (Core contract) gives the downward pitch glide of hard hits on toms and kicks, with a c chosen for the lowest modes (ADR-0006).

**Two-head drums**

- Batter and resonant heads couple through the enclosed air: each head joins the enclosed air by one port per shape of the air at the head (ADR-0008).
- The (0,1) modes split into in-phase and out-of-phase pairs, and the resonant head's tuning shapes the sustain.
- Kick port hole: a Helmholtz neck on the cavity, plus inside and outside mic positions.

**Snare wires**

- 8-20 wire bundles, each a small modal string, touching the resonant head through gap contacts at 20 points each and more; how many a live kit takes is M7's choice (ADR-0015).
- Strainer tension sets wire tension and preload; the throw-off opens the gap.
- Buzz has a threshold: soft strokes barely buzz, loud strokes buzz hard. Sympathetic buzz from kick and toms arrives through the kit air.

**Hi-hat**

- Two plates, top inverted over bottom, joined by gap contacts around the rim, about 130; how many a live kit takes is M7's choice (ADR-0015).
- CC4 (pedal) sets gap and clamp force: closed is preloaded contact (short and tight), half-open is intermittent contact (sizzle), open is free.
- Pedal speed (rate of CC4) drives the plates together, so the foot chick is a real collision.

**Cymbals**

A linear modal cymbal sounds like a bell. Real crashes bloom: energy cascades from low to high modes through geometric nonlinearity, so ff gets a delayed wash while pp stays a clean ping.

- Linear part: every mode to 0.45 fs from FEM (free edge, clamped center, bell profile); live as many as fit, which M8 decides (ADR-0015).
- Nonlinear core (spike M8): the core of ADR-0009 with von Karman's coupling among the lowest N\_w = 32-48 transverse modes and N\_phi = 16-24 in-plane stress modes. Cost is about 2 N\_w^2 N\_phi multiply-adds per sample: 33k at 32/16, about 1.6 G/s at 48 kHz. Coupling coefficients are computed offline.
- High-frequency wash: a stochastic mode bank (random frequencies matched to the cymbal's modal density) fed by energy leaving the core above a threshold.
- Fallback, built first and shippable: linear modes plus energy-dependent damping and frequency drift, plus noise injected in proportion to energy above a threshold. The spike must beat it in a blind listening test.
- Rivets (sizzle), chains and china edges are preparations on the plate.
- Gongs and tam-tams use the same machinery; dome curvature gives their pitch glides.

**Bars and tubes**

- Free-free bar ratios 1 : 2.756 : 5.404 : 8.933. Undercut tables give marimba 1:4:10 and xylophone 1:3.
- Tubes under the bars are quarter-wave bores coupled to the bar's first mode. Vibraphone discs modulate that coupling at 1-10 Hz.

**Exciters**

| Exciter | Model | Notes |
| --- | --- | --- |
| Stick, mallet, beater | Hunt-Crossley presets: hickory or nylon tip, felt, wood or plastic beater, rubber, yarn or brass mallet | contact patch radius low-passes the excitation |
| Hand | soft, heavy, damped contact; open, slap and mute set contact time and dwell | mute keeps the contact on as damping |
| Brush | stochastic micro-impacts across a moving footprint plus a low-force friction swish | sweep speed from a CC or MPE |
| Bow, superball | friction exciter shared with winds | bowed cymbals and vibes, superball moans |
| Buried kick beater | beater stays pressed after the stroke | short, dead kick |
| Audio | resonator mode and trigger | drum replacer |

Later: the stick as a pivoting rigid body with grip, so bounces, buzz rolls and flams come out of the physics.

**Kit coupling and mics**

- Kit air: every drum's surface drives the others through the air after the sound's travel time, from one radiation model of the kit, so the snare buzzes when the kick hits. The coupling amount is a user control from 0 to 1 (ADR-0015).
- One mic matrix over all drums: close top and bottom, kick in and out, overhead pair, room. Bleed between mics comes from the same per-mode radiation weights; m = 0 modes radiate like monopoles, m >= 1 modes are weaker in the low end.
- Outputs: stereo plus optional per-drum and per-mic outs.

**Play and MIDI**

- Every drum is a persistent object: no voice stealing, and restrikes on a ringing head behave physically.
- General MIDI map by default: 36 kick, 38 snare, 42, 44 and 46 hi-hat, 49 and 57 crash, 51 ride, 53 ride bell, toms on 41-50. Every note maps to (drum, exciter preset, strike point).
- Velocity sets stick speed through the exciter's calibrated range on the exponential curve.
- MPE: slide (CC74) moves the strike radius, pressure is hand pressure (damping, or tension for hand drums and timpani), pitch bend changes tension.
- Cymbal choke: poly aftertouch, or optionally note-off, applies a hand-damping contact.
- Pitched percussion and drum-synth modes use the voice pool (Wind assembly): each note has a table of its own, because a stretched one is 3 dB off after an octave (ADR-0019).

## Wind assembly

Winds reuse the resonator, port and junction code. What is new is an exciter that sustains the oscillation: it stays coupled to the bore every sample for the whole note.

**The bore (ADR-0019)**

- One body of air for the whole instrument: the modes of the bore with every opening shut, the bell too, to 0.45 fs, made once by the Python tool (about 100 for a clarinet, 250 for two metres of trombone tube, 470 for a French horn in F). Every fingering is this same body. The omitted modes stay as a mass between the openings, with the walls' share in it, and as a resistance beside it.
- Walls: each mode carries eight relaxations, four for friction and four for heat, all passive, so the loss follows the frequency at which the mode is driven.
- Openings: a tone hole is a port with a slit under a pad (or a finger) that moves at every sample. The air in the slit has a mass, a friction and at loud notes eddies, all from the pad's height, and behind it stands a ball of air of its own. The bell is an opening without a pad. A horn player's hand in the bell is one more opening that moves, and so is each of the two ways through a valve; there the tube is cut into bodies of its own. The holes hear each other through the outer air after the sound's way, and the flow out of each goes to the mics.
- The transfer-matrix model of each fingering (cylinders, cones, tone holes, bell, radiation) stays in the tools as the check.
- A cylinder closed at the reed end gives mostly odd harmonics (clarinet). A cone gives the full series (sax, oboe, bassoon).
- A slur moves the pads, each finger with its own speed and lateness, and passes through the fingerings on the way. No table slides into another.

**Exciters**

| Exciter | Model | Key controls |
| --- | --- | --- |
| Single or double reed | one-DOF reed mass-spring beating against the lay (gap contact), then a bending beam that rolls onto it; the air that the reed pushes; a double reed has a narrow channel behind it; Bernoulli flow u = w h sqrt(2 abs(dp) / rho) sign(dp) | reed stiffness, opening h0 (embouchure), reed resonance |
| Lips | outward-striking valve of two masses and springs that knock together; the air that they push | lip tension selects the register |
| Jet (flute, recorder, flue pipe) | jet delay proportional to distance over jet speed, tanh deflection, turbulence noise tied to jet speed | blowing pressure, jet length |
| Bow | friction curve with stick-slip, shared with percussion | bow force, speed, position |

- The reed-bore and lip-bore loops are solved implicitly every sample. Any unit delay in the loop shifts the pitch and the oscillation threshold.
- The valve is solved between bounds for the drop of pressure across it, with reed, lay and the slits' eddies inside (ADR-0015, ADR-0019). Two small steps a sample live, four when rendering.
- The tongue is a wall that moves, the throat a small room with five to ten modes on the other side of the reed. The breath hisses in every wind, more with more flow.

**Breath and control**

- Velocity shapes the attack: peak mouth pressure and rise time (soft versus hard tonguing).
- Sustain pressure comes from breath CC2, channel or poly aftertouch, or MPE pressure. Vibrato goes to breath, lip or both, never to a pitch LFO.
- Embouchure (reed opening or lip tension) comes from a CC or MPE slide; register jumps come out of the physics.
- The MIDI note chooses a fingering from a chart, and the fingers move the pads. Breath, tongue and pads act at their own sample; breath is smoothed over 1 to 2 ms (ADR-0019).

**Brass at ff**

Brassiness comes from wave steepening along the bore, because loud air is not linear: a flow carries more air where it is denser, moving air gives up pressure for its speed, and squeezed air is stiffer but heavier. Once a sample, between the two small steps, the modes are summed into density and speed at some 300 to 800 places along the tube, the three are worked out there and shared out among the modes again, by cosine and sine transforms; the energy is booked exactly (ADR-0019). The tube may grow wider as it likes. That takes the place of the two candidates of the M9 spike.

M9 still has to settle, on the French horn: how a shock's energy leaves at the top of the band, the waves that bulge in a wide bell, the mouthpiece's throat, valves in loud air, and the comparison with measured horns; then the trombone's slide (ADR-0019 section 5.5).

**Organ**

- One pipe resonator per key per rank, fixed like piano strings; stops switch ranks, couplers map keys.
- Wind chest: a shared acoustic compliance fed by a finite blower, so pressure sags when many pipes speak.

**Voice pool (Steampipe-style poly)**

- 8 voices by default, each an exciter plus resonator; steal the voice with the lowest energy.
- After M9. Each note has a table of its own; within a quarter tone upward it is stretched, with its fitted levels (ADR-0015, ADR-0019). Reed and jet parameters scale with the note.
- Pitched percussion and drum-synth modes use the same pool.

## Dynamics: velocity as a physical input

Velocity sets one physical input (hammer or stick speed, or blowing pressure); the change in timbre comes out of the model's nonlinearities. Never map velocity to a filter or a brightness control.

**Mapping**

- v = v\_min (v\_max / v\_min)^(vel / 127) per exciter range, with a user touch curve.
- Piano 0.5-6 m/s. Sticks and mallets from calibration. Winds map to peak pressure and rise time, then continuous pressure.

**Where each family gives**

| Family | Nonlinearity | What you hear |
| --- | --- | --- |
| Piano | felt stiffens under compression (Hunt-Crossley, exponent 2.5-3.5) | shorter contact (about 2.7 ms pp to 1.8 ms ff near C4), brighter |
| Piano | hammer and string interact; no scaled pulse | natural rebound and restrikes |
| Strings, membranes | tension modulation | ff starts sharp and settles; tom and kick glides |
| Preparations, snare wires, hi-hat | gap contacts | buzz and rattle only above a threshold |
| Cymbals, gongs | plate geometric nonlinearity | delayed wash at ff, clean ping at pp |
| Reeds | reed beats against the lay | near-sine, then square-like, then choke |
| Flutes | jet speed against jet delay | overblowing to upper registers |
| Brass | wave steepening | brassy blare at ff |
| Case and action | impact noise | louder key thump at ff |

- Resonator mode drives the same nonlinearities, so a loud sidechain changes character, not just level.
- Optional second piano touch control: struck versus pressed keys change only the finger-on-key noise, because the hammer is in free flight at impact, and what bending its shank still has changes the tone little: nothing in a soft note, single partials by up to 3 dB in a very hard one (ADR-0011).
- Acceptance: T8 (Testing).

## Control: parameters, modulation, MIDI

Parameters fall into three tiers by what a change costs. Most musically useful ones, tension included, are control rate, so they automate smoothly without recompiles; a wood morph runs through prepared versions.

**Parameter tiers**

| Tier | Update rate | Examples | Mechanism |
| --- | --- | --- | --- |
| A: audio | every sample | gains, injection level and place, mic mix | one-pole smoothing evaluated at ticks, straight lines between |
| B: control | every 32 samples | pitch and decay of modes (tension, stiffness, tuning, losses; not on the full soundboard played live, where they need new tables: ADR-0021); preparations; dampers (a key's own lifts at its note's sample); at the next strike: strike position, felt | mode numbers on straight lines from tick to tick (ADR-0013); numbers local to one string. No coupled matrix changes while a plan runs (ADR-0014), except in small systems that are solved anew in every sample (ADR-0015) |
| C: plan | background compile, swap at a control tick | objects, mode counts, geometry and board tables, material, sample rate; mics and lid by tables of their own that fade in (ADR-0007) | a new plan lands at a tick fixed by the request; state is kept by stable ID; what leaves and what comes slides off and on within 20 ms; another board takes the strings over within 0.2 s. All of it on a lever that shares a string's force between its old hold and its new one |

- A plan may hold several prepared versions of its board (steps of a material). They take over on the same lever.
- The state store is keyed by stable component IDs and lives outside the plan.

**Modulation matrix**

- Sources: tempo-synced LFOs (random steps among their shapes), envelopes, sidechain followers, MIDI CCs, MPE dimensions, velocity, note number, random per note, macros. At most 32, with 64 routes; amounts in the target's own unit.
- Targets: any Tier A or B parameter, and a morph through prepared versions, with a scope: global, register range, key, string, drum or object.
- Evaluated at control ticks in a fixed order. Audio-rate sources may drive Tier A only.

**Host automation**

- Each plugin target exposes a stable list of at most 128 host parameters: macros plus key globals. Everything else is reached through the matrix.
- Host automation applies at control rate with smoothing; sample-accurate automation is not required.
- CLAP per-note modulation comes later; Live has not supported CLAP so far.

**MIDI and MPE**

- Notes, velocity (with CC88 high resolution), release velocity, CC64/66/67 pedals, CC4 hi-hat pedal, CC2 breath, channel and poly aftertouch, MPE, all decoded in the core.
- Piano has no voices: 88 fixed keys, 97 for an extended model.

**Tuning**

- One form for every source: a reference pitch, a temperament in a chosen key, Scala .scl/.kbm files, an MTS-ESP client, offsets per key and per string. Each ends in a target frequency for a chosen partial of a string, or a chosen mode of a drumhead; the component's own law gives the tension (ADR-0013).
- What is tuned is the key as it sounds: all its strings together on the loaded board, softly played, judged by the partials that carry the pitch. The bridge's pull is computed from the board and taken out. The rise of loud notes comes on top.
- Default: A4 = 440 Hz, equal temperament, octaves stretched by the strings' own inharmonicity (0 to 200%). Option: tune by a chosen partial.
- Retuning while notes ring: every mode's pitch and decay move in straight lines from tick to tick. Its mass stays, and so does the bridge's matrix: the residual mass at the string's end gives way, and never below zero. Every plan adds enough of it for an octave up; at rest that moves a partial by a few hundredths of a cent. The change of stored energy is booked as the tuning pin's work.
- A scale more than 300 cents from the strings' own pitches gets strings that follow the pitch (Tier C). A warning past 80% of the wire's strength; nothing is forbidden.

## Plugin shell and hosts

Four plugin targets share one core and one plugin template, so each keeps a stable parameter list for automation.

| Target | Type | Inputs | Outputs |
| --- | --- | --- | --- |
| BDSM Piano | instrument | MIDI, stereo sidechain | stereo, and four optional stereo outputs for the microphone pairs |
| BDSM Kit | instrument | MIDI and MPE, sidechain | stereo, optional per-drum and per-mic outs |
| BDSM Winds | instrument | MIDI and MPE, sidechain | stereo |
| BDSM Resonator FX | audio effect | stereo audio plus MIDI | stereo |

- JUCE 9 through CMake, pinned (9.0.6 at M3: FetchContent with a URL hash; `FETCHCONTENT_SOURCE_DIR_JUCE` for offline builds). Formats: VST3, AU on macOS, Standalone. CLAP later through clap-juce-extensions, or native JUCE support if it exists by then. No AAX.
- JUCE is used under its AGPLv3 option. The project is AGPL-3.0-or-later (LICENSE), so plugin binaries are distributed under the AGPLv3 with their source.
- The plugin layer only translates: host parameters and MIDI go into the core's control queue; core outputs go to buses. No DSP in plugin code.
- Plugin state: JSON holding the scene, parameter values and preset metadata, schema-versioned with migrations.
- Ableton Live: at M3 and M5, verify that Live routes sidechain audio into the instrument targets and MIDI into the FX target. If either fails, the other build covers resonator mode.
- UI: JUCE generic editors until M11. Then a custom UI in JUCE's WebView (TypeScript with Canvas/SVG): a string view with drag-and-drop preparations, a kit view, a fingering view.

## Offline Python toolchain and data formats

Python does the slow physics once, offline, and writes tables the C++ core loads. The same bindings drive tests and renders.

**Tools**

- Environment: uv, Python 3.12, scikit-build-core with pybind11 for the `bdsmcore` module.
- `tools/body`: the piano's body by finite elements of our own: layers of orthotropic wood, polynomials of fifth or sixth degree, ribs and bridges as bodies, on the sparse solver of macOS or SciPy's (ADR-0010).
- `tools/fem`: scikit-fem modal analysis of plates, membranes, bars and shells. Writes frequencies, damping, mode shapes sampled on port grids (for the piano board, at each string's cap point), and radiation weights.
- `tools/air`: the air round the piano by boundary elements (lid, rim, floor) and straight lines above, and the builder of the microphones' filters, which also needs the board's mode shapes over its face (ADR-0007).
- `tools/impedance`: from an instrument's drawing the modes of its bore with every opening shut, what the omitted modes leave between the ports and the walls' relaxations; and, as the check, transfer matrices for every fingering (ADR-0019).
- `tools/calibrate`: partial tracking on reference recordings, fitting f0, B, per-partial decay and two-stage decay per note. Use permissively licensed sources (for example the Salamander Grand Piano, CC-BY) or your own recordings.
- `tools/render`: `bdsmrender scene.json --midi in.mid --out out.wav --fs 48000 [--hq]`, plus spectrogram and partial plots.
- `tools/analysis`: the feature extractors tests use: partial frequencies and cents error, T60 per partial, spectral centroid, loudness (EBU R128 via pyloudnorm), contact duration from telemetry, pitch glide.

**Formats**

- Mode tables: `.bdsmt` binary (magic, version, counts, physical units independent of sample rate; float64 arrays) with a JSON sidecar. Each mode's role (ADR-0005) is stored with its mode, one byte per mode, rate-free; the factor it selects is computed per rate at plan time. Content-hashed. Small tables are committed. Large ones are computed by a script in the repository, published with a release and found by the hash of their input (ADR-0010).
- Scenes and presets: JSON validated by JSON Schema, referencing tables by hash.
- Determinism: seeded RNG per instance; renders are bit-identical on the same platform (architecture, OS math library version, compiler and flags), for any thread count and any block size (ADR-0003).

## Performance budget and real-time rules

The piano sets the budget: about 24.5k string modes plus 300 board and case modes, all coupled every sample. Targets are for 48 kHz and a 128-sample buffer on an Apple M-series or AVX2 desktop core; revise them after the M3 benchmarks.

| Scenario | Budget (share of one core) |
| --- | --- |
| Piano, typical playing | 25% |
| Piano, pedal down, dense ff | 70% |
| Microphone stage, piano: 2, 4, 8 microphones | 41, 58, 103% (ADR-0007) |
| Kit, full | 40% |
| Winds: eight clarinets on two threads | some 100% (estimate, ADR-0019; set after its step 4) |
| Winds: a loud brass voice | trombone 32 to 49%, horn 47 to 72%, on one thread (estimates) |
| Per-sample working set | reported per scene and rate (ADR-0003); it sets how many participants and clusters a scene needs; it is not a limit on the model |

**Rules**

- No allocation, locks, syscalls, logging or file I/O on the audio thread or on worker threads running audio work, except, outside the per-sample loop: one wake of parked workers per block on the audio thread for each group of workers (a second group only with the live board, ADR-0012), from one reviewed function; at most one park per block on each worker; and on macOS the workers' workgroup calls that ADR-0003 5.8 names (the private interval's start and finish by its driver, once each per block, and a workgroup join and leave at a worker's start, at a workgroup change and at its stop). Pools that are not real time (the offline bounce, bdsmrender, bdsmcore) may also park and wake within a block (ADR-0003 5.2). All memory comes from an arena sized when the plan compiles; threads are created, given real-time priority and their memory touched off the audio thread.
- Mark process functions `[[clang::nonblocking]]` and the job functions workers run; CI runs them under RealtimeSanitizer with parking workers, the wake exempted by name, and checks system calls per thread.
- Struct-of-arrays layout, double, contiguous mode coefficients; skip sleeping resonators.
- SIMD through a thin in-house wrapper (`core/simd/`) with scalar (reference and Cortex-M), NEON and AVX2 backends, chosen at compile time, one instruction-set level per build; its multiply-add follows `bdsm::fmadd`; lane order written in the source (ADR-0003). No third-party SIMD dependency in the core.
- Flush denormals to zero on every platform and on every thread that runs audio work: participants load the audio thread's control register at each job and restore their own at its end.
- Threading: a cluster may run its per-sample step on several threads of a pool owned by the plugin or the renderer. The work is partitioned by host rows, a large bank by ranges of its modes and of its ports, and one string's work by ranges of its modes where it needs it, every cross-string sum runs whole on one thread in plan order. The threads meet twice in a block of 16 samples, and within each sample only while hammers or loud strings are in play (ADR-0017). The coupling stays per sample with no delay, and the output is bit-identical for any thread count, one included (ADR-0003). On the live board the sums over strings run in eight groups fixed by the plan, added in one order, and a second group of threads advances the board's modes in blocks of four samples, one block ahead; the forces of the samples in between reach the shared points directly, so no coupling is delayed (ADR-0012). The full board played live has one group of up to six threads over both core clusters; strings and board meet once in 32 samples (ADR-0021). The Cortex-M7 build runs one thread.
- HQ mode: 2x internal rate for offline bounces and contact-heavy scenes.

**Embedded (Cortex-M7, for example Daisy Seed at 480 MHz)**

- The core builds with arm-none-eabi-gcc, `-fno-exceptions -fno-rtti`, a static arena and the scalar backend. CI compiles it and reports size.
- Target: one 40-mode string with hammer, or one 150-mode membrane with beater, at 50% CPU or less at 48 kHz.

## Testing and acceptance criteria

Claude Code can't listen, so every audio claim needs a numeric test. Renders and spectrograms go to `artifacts/` for human listening at milestone stops. Thresholds are starting points, to be tuned by ear.

| ID | Test | Pass condition |
| --- | --- | --- |
| T1 | Modal bank accuracy | free-decay frequency within 0.1 cent and T60 within 1% for modes up to 0.45 fs |
| T2 | Energy conservation | lossless network, no input: relative energy drift below 1e-7 over 10 s (double build); with the stretch force (ADR-0006): the energy of a lossless struck key drifts by less than 1e-7 in 10 s, on nine keys from A0 to C8; with motion along the string (ADR-0009): with the step's tolerance at 1e-11, a lossless struck key's energy drifts by less than 1e-7 in 10 s on A0, E1, C2, C3, C4, C5 (the prototype: at most 3e-8; at the playing tolerance of 1e-10 up to 6e-7) |
| T3 | Energy balance with contacts | balance error below 1e-9 relative (double build), summed over each block of 16 samples where strings go in blocks and per sample in the blocks that an audit asks for (ADR-0017), per sample elsewhere; zero Newton non-convergences; with the stretch force (ADR-0006): every step balances to 1e-9 of the note's energy (ADR-0006 2.6), and no step's error exceeds its bound by more than rounding, 1e-10 of that energy: a loud key, a chord of ten with its hammers down, a damper falling and half falling on loud strings, a key struck while its damper is down or half down, a string leaving and taking up the force, a new plan and a retune on loud strings. After a blow on a damped string its energy is within 0.1 dB of a stored computation at 384 kHz; with motion along the string (ADR-0009): every step balances to 1e-9 of the note's energy, what is booked at the gate included: a loud key, a chord, a key under its hammer again, a damper falling, a string turning quiet and loud again, a loud string retuned |
| T4 | Stability fuzz | 10k random scenes, 1 s each: no NaN or Inf, energy bounded by input; with the stretch force (ADR-0006): 1,000 more, half of them the worst kind of ADR-0006 2.6: random keys struck again and again at up to 100 m/s with up to ten times the physical force, dampers on some: finite, energy never above what the blows put in and ADR-0006 2.7 and 2.8 book, no step taken above its tolerance, the slower method asked for in none; with motion along the string (ADR-0009): 300 random keys struck twice at up to 100 m/s: finite, every step settled |
| T5 | Real-time safety | zero allocations in process (operator new hook); RealtimeSanitizer clean, workers included; per thread, no system call in a per-sample region, at most one wake per block and group of workers on the audio thread, at most one park per block on each worker, and on macOS only the workgroup calls ADR-0003 5.8 names |
| T6 | String partials | a string alone: every partial to 16 kHz within 0.5 cent of the rod's frequencies; on A0, C1, E1, C2 and E2 with bare ends (ADR-0006 4.1) the same, and their pulls on the bridge within 0.1%, against a stored solution by transfer matrices through the three parts (ADR-0006) |
| T7 | Hammer contact | C4 contact time 1.5-5 ms, strictly decreasing with velocity |
| T8 | Velocity timbre | loudness-normalized velocity 120 against 20: spectral centroid ratio at least 1.3 on piano; a measurable difference on every assembly |
| T9 | Sympathetic resonance | C3 held silently, C4 struck ff: C3 string energy within 40 dB of C4's at 200 ms; with C3 damped, at least 20 dB below the held-C3 run, and C3's partial 2 at least 20 dB below the held run's (ADR-0002, question 4, as amended on 2026-12-23) |
| T10 | Tension sweep | plus or minus 1 octave over 2 s: pitch within 1 cent of the rod's at the moment's tension (ADR-0006); click detector finds nothing |
| T11 | Resonator mode | white noise in, C, E and G dampers up: those strings' partials at least 20 dB above the damped strings' |
| T12 | Preparation | rubber at x = 1/3: partials 3, 6, 9 at least 20 dB below unprepared; bolt: no contact events below the threshold velocity, events above it |
| T13 | Membrane | ideal configuration: mode ratios within 0.5% of the Bessel ratios; center strike: m >= 1 modes at least 40 dB down |
| T14 | Snare | wires off: no wire energy; wires on: buzz energy above 2 kHz grows with velocity; a kick hit excites the wires through the kit air |
| T15 | Hi-hat | closed T60 under 150 ms; open T60 over 2 s; half-open shows intermittent contact events |
| T16 | Cymbal | ff: energy above 5 kHz peaks 10-100 ms after the strike; pp: no delayed peak |
| T17 | Reed | clarinet, low register, heard at the reed: even harmonics at least 10 dB below odd for harmonics 1-5; a clear oscillation threshold; pitch against breath as measured on real clarinets; and W1 to W14 of ADR-0019 section 10 |
| T18 | Plugin validation | pluginval strictness 8 in CI (10 before release); auval on macOS |
| T19 | Performance | benchmarks within the budgets; regressions above 15% fail the strict benchmark job on the reference machine (`scripts/ci_local.sh bench` with `BDSM_BENCH_STRICT=1`); hosted CI reports them |
| T20 | Golden renders | feature vectors of reference scenes stay within tolerance across commits |
| T21 | Thread-count invariance | renders, final states, audits and the double intermediates bit-identical to the serial step for 1, 2, 3, 4, 6 and 8 threads and random row assignments, on a scene list each piano step extends; blocks themselves are judged against the frozen per-sample step by ADR-0003's accuracy gate (ADR-0017); with the stretch force (ADR-0006): a loud chord, a loud key with small steps and a release are bit-identical at 1, 2, 3, 4, 6 and 8 threads and for blocks of 1 to 1,024 samples; with motion along the string (ADR-0009): a loud bass chord is bit-identical at 1 to 8 threads |
| T22 | Mode anchors | per table and rate: static-anchored modes' poles bit-identical to pole matching and their static compliance within 1e-12 of the physical one; resonance-anchored modes, their weights scaled by sqrt(1 + (T Omega_n / 2)^2) with Omega_n the pole design's mapped frequency, with a peak conductance sigma T / tanh(sigma T) times the continuous mode's peak within 1e-9, every mode to 0.45 fs; synthetic elements' and overdamped physical elements' resistance, stiffness and mass within 1e-12 (T1's T60 holds on such an element's real poles with abs(s) T / 2 up to 0.17; it has no resonance for T1's frequency); the static compliance within 1e-12 at every port pair of each bank whose modes are all static-anchored or whose port spring carries the static correction (to the projection's reported residual where it binds), while banks whose ports are resonance-anchored or plain with no such spring are tested by their per-mode closed forms; against the same modal model, every entry (i, j) of a static-anchored bank's mobility matrix, driving points and transfers, within its closed-form bound at every drive frequency up to 0.45 fs (u = omega T / 2 for a drive at angular frequency omega), sum over modes of (1 - u/tan u + sigma_n T u (1/sin^2 x_n - 1/x_n^2)) times abs(w_in w_jn) times the modulus of the mode's continuous mobility per unit weight, plus (tan u/u - 1) omega abs(C_ij) for its spring's compliance C (verified on grids for loss factors 0-1.5, not proven), and every other bank's mobility per third-octave band within its measured threshold, its own discrete prediction above about 8 kHz at 48 kHz; longitudinal components' transfers within 1.01 times their inertia limit 1 - x_k^2 cos x_k / sin^2 x_k (x_k = omega_k T / 2 with T one step at the rate the component is designed at: 1/fs, or 1/(K fs) when sub-stepped at K), and on the nonlinear string (M4, ADR-0009), per key and band below 4 kHz, their force at the bridge without the Kirchhoff-Carrier term within 1 dB above its predicted complex error against a static-anchored reference at 4 times the components' design rate (2 times at a 96 kHz host), read at the host's sample instants, each component's inertia ratio x_k^2 cos x_k / sin^2 x_k at its design rate over the reference's carried through the reference's own per-component forces; time-stepped responses equal to the closed-form discrete mobility to 1e-9; every port spring positive semidefinite at plan time; Craig-Bampton components S > 1e-6 M_bb; T3 holds (ADR-0005); tables fitted together: the poles bit-identical, no level negative, the static part within 1e-6, the levels within 1.5 dB rms of the table up to its last resonance (ADR-0015); the stretch force's weights: a small constant tension moves each partial's pitch as it moves the string's, within 1e-9 of the shift (1e-5 with losses), after a control has moved it too (ADR-0006) |
| T23 | Live board | against the full board on the same table: the decay, pitch, two-stage decay, level, halo and attack limits of ADR-0012 section 9; its blocks over one second within 1e-11 of a double-double reference (contact forces 1e-9); T3 and T21 on its scenes |
| T24 | The stretching string | A0, C2, G2, C3, G3, C4, C5, C6, D#6, C7 at 6 m/s, at 44.1, 48 and 96 kHz: the glide of partials 1 to 3 within 0.2 cent of a stored reference between 60 and 600 ms; the sideways share within 0.5 dB over a second, for partials within 60 dB of their peak; over the first half second the spectrum of the bridge's force from 8 to 16 kHz, smoothed over 20 Hz, no more than 0.7 dB rms further from its reference than the string without the force is from its own (plain weights miss this by 6 to 15 dB at 48 kHz on every key but C7); at most 1.02 passes per sample after the strike (ADR-0006) |
| T25 | The strings' losses | with the bridge held, each partial's T60 within 1% of the law on every key (ADR-0006) |
| T26 | The hammer's blow | all 88 keys at 6 m/s with today's numbers of small steps, 0.25 ms after the hammer has left, against the same key at 768 kHz: over the keys the partials' levels within 0.7 dB rms and the contact times within 0.2% rms (plain weights: 0.93 and 0.32); no contact time off by more than 0.8% (ADR-0006) |
| T27 | Hammers that cannot touch | the exact test runs beside the engine's bound, made as ADR-0006 2.9 says, on loud strings: no missed contact (ADR-0006) |
| T28 | Strings against the rod | one string, ends held, 6 m/s, against tables stored from the rod: partials 1 to 6 within 0.15 cent on A0 to C5; the pull up within 0.5 dB and the pull along within 1 dB in every octave band to 8 kHz (C5: 1.5) (ADR-0009) |
| T29 | Tones along the string | A0 and C2 at 6 m/s, one second against a stored run of the rod: the ten strongest tones of the pull along below 4 kHz within 0.2 Hz and 0.5 dB (the prototype: 0.07 and 0.2) (ADR-0009) |
| T30 | First arrival | the pull along reaches the bridge before the wave across by the rod's lead, within 0.1 ms, on A0, C2 and C4 (ADR-0009) |
| T31 | Microphone stage | ADR-0007 section 9: the stage against the direct sum of exact responses, the FFT, patterns, proximity and kinds, the strings' own sound, the first sound to the sample, changes of pattern, place and lid under a held chord without a click, the pair outputs, threads, the solver of the air and its energy balance, cost |
| T32 | The instrument's air | ADR-0008 section 9: the solver against the shut box's closed form, folded tables against board and air together, the measured kettledrum, the air joint's energy with and without losses, the tones of drums and guitar, the lid and a hole that change while they ring, the audit, threads |
| T33 | The hammers' voicing | a change while a key sounds leaves its sound as it was, bit for bit; the next strike is, bit for bit, that of an engine whose table had the changed force; one soft and one loud note on each of seven keys, for blocks of 1 to 1,024 samples (ADR-0011) |
| T34 | The key's knock | C4 at 0.5, 1, 2 and 4 m/s: the knock begins 20, 12, 0 and 0 ms after the throw, to the sample and for blocks of 1 to 1,024 samples; let go before, there is none; struck again before, it comes with the new throw; a new plan in between changes nothing (ADR-0011) |
| T35 | The full board, live | ADR-0021's LF1 to LF8; its table's proof and limits before it may be played |

## Milestones

Build bottom-up and stop for review after every milestone. The first Claude Code session covers M0-M2 only.

| Milestone | Scope | Definition of done |
| --- | --- | --- |
| M0 Scaffold | repo, CMake presets, CI matrix (macOS arm64 and x86\_64, Windows MSVC, Linux clang and gcc), formatting and linting, sanitizer and RealtimeSanitizer jobs, Cortex-M7 compile job, uv environment, empty pybind11 module, render CLI skeleton, Catch2, pytest and Google Benchmark wired | all CI jobs green; `bdsmrender` writes a silent WAV; ADR-0001 merged |
| M1 Modal core | ModalBank (pole-matched bilinear), Port (flow\_free, Y0, apply, energy), rigid and spring-damper junctions, Craig-Bampton boundary port, energy audit harness, sleep and wake | T1, T2, T4, T5 pass; modes per sample per core published in PROGRESS.md |
| M2 Contact and first string | Hunt-Crossley contact (discrete gradient plus Newton), hammer exciter, stiff string with two polarizations, one bridge segment on a lumped board, telemetry taps, analysis tools | T3, T6, T7 pass, and T8 on a single string; velocity-ladder renders and spectrograms in artifacts/ |
| M3 Piano v0 | 88 keys with unisons, dampers and pedals, an explicit bridge on the analytic orthotropic board stand-in, the strings coupled at their landing points, case noise, MIDI, BDSM Piano plugin (VST3, AU, Standalone, generic editor), the parallel cluster step, the strings in blocks of 16 samples (ADR-0017), the live board (ADR-0012), the full board live (ADR-0021), the SIMD layer (scalar and NEON), worker pools for the plugin and the renderer, the hammers' curve (ADR-0011); beside it the concert grand with its computed soundboard (ADR-0010, step 1), for which M3 does not wait; since 2026-12-24 also the microphones of ADR-0007, moved forward from M4: up to four, movable, with their kinds and patterns (the owner, asked whether playing live should come first: "yes, live should be the priority with mics, full soundboard, and air included") | T9, T18 and the piano part of T19 pass; T21 passes; tested in Live |
| M4 Control | parameter tiers, control-rate recompute, plan compiler and swap, modulation matrix, host parameters, tuning, the strings of ADR-0006, strings that move along themselves (ADR-0009); the microphone stage (ADR-0007): eight microphones, eight kinds, listed places, four lid states, the strings' own sound, four pair outputs (since 2026-12-24 M3 has the microphones, as its row says; the rest of this stays here); a board table for each lid state (ADR-0008); the hammers' voicing, the knock's timing (ADR-0011) | T10 and T31 pass; ADR-0006's, ADR-0009's and ADR-0011's tests pass; tension automation in Live without clicks |
| M4b Free placement | the solver of the air in the builder: a mic anywhere, any lid angle, wide diaphragms (ADR-0007) | T31 passes for a new place and a new lid angle |
| M5 Resonator mode | piano injection modes, BDSM Resonator FX target, input conditioning and safety | T11 passes; Live sidechain and MIDI routing verified |
| M6 Preparations | fixed, rattle, buzz, between-unison, damping patch | T12 passes |
| M7 Percussion v0 | membranes, air banks and the air joint (ADR-0008), tension modulation, sticks, beaters and hands, snare wires, hi-hat, linear cymbal fallback, kit air, mic matrix, BDSM Kit target, GM map, MPE | T13, T14, T15 pass |
| M8 Cymbal spike | nonlinear modal core and high-frequency wash, compared blind against the fallback | T16 passes, or an ADR keeps the fallback |
| M9 Winds | in the order of ADR-0019 section 9: the bore with openings that move, a clarinet to the end, saxophone, French horn (valves, the hand in the bell, loud air), trombone and trumpet, flute and recorder; BDSM Winds target. After it: oboe and bassoon, the organ, the voice pool | T17 passes, with W1 to W14 |
| M10 Materials and calibration | FEM tables for the piano's rim, case and frame, for shells, cymbals and bars; the mics' filters for the FEM body and case; calibration pipeline; the shank's three bending modes; felt, mass, loss and memory fitted to recordings; one note with two touches (ADR-0011) | calibrated piano meets the targets its ADR sets |
| M11 Ship | x86 SIMD tuning, threading beyond one core cluster and for the kit, CLAP host pools, HQ mode, WebView UI, presets, code signing and notarization | budgets met; release checklist complete |

## Repo layout, conventions and CI

The core never includes JUCE, so the same code builds into plugins, the Python module and eurorack firmware.

```text
bdsm/
  CMakeLists.txt  CMakePresets.json
  core/                    dependency-free C++20
    include/bdsm/
      simd/  rt/           SIMD wrapper; arena, SPSC queue, denormal guard
      resonators/          modal_bank, string, membrane, plate, bar, bore, cavity, fdn_tail
      exciters/            contact, hammer, mallet, hand, brush, friction, reed, lips, jet, audio_inject
      junctions/           linear, contact, gap, distributed, cluster_solver
      graph/               scene schema, compiler, plan, state store
      control/             params, smoothing, mod matrix, midi and mpe, tuning
      output/              microphone stage and its FFT, radiation and mic matrix, safety limiter, energy monitor
      assemblies/          piano, kit, winds, organ scene builders
    src/
  bindings/python/         pybind11 module bdsmcore
  tools/                   body, fem, air, impedance, calibrate, render, analysis (Python)
  plugin/                  JUCE targets: piano, kit, winds, resonator_fx
  tables/                  small committed .bdsmt tables and metadata
  scenes/                  reference JSON scenes for tests and renders
  tests/                   Catch2, pytest, golden features
  bench/                   Google Benchmark
  docs/                    DESIGN.md, adr/, PROGRESS.md
  artifacts/               gitignored renders for listening
```

**Conventions**

- C++20, clang-format with the repo config, clang-tidy, namespace `bdsm`.
- SI units with suffixes in names: `freq_hz`, `tension_n`, `mass_kg`, `pos_m`.
- double in the audio path and for coefficient math and tests; a float configuration is kept compiling and tested as a non-default option; the Cortex-M7 build's precision is chosen for that target when it is measured, double preferred for consistency.
- No virtual calls or `std::function` in per-sample loops; dispatch is resolved when the plan compiles.
- No exceptions or RTTI in the core; plan compilation returns status values.
- Every resonator, exciter and junction ships with energy or power reporting, unit tests and a benchmark.
- Python: ruff, type hints, pytest.

**CI (GitHub Actions)**

- Build and test matrix: macOS on Apple silicon (arm64), Linux clang and gcc, with ccache (Windows dropped on 2026-12-07, PROGRESS.md open question 24; Intel Macs on 2026-12-13, open question 27).
- Jobs: ASan and UBSan tests, RealtimeSanitizer tests, ThreadSanitizer tests of the parallel step (at most 4 threads), double-precision energy audits, Cortex-M7 compile and size report, pluginval and auval, benchmarks (fail on regressions above 15% on a stable runner: the reference machine through `scripts/ci_local.sh` until a stable hosted runner exists; hosted runners report only), golden-feature regression.
- Build artifacts: plugin binaries and renders of the reference scenes.

## Risks and research spikes

The biggest risk is a subtle error in the numerical core, so its energy audits gate every later milestone.

| Risk | Why it matters | Mitigation |
| --- | --- | --- |
| Numerical core derivations | a wrong y0 or constraint mode silently breaks energy balance | ADR-0001 before code; T2-T4 gate everything |
| Bridge cluster cost | about 230 strings coupled every sample | the parallel engine (ADR-0003); the live board's shared points (ADR-0012); benchmark at M1 and M3 |
| Cymbal realism in real time | nonlinear coupling cost grows as N\_w^2 N\_phi | M8 spike; shippable fallback built first |
| Distributed contacts (snare wires, hi-hat) | many Newton solves per sample | active-set skipping; groups of contacts that lie apart (ADR-0015) |
| Brass brassiness | a linear bore cannot produce it | loud air along the tube, in its modes, checked by W10 (ADR-0019) |
| Contact aliasing | sharp contact forces fold down | HQ 2x mode; compare at M2 |
| Calibration data | realism depends on fitting real instruments | permissively licensed recordings now, own recordings later |
| Host quirks | Live sidechain into instruments, MIDI into effects | two builds; verify at M3 and M5 |
| Licensing | JUCE terms (decided: the project is AGPL-3.0-or-later and uses JUCE under its AGPLv3 option), reference recordings | recordings: decide before any binary leaves the machine |

## References

A reading list compiled from memory, not looked up for this brief: check year and venue before citing.

**Foundations**

- S. Bilbao, *Numerical Sound Synthesis*, Wiley, 2009.
- J. O. Smith, *Physical Audio Signal Processing*, CCRMA, online book.
- N. Fletcher and T. Rossing, *The Physics of Musical Instruments*, Springer.
- R. Craig and M. Bampton, "Coupling of substructures for dynamic analyses," AIAA Journal, 1968.
- K. Hunt and F. Crossley, "Coefficient of restitution interpreted as damping in vibroimpact," J. Applied Mechanics, 1975.
- B. Gustavsen and A. Semlyen, "Rational approximation of frequency domain responses by vector fitting," IEEE Trans. Power Delivery, 1999.

**Modular schemes and contacts**

- S. Bilbao, M. Ducceschi, C. Webb, "Large-scale real-time modular physical modeling sound synthesis," DAFx 2019.
- M. Ducceschi, S. Bilbao, S. Willemsen, S. Serafin, "Linearly-implicit schemes for collisions in musical acoustics based on energy quadratisation," JASA, 2021.
- M. van Walstijn and J. Bridges, "Simulation of distributed contact in string instruments: a modal expansion approach," EUSIPCO 2016.
- C. Issanchou et al., "A modal-based approach to the nonlinear vibration of strings against a unilateral obstacle," J. Sound and Vibration, 2017.

**Piano**

- A. Chaigne and A. Askenfelt, "Numerical simulations of piano strings," JASA, 1994.
- B. Bank et al., "Physically informed signal processing methods for piano sound synthesis: a research overview," EURASIP JASP, 2003.
- G. Weinreich, "Coupled piano strings," JASA, 1977.
- G. F. Carrier, "On the non-linear vibration problem of the elastic string," 1945.
- J. Woodhouse, "Plucked guitar transients," Acta Acustica, 2004.
- K. Ege and A. Chaigne, "End conditions of piano strings," 2007.
- B. Bank, "Energy-based synthesis of tension modulation in strings," DAFx, 2009.
- A. Paté, J.-L. Le Carrou and B. Fabre, "Predicting the decay time of solid body electric guitar tones," JASA, 2014.
- J. Chabassier, A. Chaigne and P. Joly, "Modeling and simulation of a grand piano," INRIA report 8181, 2012.
- H.-M. Lehtonen, H. Penttinen, J. Rauhala and V. Välimäki, "Analysis and modeling of piano sustain-pedal effects," JASA, 2007.
- T. Cheng, S. Dixon and M. Mauch, "Modelling the decay of piano sounds," ICASSP, 2015.
- F. Avanzini, R. Marogna, B. Bank, "Efficient synthesis of tension modulation in strings and membranes based on energy estimation," JASA, 2012.

**Percussion**

- M. Ducceschi and C. Touze, "Modal approach for nonlinear vibrations of damped impacted plates: application to sound synthesis of gongs and cymbals," J. Sound and Vibration, 2015.
- S. Bilbao, "Time domain simulation and sound synthesis for the snare drum," JASA, 2012.

**Winds**

- P. Guillemain, J. Kergomard, T. Voinier, "Real-time synthesis of clarinet-like instruments using digital impedance models," JASA, 2005.
- R. Msallam et al., "Physical model of the trombone including nonlinear effects," Acta Acustica, 2000.

**Code to study and instruments to compare against**

- Mutable Instruments Elements and Rings: modal resonators with external exciters, MIT-licensed ([source](https://github.com/pichenettes/eurorack)).
- Faust `physmodels.lib`.
- Pianoteq; Ableton Collision, Tension and Corpus; AAS Chromaphone; [Erica Synths Steampipe](https://www.ericasynths.lv/shop/synthesizers/steampipe).

## CLAUDE.md for the repo root

Claude Code reads this file at the start of every session; keep it short and let DESIGN.md carry the detail.

```markdown
# Bounded Dissipative Solver and Modeler (BDSM): working rules for Claude Code

Source of truth: docs/DESIGN.md. Its decisions change only through an ADR in
docs/adr/NNNN-title.md that I approve.

## Before you code
- Read docs/DESIGN.md and the latest docs/PROGRESS.md.
- Work one milestone at a time. At its end, update PROGRESS.md and wait for review.
- Ask before changing the port or junction contract, the mode discretization,
  contact laws or plugin targets, and before adding a dependency DESIGN.md does not name.

## Core rules (core/)
- C++20, no dependencies, no JUCE, no exceptions or RTTI, no allocation after plan compile.
- Audio path: no locks, syscalls, logging or I/O, except one worker wake per block on the audio thread for each group of workers (a second group only with the live board, ADR-0012), at most one park per block on each worker and, on macOS, the workers' workgroup calls, of ADR-0003. Mark process functions [[clang::nonblocking]].
- SI units with suffixes (freq_hz, mass_kg). double in the audio path and for coefficients
  (decided 2026-12-07; it replaces "float in the audio path", and ADR-0003 carries the DESIGN.md text).
- Store mode state as physical (q, q_dot), never as direct-form filter memories.
- No unit delays inside a cluster.
- Every resonator, exciter and junction: energy or power reporting, unit tests, a benchmark.

## Evidence
- Never claim a sound is right without numbers from tools/analysis.
- Put WAVs and spectrogram PNGs for listening in artifacts/ (gitignored) and list them in PROGRESS.md.
- Run ctest and pytest before every commit. Keep CI green. Small commits, clear messages.
- For any DSP change, benchmark before and after and put both numbers in the commit message.

## Commands
- Build: cmake --preset dev && cmake --build --preset dev
- Test: ctest --preset dev && uv run pytest
- Render: uv run bdsmrender scenes/<scene>.json --midi <file>.mid --out artifacts/<name>.wav

## PROGRESS.md entries
Milestone, status, tests with their numbers, benchmarks, open questions, renders to listen to.
```
