# ADR-0006: The piano's strings (milestone 4)

- Status: accepted (2026-12-23), seven questions as recommended (14); an eighth is open (Q8). The losses and the bare ends are built. Amended
  by ADR-0009 (no cap on the tension, 2.4; what is booked for a soft string, 2.8; $c$ is always the wire's own, 6; drumheads' shapes, 8) and
  by what two recorded grands showed: the losses' constants (3.2, approved 2026-12-24) and the bare ends of wound strings (4.1, minor).
- Decides: the force a string gains by stretching, its own losses, the pitch and number of its partials, the data a string is made of, how the
  hammer's blow reaches the partials, and one form for strings and drumheads.
- It changes the mode discretization (2.5, 7), the port contract (2.9: a loud string no longer answers a push in exact proportion),
  DESIGN.md's text with notes in four ADRs (11), and what the tests of the partials' pitch compare with (T6, T10).
- Builds on ADR-0001 (modes, contacts), ADR-0002 (bridge, dampers, small steps), ADR-0003 (threads), ADR-0005 (modes off their pitch).
- Evidence: `artifacts/adr0006/`, which is not in the repository; its `INDEX.md` says which script makes which number. The measurements come
  from a prototype of one key in C++: its one to three strings in both directions, its hammer and the soundboard. With the new force off it
  gives the engine's own forces and motions, to the last digit of the 32-bit numbers the engine exports.
- "Today" means milestone 3's strings with two corrections you approved in ADR-0004 (Q9, Q10), still to be built, and with the loss formula as
  it was before 23 December. Both sides of every comparison have the data you approved that day: a plate seven times as stiff in bending
  (ADR-0012, question 6) and strings that each have their own pitch (6). Numbers: 48 kHz, an M2 Pro. Sections 2 (but for 2.8), 7 and 9 were
  measured with the losses' first constants (3.2). The new ones hardly touch them: the sideways shares of 2.2 stay within 0.1 dB.

## 1. In one page

Today a piano string is a row of partials that know nothing of each other. Each has a fixed pitch, and each dies away at a rate set by two
numbers nobody has fitted. A real string differs in four ways.

1. **It stretches.** A swinging string is longer than a straight one, so its tension rises. Loud notes start a few cents sharp and settle, and
   energy passes between the string's up-and-down and its sideways motion.
2. **It loses energy by causes one can name:** the air, friction inside the steel, the rubbing of the copper winding.
3. **It is a thin rod, not a thread, and in the bass its copper stops short of the pins.** Both move its high partials off the usual formula.
4. **In the bass it has hundreds of partials.** We stop at 96.

This ADR puts all four into the model at milestone 4, each in its physical form, and corrects how a hammer's blow reaches the partials.

| Change | What you will hear | What it adds to a sample, which lasts 20.8 µs |
| --- | --- | --- |
| The stretching force | At fortissimo a note starts up to 16 cents sharp and settles over the first seconds. In the long tail the balance between the two directions shifts, in C5's first partial by 6 dB, and the way the tail beats with it. At piano (1 m/s) the rise stays under half a cent | 4.7 µs on one thread, 1.9 on four for ten loud notes. In the 1 to 3 ms in which their hammers touch, 30 and 9.1 |
| The loss law | The largest change. Notes ring longer: four seconds after a hard blow, those from A0 to C4 are 6 to 11 dB louder than today, all changes but the bare ends together. The low partials gain most, so most notes grow darker as they ring. Only the last eight keys, F7 to C8, die a little sooner | nothing |
| The rod | With copper up to the pins the high partials of the bass lie lower, A0's 96th by 33 cents. Few listeners will notice | nothing |
| The bare ends | From A0 to E2 partials 20 to 60 lie 1 to 24 cents above the usual formula instead of below it. A0 to C2 begin 2 to 3 dB quieter between 1 and 2 kHz | nothing |
| All partials up to 16 kHz | A little more sheen in the attack of the lowest octave, 55 to 66 dB below the note | 6.8 µs more on one thread and 1.9 on four |
| The blow | Little: after a hard blow the partials' levels are right within 0.6 dB on average over the keys instead of 0.9 | nothing |

The piano's strings take 33 µs of work per sample on one thread today, and 14 on four. The whole piano, with none of its planned savings
built, takes 75 on one thread. So it does not play live yet, with or without this ADR, and offline nothing here is a question of time.

**What is certain and what is not.** The force, the rod and the partials follow from the wire's length, thickness and tension. Against an
exact model of the wire, computed offline on eight keys from A0 to C7, the force puts the first partial of a hard blow within 0.1 cent of its
pitch and the next five within 0.8 (2.11). The bare ends' lengths and the losses' four constants were read from recorded grands (4.1, 3.2).

## 2. The force of stretching

### 2.1 Where it comes from

Freeze a string at one instant. Its shape is $y(x)$, and because it is not straight it is longer than at rest, by

$$S = \tfrac12\int_0^L \big(y_v'^2 + y_h'^2\big)\,dx ,$$

where $y_v$ and $y_h$ are its up-and-down and its sideways displacement and the prime is the slope. I call $S$ the *stretch*. It is a length,
in metres. The steel resists it: the tension rises by $\tau = cS$, with

$$c = \frac{EA - T_0}{L},$$

$E$ the steel's elasticity, $A$ the core's cross-section, $T_0$ the tension at rest and $L$ the speaking length. The energy stored is
$V = \tfrac12 cS^2$. This is Kirchhoff's and Carrier's string, known since 1876 and 1945.

In partials it becomes simple. The shape is a sum of sine arcs, $y = \sum_n q_n\sin(n\pi x/L) + (x/L)\,u_b$, the last term being the bridge
end's own motion $u_b$. The slopes of different arcs cancel when multiplied and summed along the string (with bare ends almost, 4.1), so

$$S = \sum_{\text{directions}}\Big[\tfrac12\sum_n\kappa_n q_n^2 + \frac{u_b^2}{2L}\Big],\qquad \kappa_n=\frac{n^2\pi^2}{2L}.$$

One number per string, $S$, is all the partials have to know of each other. Each of them is then pulled back by an extra force
$-\tau\kappa_n q_n$. The force is the same function in both directions, which is why it can carry energy from one to the other.

### 2.2 What it does to a note

Struck at 6 m/s, the hardest blow of the velocity curve, with all strings of the key:

| | A0 | C2 | G2 | C3 | C4 | C5 | C6 | C7 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Largest rise of the tension | 0.7% | 0.8% | 3.0% | 2.1% | 1.9% | 3.4% | 5.6% | 9.3% |
| 1st partial after 15 ms, cents above its pitch at rest | 2.5 | 3.6 | 15.1 | 10.5 | 7.8 | 13.2 | 10.4 | 1.2 |
| 1st partial after 60 ms | 3.8 | 3.4 | 10.9 | 8.6 | 5.1 | 9.9 | 4.1 | 0.3 |
| 2nd partial after 60 ms | 3.8 | 3.2 | 13.9 | 9.8 | 5.5 | 7.1 | 2.6 | 0.3 |
| 3rd partial after 60 ms | 3.9 | 2.8 | 13.6 | 8.9 | 4.9 | 7.3 | 2.6 | 0.2 |

The glide is small, because a piano's strings are long and tight. G2 glides most: it is the lowest plain string of our table and hangs at 502
N, half the tension of the wound string beside it. At 3 m/s the glides are about a quarter of these, and less at the top.

The force also moves energy between the two directions. The sideways motion hardly moves the bridge. It dies slowly and makes the singing part
of the decay, more or less of it with the loudness. Sideways against up-and-down energy of the first partial, 1 s after a blow at 6 m/s:

| | C2 | C3 | C4 | C5 |
| --- | --- | --- | --- | --- |
| All strings of the key: with the force | −2.1 dB | −15.2 dB | −6.2 dB | −3.9 dB |
| without it | −2.0 | −15.6 | −9.0 | −9.7 |
| DESIGN.md's retuning (2.3) | −2.1 | −14.9 | −8.0 | −7.1 |
| A single string: with, without, retuned | −9, −8, −9 | −17, −23, −22 | +4, −15, −13 | −9, −14, −14 |

On a lone string the difference is large, 19 dB on C4. In a unison the strings also trade energy through the bridge, and up to 6 dB remain, at
3 m/s under 2. The second partial can shift more, C3's by 8.5.

### 2.3 Why not something cheaper

| Form | What it gets wrong | What it saves |
| --- | --- | --- |
| Leave the force out | No glide, and the balance of the tail's two directions off by up to 6 dB in the first partial, 8.5 in the second | all of the force's cost |
| DESIGN.md's present plan: read the string's energy every 32 samples, take the tension from it, retune the partials | The first partial's glide comes out up to a third too small: a string that swings in one plane feels its tension rise in step with its own motion, and an average misses that. The exchange is off by 3 dB in the first partial of a unison (C5), by 7 in the second (C3), and by 17 on a single string. Energy is made and lost. (Bank, 2009, holds that on an electric guitar the glide is the part one hears most) | nearly all of it |
| Kirchhoff and Carrier's force with the partials' plain weights | Energy exact, but the top of the band is wrong: 10 dB off between 8 and 16 kHz on a loud C4, and C7's glide by 0.6 cent. Section 2.5 repairs this for nothing | nothing |
| A scalar auxiliary variable, a known trick that makes the step linear | It conserves a stored copy of the energy, which drifts from the string's own. The exact force already needs only one pass over the partials, so there is nothing to win | nothing |

So the exact force is not the change you will hear most. I recommend it because it is the physics, because it cannot make energy or go
unstable at any loudness, and because the lengthwise waves of ADR-0009 build on it.

### 2.4 The step

ADR-0001 advances every partial by the trapezoidal rule. The force enters it at the step's middle. Write $S$ and $S^+$ for the stretch at the
step's two ends and a bar for the mean of a quantity's values there. The tension rise of the step is

$$\bar\tau = \frac{V(S^+)-V(S)}{S^+-S} = \frac c2\,(S+S^+), \qquad\text{and partial } n \text{ feels } -\bar\tau\,\kappa_n\bar q_n .$$

Two facts make this the right choice. They are proved in the appendix, [`0006-derivations.md`](0006-derivations.md), which also holds the
bound of 2.6, the small steps, the dampers, the factors, the rod, the losses and the drumhead.

- **It keeps the energy exactly.** The work the force does over a step is $V(S)-V(S^+)$ to the last digit, at any loudness and any rate.
- **It has exactly one solution.** $S^+$ depends on the motion being solved for, so the step is an equation. Such equations can have several
  answers, and a solver can fall into the wrong one. This one cannot. Compare two candidate motions: the force always opposes their
  difference, and so does everything a string is joined to (masses, springs, losses, felts). It holds for any number of strings, at any
  loudness. (For the small steps of 2.7 I have no proof, only random trials without a second answer: 1.6 million states of a string without
  its hammer, and 60,000 pairs of motions with one.)

A real wire breaks when its tension is about doubled. Here it stops growing there, so a freak blow stays finite; both facts still hold.

### 2.5 Its weights near the top of the band

The trapezoidal rule squeezes high frequencies, and ADR-0005 repairs what that does at each place where something touches a mode by a factor,
computed once when the instrument is loaded ("plan time"). The stretching force needs a factor of its own. With $x_n = \omega_n T/2$, half the
angle partial $n$ turns through in a step, a partial's pitch answers the tension as the real string's does if and only if

$$\kappa'_n = \kappa_n\,\frac{\tan x_n}{x_n\cos^2x_n}.$$

The factor is 1.01 at 1 kHz, 1.10 at 4 kHz and 6.6 at 16 kHz. Without it a partial at 8 kHz would follow only 68% of the glide and one at 16
kHz 15%. The upper partials of a loud string would then drift apart from the lower ones, which is why the physics roadmap
(`artifacts/physics-roadmap/`) found that a loud string's band from 8 to 16 kHz does not converge at 48 kHz. With the factor it does: struck
at 6 m/s, C4's band is then 0.6 dB from a computation at 384 kHz, as much as without the force, against 10 with plain weights, and other keys
are alike. The stretch $S$ is formed with these weights as well. This is a new line in the mode discretization, and part of Q1.

The factor is for a tension that changes slowly. The part that swings at twice a partial's own frequency, and so moves its energy from one
direction to the other, stays too weak near the top: 0.99 of the real string's at 1 kHz, 0.91 at 4 kHz, 0.60 at 8 kHz. No one factor repairs
both. The exchange one hears is that of the lowest partials.

### 2.6 Solving it in one pass

A partial's equation is easy once the tension is known, and the tension barely depends on anything the step still has to find. The engine uses
this in four stages. (A string too soft for the force to matter steps as today, 2.8. The others I call loud.)

1. **Predict.** Extrapolate each loud string's tension from its last three values.
2. **One pass over the partials** at that tension, as today, with six more sums per direction, and seventeen more while the hammer is on the
   string. They say how the string's pull and its stretch would change with the tension, the bridge's motion and the hammer's force.
3. **Find the bridge's motion,** on which all strings and the board agree, with today's matrix from plan time. Each string's answer comes from
   the sums, in some tens of nanoseconds and without a pass. Repeat while the energy left out is above $10^{-13}$ of the note's.
4. **Check, then take the step.** What the sums leave out is small, and the numbers at hand give a bound on it. If it is above $10^{-10}$ of
   the note's energy, a tenth of what test T3 allows, go back to stage 2 with the tension just found. Otherwise every partial takes its step.

The note's energy is what its key's strings hold, and the hammer until it has left, read at control ticks; each key of a chord has its own.

The prediction is only the place where the pass looks. To within that tolerance the answer does not depend on it, so nothing is delayed by a
sample, and nothing is taken before it is known to be good. A step that is still above the tolerance after nine passes is computed again from
its start by a slower method, which goes on until only rounding is left.

I have tried to break this with 1,000 random scenes of up to 100 m/s and ten times the physical force, each in three forms of the step, and
with 2,000 of only the worst kind in two: four such blows on a string still loud or under the hammer, some with a damper on. The bound held to
within rounding in every step, no energy appeared but what 2.7 books, and the slower method was never needed. (The prototype's chords lack
that method.)

After the strike one pass per sample is enough on every key, with 1.0 to 1.8 solutions of the bridge on average. During the strike a key
without small steps needs one pass as well up to C3, and 1.6 on D#6, the second highest of them.

### 2.7 Keys with small steps, and dampers

On 48 of the 88 keys, none below G2, ADR-0002 runs the strings and the hammer in two to five small steps per sample while the hammer is on
them. There the force acts in every small step, with that step's own tension, and section 2.6 holds for each: one pass with eleven sums, the
hammer and the tension settled from them, a bound. The bridge moves only once per sample. So the small steps are run at a guess of its speed,
the bridge is found, and they are run again at the answer. Two runs are the least, the engine today needs 2.2 on average, and at fortissimo
the force asks for 2.0 runs on G2 and 2.6 on C7. When the hammers of a chord touch together, the bridge has to agree with all of them at once:
ten notes on one point of the bridge need 2.7 runs, the ten highest keys 2.9. A run with the force costs 2.1 times one without. This is the
force's highest price, and it lasts 0.5 to 3 ms per blow.

Once the hammer has left, the small steps of a partial collapse into one map per sample, as today, and the force is held over it. So a ringing
string costs nearly the same on every key. The factor of 2.5 is a little different for the held force (appendix, section 9). When a key goes
from one to the other its stretch is weighed anew, which at 6 m/s changes what the strings hold by less than 170 millionths. That is entered
in the energy audit, the engine's own bookkeeping.

**A damper that falls on a loud string** ties its partials together. Its pull in each small step is one more unknown per direction, and these
are settled together with the tension, from the sums. One pass per sample is enough here too, with 1.2 to 1.4 solutions of the bridge
(`m18_damper.txt`). A string stays loud for 0.04 to 0.16 s under a falling damper.

**A damper that still lies on the string when the hammer strikes,** as in a fast repetition, is settled together with the hammer's force. Keys
without small steps take such a blow in the same form, with one step per sample. On seven keys from A0 to C6 it takes no more runs than the
same blow without the damper, 2.0 to 2.5, and the energy the strings are left with is right within 0.03 dB.

### 2.8 Soft strings

The force's effect falls with the square of the loudness. Let $g$ be a small number. The force raises the pitch of a string whose energy is
below $g\,T_0^2/c$ by at most $870\,g$ cents. With $g = 10^{-4}$ that is 0.09 cent, far below what any ear can tell. A string below this line
steps as today, without the force, and takes it up again at twice that energy, which is 0.17 cent, or when its hammer is thrown (then for 50
ms at least). The little energy that changes hands is booked. A string stays loud in this sense for so many seconds:

| Hammer's speed | A0 | C2 | C3 | C4 | C5 | C6 | C7 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 m/s | 1.1 | 1.0 | 2.6 | 0.7 | 0.7 | 0.05 | 0.05 |
| 2 m/s | over 6 | 4.3 | over 6 | 1.1 | 1.2 | 0.4 | 0.05 |
| 6 m/s | over 6 | over 6 | over 6 | 3.3 | 2.4 | 1.9 | 0.35 |

Against the same note without this rule, the switch itself lies 63 dB or more below the sound. What remains is a slightly different timing of
the beats between a key's strings. Levels then differ by at most 1 dB, in one band of C6 by 2.4, pitches by at most 0.13 cent. At $g=10^{-5}$
it would be 0.04 dB, with strings loud up to ten times as long.

ADR-0003 (section 15, requirement 10) planned this rule at $10^{-9}$ of the string's energy, which keeps soft notes loud for 1.4 to over 14 s.

### 2.9 What changes in the engine around it

ADR-0003 hands the strings out to the threads, each string's two directions apart, while one thread, the solver, finds the bridge's motion.

- **The port contract.** DESIGN.md says that the place where something touches a resonator moves in proportion to the push, by a number that
  is constant between control ticks. A loud string's answer has a small part that is not proportional. The constant number stays, and so does
  the bridge's matrix, which is made from it. The rest is found by asking the string again, as in 2.6. This is part of Q1.
- **All wait for the solver.** Today each thread computes the bridge's motion for itself. With a loud string only the solver knows it, as is
  already so when a hammer touches. It adds the two directions' sums in a fixed order, then the strings', so the result does not depend on the
  number of threads (T21). ADR-0003's schedule S3 gets one more term per string, the force's pull.
- **A second pass** over a string without small steps is new and rare; ADR-0003 left room for it. **A key with small steps** is one piece of
  work for one thread, both directions together, and stays so while it rings.
- **"This hammer cannot touch yet".** The engine skips such hammers, on the ground that no partial's energy grows by itself. With the force
  energy passes between partials. The test must use the energy of the whole string, both directions and $V$ together. That grows only where
  2.7 and 2.8 book a change, and is read again there.
- **The audit** gets a fixed place for $V$ and for what 2.7 and 2.8 book.

**A hammer and the bridge in one sample.** A push raises the tension at once, and the tension pulls at the bridge. So a share of the push is
there within the same sample: less than a thousandth of a percent of it in the bass, 0.002% on C4 and 0.6% on C8. Today's leftover from the
finite number of partials is larger, up to 3.7%. ADR-0016 takes that away with one more partial per string. The prototype runs with it too.
The hammers of a chord then need no longer be solved as one system, but the second run of the small steps stays, because the tension still
feels the bridge. This ADR does not depend on it.

### 2.10 Retuning, and what must be remembered

When a control moves the tension at rest, ADR-0013 gives every partial its new pitch and keeps its mass; what the ends take (3.1) follows too.
The force starts from that tension. Its weights belong to the pitch and follow at the same ticks, the change in $V$ booked. $c$ can stay:
$T_0$ is below 1% of $EA$.

New to remember are each string's last three tensions, whether it is loud and since when, and for each key the energy it is held to. A new
plan takes them over, computes $S$ from the partials with its own weights and books the difference in $V$. (In the loop a partial is stored
multiplied by a constant that makes $\kappa'_n = 1$; a new plan rescales it.)

### 2.11 What it achieves

With all of this ADR against the same key at 192 kHz (good to 0.007 cent), at 6 m/s:

| | A0 | C2 | G2 | C3 | C4 | C5 | C6 | D#6 | C7 | C8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Largest error of the glide, partials 1 to 3, cents | 0.003 | 0.007 | 0.053 | 0.016 | 0.023 | 0.022 | 0.065 | 0.13 | 0.035 | 0.012 |
| Largest error of the sideways share over 1 s, dB | 0.00 | 0.00 | 0.05 | 0.01 | 0.06 | 0.06 | 0.30 | 0.28 | 0.27 | 0.11 |
| Passes or runs per sample while the hammer touches | 1.00 | 1.00 | 2.00 | 1.00 | 2.11 | 2.36 | 2.48 | 1.57 | 2.63 | 2.50 |
| Passes per sample afterwards | 1.000 | 1.000 | 1.004 | 1.000 | 1.003 | 1.004 | 1.009 | 1.008 | 1.009 | 1.002 |
| Solutions of the bridge per sample afterwards | 1.15 | 1.39 | 1.61 | 1.81 | 1.80 | 1.63 | 1.46 | 1.32 | 1.22 | 1.05 |

No step is off by more than $5\cdot10^{-11}$ of the note's energy. Without losses and hammer the energy drifts by at most $2.9\cdot10^{-9}$ in
ten seconds, where T2 allows $10^{-7}$. Ten fortissimo notes at once, 29 strings on one point of the bridge, need one pass and 2.0 solutions.

**Is the law itself right?** It takes the tension as equal along the string at every instant. ADR-0009's offline reference does not: it
computes the wire as a rod that bends, stretches, shears and twists, with its exact geometry. For one string held at both ends and struck at 6
m/s, on eight keys from A0 to C7, partial 1 glides by 4 to 32 cents. The force gets it right within 0.07 cent, partials 2 to 6 within 0.75,
and the level of the pull on the bridge within 0.2 dB in every octave band up to 4 kHz and 0.7 above (`artifacts/adr0009/out/n2_rod_6.txt`).

What the law misses, how the stretch travels along the wire and pulls the bridge lengthwise, is ADR-0009's subject.

## 3. The strings' own losses

### 3.1 The law

Today partial $n$ dies away at $\sigma_n = b_1 + b_2\omega_n^2$, two numbers to be fitted to recordings. A fitted curve has nothing to say
when you change a string's tension, length or material. The physical law does. A partial's decay rate is the sum of what each mechanism takes:

$$\sigma_n = \underbrace{\frac{R(\omega_n)}{2\mu}}_{\text{air}} + \frac{\omega_n}{2}\Big[\underbrace{\delta_b\,s_n + \delta_t(\omega_n)\,s_n}_{\text{bending}} + \underbrace{1/Q_d}_{\text{crystal}} + \underbrace{\delta_w(1-s_n)}_{\text{winding}}\Big] + \underbrace{\omega_n\,e\,\frac{T_0}{L}(1+Bn^2)}_{\text{ends}}, \qquad s_n=\frac{Bn^2}{1+Bn^2}.$$

- **Air.** The string drags air along. $R$ is Stokes's drag on a cylinder of the string's outer diameter, and $\mu$ its mass per metre. It
  needs no constant. It takes between 34% (C8) and 72% (G2) of what a wire by itself loses in its first partial.
- **Bending.** Steel that is bent back and forth warms a little. $s_n$ is the share of a partial's stiffness that comes from bending ($B$ is
  the usual inharmonicity). It is small for low partials and grows with the pitch, up to 0.84 on A0 and 0.15 on C8. $\delta_b$ is the steel's
  loss per cycle. $\delta_t$ is the part due to heat flowing across the wire, which follows from its thickness.
- **Crystal defects.** Dislocations in the steel move with the tension and take a fixed fraction per cycle, written as a quality factor $Q_d$.
- **The winding.** On wound strings the copper turns rub. This too is a fixed fraction per cycle, $\delta_w$.
- **The ends.** The pins and the wood that hold the string are stiff, but they give a little and lose energy as they do. This is the bridge's
  own formula with a lossy spring in place of the soundboard. A short, tight string pulls harder at its ends, so it loses more there. $e$ is
  the spring's loss factor over its stiffness, one number for the whole piano. The formula is the thin wire's. The engine takes the partial's
  real pull $p_n$ on its pin, $\omega_n e\,p_n^2/(2m_n\omega_n^2)$, less for the rod's highest partials and with bare ends (4.1).

The first three are Valette's law, as Paté, Le Carrou and Fabre (2014) use it for guitars. The fourth has the form of Woodhouse (2004). The
fifth stands in until milestone 10 has a model of the ends themselves.

### 3.2 The constants

| Constant | Value | What speaks for it |
| --- | --- | --- |
| $Q_d$, the wire | 20,000 | The recorded grands ask for about 20,000 and 50,000. The one piano wire measured by itself, between massive ends, allows nothing under 15,000 (Ege and Chaigne, 2007). Other published values run from 5,500 (a guitar string, fitted) to 80,000 (brass) |
| $\delta_b$ | $1.5\cdot10^{-4}$ | The grands: 1.1 to $1.8\cdot10^{-4}$. The literature has $10^{-4}$ to $10^{-3}$ for metal strings (Paté and others, 2014) |
| $\delta_w$ | $0.5\cdot10^{-5}$ | The grands: 0 to $1.2\cdot10^{-5}$. The Steinway's wound strings lose no more than the plain ones beside them |
| $e$, the ends | $0.6\cdot10^{-8}$ m/N | The grands: 0.6 to $0.8\cdot10^{-8}$. A support of 8 million newtons per metre with a loss factor of 5% has this value |

**Read from below** (amended on 2026-12-23). No partial can die more slowly than its string does by itself, because the bridge takes its share
on top. So the slowest partials of a real piano show how much a string alone can lose at most. Two programs, written independently, read the
late decay of the partials, the first of them 5,700, from recorded notes of a Steinway B (University of Iowa, Musical Instrument Samples) and
a Yamaha C5 (Salamander Grand Piano V3, Alexander Holm, CC BY 3.0). With the first constants most bass partials of both pianos outlived our
string: between F1 and E2 two thirds to all of them, in every band from 0.5 to 7 kHz, fell at less than nine tenths of its rate. These are
what the slowest quarter of the Steinway's partials asks for. Read again with the bare ends in (4.1), between F1 and B2 and from 1 to 3.2 kHz,
where the string's own loss is most of it, that quarter falls at 1.07 to 1.18 times our string's own rate, the Yamaha's at less than 0.9. So
the bass has no room for more loss. From G7 up, too, ours alone loses a third more than the Steinway's late notes do.

**What speaks against them.** The first set had been fitted to the first two seconds of one piano's 88 notes (Cheng, Dixon and Mauch, 2015)
and to five notes of a Yamaha concert grand (Lehtonen and others, 2007), and missed them by 5%. The new one misses by 16%: our strings, on the
full board, fall at 0.82 to 0.91 of those rates, and at 0.61 in the top octave between 2.5 and 5 kHz (`t9_ends_recorded.txt`). A computed
Steinway (Chabassier and others, 2012) gives C#5 two to three and a half times our loss between 1 and 5 kHz. But up to B5 a note's first fall
is mostly the bridge's doing, the unisons', and that of each string's own two tones (6, Q8), and the board is not right yet (ADR-0010): a
string that loses too much must not stand in for them. From C6 up half to two thirds of it is the string's own: there they are least certain.

### 3.3 What changes

Time for one partial to fall by 60 dB, with the bridge held still. The lossy end has the lossiest published crystal and winding ($Q_d$ =
5,500, $\delta_w = 7\cdot10^{-5}$), twice the largest published bending ($\delta_b = 2\cdot10^{-3}$) and no ends.

| Partial | Today | This law | The wire alone | Lossy end |
| --- | --- | --- | --- | --- |
| A0, 30th (853 Hz) | 21 s | 29 s | 34 s | 6.6 s |
| A0, 96th (3.5 kHz) | 8.9 s | 4.5 s | 5.2 s | 0.6 s |
| C4, 1st (262 Hz) | 14 s | 55 s | 60 s | 31 s |
| C4, 10th (2.7 kHz) | 8.8 s | 8.5 s | 10 s | 2.8 s |
| C6, 1st (1.05 kHz) | 7.3 s | 15 s | 21 s | 8.8 s |
| C8, 1st (4.2 kHz) | 3.2 s | 2.1 s | 6.5 s | 2.1 s |

On the instrument the bridge takes most of a low partial's energy, so no low note rings for a minute. What you hear is in the sideways motion
and in the bass's upper partials, where the bridge takes little. Notes struck at 6 m/s, on the whole soundboard:

| Today → this ADR | A0 | C2 | C3 | C4 | C5 | C7 |
| --- | --- | --- | --- | --- | --- | --- |
| Level after 3 s against the first 0.1 s, dB | −25 → −19 | −21 → −14 | −26 → −20 | −41 → −37 | −42 → −29 | |
| Fall of the late tail, dB per second | 3.2 → 0.7 | 4.8 → 1.7 | 5.8 → 3.6 | 6.5 → 6.5 | 12.6 → 6.7 | |
| Centre of the spectrum after 1 s, Hz | 177 → 156 | 290 → 290 | 502 → 354 | 407 → 325 | 542 → 529 | 3,162 → 2,624 |

Three consequences: the instrument takes longer to come to rest; T8 and T9, on timbre and on sympathetic strings, are measured again; and G1's
eighth partial, which no damper stops because it has a node there, rings for 61 s instead of 20.

## 4. A string is a thin rod

The usual formula $f_n = nf_0\sqrt{1+Bn^2}$ treats the wire as a thread that resists bending. A rod does two things more. It gives a little
sideways (*shear*), and its slices have to turn as the wave passes, which costs inertia. In a wound string the heavy copper turns with them.
Timoshenko's equations describe this, and for a string held at its ends by points they have the same sine shapes, so each partial's frequency
is a closed formula. Both effects lower the pitch, more so the higher the partial:

| Key | 10th partial | 20th | 40th | 96th | at 8 kHz | at 16 kHz |
| --- | --- | --- | --- | --- | --- | --- |
| A0 | −0.3 | −1.3 | −5.5 | −33.1 | −98 | −206 |
| C2 | −0.2 | −0.6 | −2.7 | −19.5 | −16 | −42 |
| C4 | −0.2 | −0.9 | −5.2 | | −2 | −7 |
| C7 | | | | | −1 | −4 |

In cents, both strings tuned to the same first partial. This is real physics at no cost while playing, though few ears will catch it. Test T6
allows half a cent, and at the 20th partial of A0 the old formula is 1.3 off, so T6 and T10 take the rod.

### 4.1 Where the copper stops (amended on 2026-12-23)

On a wound string the copper ends 15 to 25 mm before each pin. The bare core left there is four to thirteen times as light as the rest, and a
wave runs through it two to three and a half times as fast. A slow wave does not notice. For a quick one the string is a little shorter than
it looks, so its high partials are sharper. They also pull less on the bridge: the light end hangs almost straight from the pin to the copper,
less steep than the wave behind it, and it is the slope at the pin that pulls. A Steinway B's A0 against the same string with copper up to the
pins, both tuned to the same first partial (E2 differs from it by 2 dB at most):

| Partial | 5 | 10 | 20 | 30 | 40 | 60 |
| --- | --- | --- | --- | --- | --- | --- |
| Sharper by, cents | 1 | 3 | 9 | 15 | 22 | 32 |
| Pulls on the bridge weaker by, dB | 0.2 | 0.7 | 2.1 | 3.7 | 5.2 | 7.4 |

Both recorded grands have it. Bare ends make the low partials look stiffer than the high ones: a formula laid through the first twelve runs 7
to 30 cents above the 40th on most keys. A string with bare ends follows them all within about one cent. With the published strings of a
Steinway B the recording gives two numbers for each string. Key by key 1.2 to 1.8% of it is bare at each end, 16 to 25 mm; we take a smooth
line, 1.4 to 1.6%. And the copper stiffens the core, by 40 to 80% on the five lowest keys, 20 to 45% from D1 to F1, 10 to 20% from F#1 to C2,
and by nothing one can read above. A laboratory found 72% on a string with a 1 mm core and 1.5 mm copper (Horváth and Szalai, 2016).

Pitch and shape stay exact: one root for each partial, found when the plan is made (derivations, 12). Only the numbers in section 6's table
differ. When a control moves the tension there is no closed formula, so the plan keeps each partial's squared frequency and its slope at five
tensions, half an octave apart; cubics between them are right within 0.04 cent over two octaves.

What you hear, against a string whose core is simply made stiffer until its low partials are right: after a medium blow A0 to C2 begin 2 to 3
dB quieter between 1 and 2 kHz, after a hard one 1 to 5, and up to 7 between 2 and 4 kHz. What is left there rings longer.

## 5. How many partials

Today we keep every partial below 16 kHz, but at most 96 in each direction. The limit cuts the 22 lowest keys, A0 to F#2. On A0 it ends the
string at 3.5 kHz, where the real one goes on. Struck at 6 m/s and heard at 2.5 m, the part we leave out has 32 dB SPL in the first quarter of
a second, against 87 for the whole note. That is quiet, but the ear is most sensitive there and in silence hears down to −3 dB. On C2, where
it starts at 9 kHz, it has 12. Between 16 and 21.6 kHz C6 has the most, 33 dB, and hearing needs 66 there.

So I recommend all partials below 16 kHz: with the rod's frequencies 22,998 instead of 18,300. Keeping the limit leaves the lowest octave's
attack a little dull. Going up to 0.45 of the sample rate, as the roadmap has it, adds another 4,800 that nobody can hear. The limit of 96
stays in the plan as a setting, off by default, for live playing.

## 6. The string as a table

A string is data: its scaling, its bare ends, its losses. The piano's builder reads a table, and formulas are one way to fill it. Each record
of its `PianoString` describes one direction of one string: per partial the frequency, the decay rate, the mass, the shape at the hammer and
at the damper, and the pull on the bridge, and the end's mass and stiffness.

**No two strings alike.** On 2026-12-23 you chose, by ear, strings that each have their own pitch and stiffness. (With every triple tuned
alike all partials of all notes beat in one pattern.) The pitches are a fixed table, with 1.5 cents between the highest and the lowest string
of a triple on average, as expert tuners leave a grand (*Physics Today*). The stiffness $B$ differs by 1.5% rms.

**And none is perfect** (proposed, Q8). On both recorded grands the plain strings of a key differ in stiffness by 0.35% or less, not by 1.5.
With that alone a note's partials swell together by 2.35 dB, the Steinway's by 1.4. Two things that every real string has keep them apart:

- **Its thickness wanders,** half a micrometre rms within a centimetre or two. That shifts each partial by a number of its own, 0.1 cent rms.
- **It has two directions of its own.** The wire is not equally stiff in every direction, and pin and notch do not hold it at the same point
  in every direction. So it swings in two directions at right angles, each with a pitch of its own. Both lie oblique to the blow, so the
  hammer drives both: every partial is two tones, tenths of a cent to a few cents apart, that start together and drift out of step.

**The bass needs it most.** Between 0.5 and 1.6 kHz the loud bass notes of the recorded pianos fall by 5.1 and 6.1 dB per second in their
first two seconds, ours on the full board by 3.2, though from then on they fall alike. More loss does not mend that: half as much again brings
single strings to 5.4 at the start, but also to 5.4 later, where the recorded ones have 3.3 to 4.5. Two tones do: 5.3 at the start.

The nine strings that stand alone in the recorded basses say how far apart the directions are: 0.2 mm rms in length and 2% rms in stiffness,
25 to 65 degrees from the blow (derivations, 14). On plain wire the same numbers give the middle keys as many tones as the Yamaha's have, and
they explain the treble. There the tones of a key spread by 3.7 and 4.7% more with every key from C5 up, to 7 and 9 cents. 0.2 mm, which is
0.5 cent at C4 and 3.7 at C7, and a tuner who leaves the same 1.1 cents on every key make it 4.3%, to 8 cents. From C7 to F7 such notes have
fallen by 16 dB after half a second, like the Steinway's (today 20); tuned that far apart, by 13.

With all this a note's partials share a swing of 1.6 dB (today 1.7), and even the old tuning, +1, 0 and −1 cent, no longer beats in one
pattern. It is data, drawn once for each string, but for the angle: a turned direction pulls on both axes of the bridge, where today each
hangs on one. That is four products for each direction and sample, 0.1 µs for the whole piano, and a change of the junction contract: a string
may hang on two ports of its host, each with its weight.

Milestone 4 adds to that record $\kappa_n$ for each partial (`stretch_per_m`, in 1/m) and $1/L$ for the end (`end_stretch_per_m`). And it adds
one record per string for what the two directions share:

| New field | Unit | What it is |
| --- | --- | --- |
| `stretch_stiffness_n_m` | N/m | $c$. From $EA/L$, or less if the bridge gives or the string slides over its pins |
| `rest_tension_n`, `stretch_limit_n` | N | $T_0$, and the rise at which the tension stops growing (default $T_0$) |

The formulas that fill the records get nine inputs more: the winding's diameter, the shear modulus, the losses' four constants, the copper's
two bare lengths and by how much it stiffens the core. The factors of 2.5 and 7 are not data: they depend on the sample rate.

## 7. How the blow reaches the partials

A mode driven away from its own frequency answers too strongly or too weakly under the trapezoidal rule. ADR-0005 corrected this at the
dampers with a factor $1/\cos x_n$ on each partial's weight. It left the place where the hammer strikes alone, because under a felt that
stiffens as it is pressed nobody had checked it (its Q5). I have checked it on all 88 keys against 768 kHz. Here $x_n$ is half the angle
partial $n$ turns through in one *contact step*, which on a key with small steps is one of these. Right after the blow:

| At 6 m/s | A0 | E1 | C2 | G2 | C3 | C4 | C5 | C6 | C7 | C8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Contact steps per sample | 1 | 1 | 1 | 2 | 1 | 2 | 2 | 2 | 2 | 4 |
| Partials' levels, plain, dB | 0.17 | 0.25 | 0.45 | 0.20 | 0.88 | 0.42 | 0.40 | 0.43 | 0.48 | 0.15 |
| the same, corrected | 0.08 | 0.13 | 0.25 | 0.13 | 0.58 | 0.32 | 0.39 | 0.22 | 0.68 | 0.18 |
| Contact time, plain, % | −0.02 | −0.04 | −0.08 | −0.03 | −0.20 | −0.07 | −0.19 | −0.20 | −0.57 | −0.33 |
| the same, corrected | −0.04 | 0.02 | 0.04 | 0.02 | 0.08 | 0.04 | −0.01 | 0.00 | 0.22 | 0.05 |

The levels' errors are root mean squares over the partials within 50 dB of the loudest. Over all 88 keys the error of the levels falls from
0.93 to 0.59 dB and that of the contact time from 0.32% to 0.13%; the levels come out better on 84 keys. At 3 m/s it is 0.86 against 0.51 dB.
Test T7 still holds: C4's contact lasts 2.47 ms at the softest blow and 1.83 at the hardest, falling all the way.

So I recommend the dampers' correction for the hammer too. It also saves small steps. Their number follows from a rule (ADR-0002 6.7): at 6
m/s no octave band may be off by more than 1 dB. Read in the force on the bridge, that asks for them on 37 keys today, 92 steps in all; on 32
keys with this ADR's strings and plain weights, 82 in all; and on 32 with the correction too, but 71 in all.

## 8. One form for strings and drumheads

A drumhead stretches as a string does. Its stretch is the area it gains, $S=\tfrac12\int|\nabla w|^2dA$. In the modes of an ideal head this is
again $\tfrac12\sum\kappa_nq_n^2$, with $\kappa_n = k_n^2\int\phi_n^2dA$, and if the film shares the stretch evenly its tension rises by $cS$
with $c = Eh/(2(1-\nu)A)$, $h$ being its thickness. Then all of section 2 holds, the proofs too. I ran a 12-inch head through the same
compiled step, unchanged and without a cap, struck by a beater at 5 m/s. The tension nearly triples, the pitch starts 0.9 of a semitone high,
and the glide stays within 0.16 cent of the reference. One pass per sample was enough throughout, the blow included.

One thing differs. A film held at its rim settles into a tension that is highest in the middle, so a single number is an approximation. For
the head's lowest mode the true stiffening is 1.18 times the one above, for the next two round modes 1.7 and 2.0 times. Milestone 7 has to
choose $c$ accordingly, or take the film's own motion from ADR-0009. The step stays the same.

## 9. What it costs

Measured on one thread of a busy Mac, over the piano's real partial counts. While it rings, a string takes 1.0 to 1.4 ns per partial and
sample today and 2.2 to 2.6 with the force; under the hammer of a key without small steps 5.1 to 5.5; in a small step of a blow 1.6 and 3.3;
under a falling damper 4.6. In microseconds per sample, of which there are 20.8:

| Added per sample, in µs | One thread | Four threads |
| --- | --- | --- |
| All partials to 16 kHz, 4,698 more | 6.8 | 1.9 |
| The force: one C4 ringing | 0.5 | 0.3 |
| ten loud notes ringing, C2 to E5 (29 strings) | 4.7 | 1.9 |
| the same ten under their hammers, for 1 to 3 ms | 30.0 | 9.1 |
| the same ten released while loud, for up to 0.12 s | 13.0 | 6.8 |
| the ten highest keys under their hammers | 10.5 | 3.6 |
| every string of the piano loud | 34.0 | 14.1 |
| The losses, the rod, the table, the blow's factor and all others | 0 | 0 |

The partials' work is taken to run 3.5 times as fast on four threads. The scalars and the repeated solutions of the bridge (0.28 µs) stay on
one. A blow on a damped string is rare and costs more. All this comes on top of milestone 3. There the strings alone, on a synthetic board and
without small steps, take 33.4 µs on one thread and 14.3 on four, and 41.3 and 21.0 while eight hammers touch. The assembled piano takes 75 at
rest on one thread and 82 with eight keys ringing; nobody has measured it on four, and two savings are still to come. Beside the strings alone
the new partials leave 4.6 µs of a sample on four threads, enough for some 80 loud strings or 30 notes. A fortissimo passage with the pedal
down can ask for more. This ADR sets no limit on the number of loud strings: a live one would make a render differ from what was played.

## 10. Tests

| Test | Passes when |
| --- | --- |
| T2, with the force on | the energy of a lossless struck key drifts by less than $10^{-7}$ in 10 s, on nine keys from A0 to C8 |
| T3, with the force on | every step balances to $10^{-9}$ of the note's energy (2.6), and no step's error exceeds its bound by more than rounding, $10^{-10}$ of that energy: a loud key, a chord of ten with its hammers down, a damper falling and half falling on loud strings, a key struck while its damper is down or half down, a string leaving and taking up the force, a new plan and a retune on loud strings. After a blow on a damped string its energy is within 0.1 dB of a stored computation at 384 kHz |
| T4, more scenes | 1,000 more, half of them the worst kind of 2.6: random keys struck again and again at up to 100 m/s with up to ten times the physical force, dampers on some: finite, energy never above what the blows put in and 2.7 and 2.8 book, no step taken above its tolerance, the slower method asked for in none |
| T6, T10 (changed) | a string alone: every partial to 16 kHz within 0.5 cent of the rod's frequencies; on A0, C1, E1, C2 and E2 with bare ends (4.1) the same, and their pulls on the bridge within 0.1%, against a stored solution by transfer matrices through the three parts; under a sweep of the tension within 1 cent of the rod's at the moment's tension |
| T21, more scenes | a loud chord, a loud key with small steps and a release are bit-identical at 1, 2, 3, 4, 6 and 8 threads and for blocks of 1 to 1,024 samples |
| New: stretch | A0, C2, G2, C3, G3, C4, C5, C6, D#6, C7 at 6 m/s, at 44.1, 48 and 96 kHz: the glide of partials 1 to 3 within 0.2 cent of a stored reference between 60 and 600 ms; the sideways share within 0.5 dB over a second, for partials within 60 dB of their peak; over the first half second the spectrum of the bridge's force from 8 to 16 kHz, smoothed over 20 Hz, no more than 0.7 dB rms further from its reference than the string without the force is from its own (plain weights miss this by 6 to 15 dB at 48 kHz on every key but C7); at most 1.02 passes per sample after the strike |
| New: losses | with the bridge held, each partial's $T_{60}$ within 1% of the law on every key |
| New: real strings (Q8) | every third key from C3 to C6 at 0.9 and 2.2 m/s: the partials from 1 to 8 kHz share a swing of 1.2 to 1.9 dB rms (`shim.py`'s measure, in tools/analysis); on the full board, struck at 2.2 m/s, the partials from 0.5 to 1.6 kHz of every third key from A0 to B2 fall between 0.2 and 2 s by 4.5 to 6.5 dB per second in the median; a string alone, with its axes turned, balances to $10^{-9}$ (T3) |
| New: blow | all 88 keys at 6 m/s with today's numbers of small steps, 0.25 ms after the hammer has left, against the same key at 768 kHz: over the keys the partials' levels within 0.7 dB rms and the contact times within 0.2% rms (plain weights: 0.93 and 0.32); no contact time off by more than 0.8% |
| New: hammers that cannot touch | the exact test runs beside the engine's bound, made as 2.9 says, on loud strings: no missed contact |

The references are made once by the prototype at 192 kHz, a program independent of the engine, and committed as small tables of numbers. A
unit test of the step compares it with a single partial, whose motion has a closed formula (Duffing's oscillator).

## 11. The text for DESIGN.md

Approved on 2026-12-23; the sentences stand in DESIGN.md. **Settled decisions, mode discretization:** the hammers' ports belong to those that
take the resonance anchor, and the stretch force has weights of its own. **"Discretization (fixed)":** both, with $\kappa'_n$ and what is used
while a string with small steps rings (2.5, 2.7). **"Port contract":** a resonator with a global nonlinearity adds to its flows a part that is
not affine in the efforts; its `Y0` stays, and the rest is asked again until the energy it leaves out is under the step's tolerance (2.9).
**"Global nonlinearities (per resonator)",** no longer "control rate": the stretch of strings and drumheads at every sample, with $S$, $V$,
the force and the rule for soft strings; and after a change of the tension at rest frequencies come from the resonator's own dispersion.

**"Strings":** the physical inputs add the winding's diameter, the copper's bare length at either end and by how much it stiffens the core,
the shear modulus and four loss constants. The formula stays as the thin wire's, the engine uses the rod's frequencies, and the items on loss
and on modes say what 3 and 5 say. Since the amendment there also stands:

> With copper up to the pins they lie 33 cents below the formula at the 96th partial of A0. Where the copper of a wound string stops short of
> the pins the rod is solved in three parts: its high partials are sharper than that and pull less on the bridge (ADR-0006 4.1).

With Q8 the inputs add "for each string the shifts of its partials, and its two directions' distance in pitch and stiffness and their angle",
and the junction contract "a string's direction may hang on two ports of its host, with a weight for each". A few smaller places follow.
**Tests:** T2, T3, T4, T6, T10 and T21 as section 10 words them, its four new rows as T24 to T27, and in T22 "the stretch force's weights: a
small constant tension moves each partial's pitch as it moves the string's, within 1e-9 of the shift (1e-5 with losses), after a control has
moved it too".

**Notes in older ADRs,** a sentence each that points here: ADR-0001 section 1 (a loud string's flows are not affine) · ADR-0002 6.5 to 6.7 (a
loud key's small steps are run again at the bridge's answer instead of superposed; the bound on closing contacts uses the string's whole
energy; the table of small steps is new) · ADR-0003 4.3 and 4.4 (the solver alone knows the bridge's motion with a loud string; S3's extra
term; the same bound; the audit's places) and section 15, requirement 10 (the rule of 2.8, with its energy booked) · ADR-0005 Q5 (answered).

## 12. In what order to build it

The loss law and the bare ends are in milestone 3's table of strings. Then five branches. (1) The table's new fields, the rod's frequencies
and the partials without the limit: no new code runs while playing; T6 and T10 change, T8 and T9 are measured again, T21's frozen reference is
taken anew once. (2) The blow's factor, with T7, its new test and the table of small steps again. (3) The force on the serial step, for keys
without small steps: sums, scalars, bound, slower method, energy, the rule for soft strings; T2, T3, T4. (4) The keys with small steps, and
dampers. (5) The threads, T21, the benchmarks.

## 13. What remains uncertain, and what is left out

- **How large the glide is on a real piano.** A recorded Steinway B glides too: its loud notes start 0.15 to 1.1 cents sharper than its medium
  ones, as ours do with hammers of about 2.4 m/s (ADR-0011). The bridge's give may take 2 to 5% off, and a wire that slides over its pins 13%
  at C2 and 50% at C7 (roadmap 5.5).
- **The loss constants** (3.2) are read from two pianos with their bridges in them. No wound string has been measured by itself. Once the full
  board is right, the top two octaves' loss is the first to be fitted (milestone 10). Loud bass notes of the Steinway lose more than soft
  ones, as if by friction, and the force of section 2 does not do that (derivations, 13); no law with constants is known, so it is left out.
- **Real strings** (Q8): why their directions lie near 45 degrees nobody has shown. Pin and wood make a corner there.
- **Bare ends** (4.1): both ends are taken as equally long. The lowest strings are probably wound twice, with an inner copper that ends
  earlier; what that does is in the stiffness found for them. A0's numbers are carried on from its neighbours.

## Recordings

In `artifacts/adr0006/audio/`, each note as it is today and after the change: `A0_ff_all.wav`, also C2, C3, C4, C5 and C7 (6 m/s),
`A0_mf_all.wav`, `C4_mf_all.wav` (2 m/s); the others one change each; `bare_*.wav`: bare ends (4.1). For Q8 one file in `listen/question8/`.

## 14. The questions and your answers

You answered Q1 to Q7 with (a), as recommended, on 2026-12-23, Q2 after hearing the Prelude with three sets of losses. **Q1.** The stretching
force at every sample, in the exact form of section 2, for strings and later for drumheads. Retuning at control rate would have left the
tail's balance off by 3 to 7 dB. **Q2.** The physical loss law with a share for the ends (3.2). Its first constants fitted two measured pianos
best. On 2026-12-24 you approved those of 3.2 in their place, read from two recorded grands, though by Q2's own yardstick they fit no better
than the wire's alone. **Q3.** The rod's frequencies: free, and right. **Q4.** All partials below 16 kHz, not 96, and not the 4,800 above that
nobody can hear. **Q5.** The same correction for the hammer's blow as for the dampers' pull. **Q6.** No force below $10^{-4}\,T_0^2/c$ (2.8).
**Q7.** Section 11's text and the notes in the older ADRs.

**Q8, open. Shall each string get what real ones have besides, instead of the table you chose (6)?** (a) Yes, *recommended*: a bass that dies
away as the recorded ones do, single strings that come alive, the treble's real width, and as much shimmer as now, for the right reason. (b)
Only what is data, without the angle: the shimmer, not the bass. (c) No.

## Papers

G. F. Carrier, "On the non-linear vibration problem of the elastic string" (1945). J. Woodhouse, "Plucked guitar transients", Acta Acustica 90
(2004). K. Ege and A. Chaigne, ["End conditions of piano strings"](https://arxiv.org/abs/1101.4511) (2007). B. Bank, "Energy-based synthesis
of tension modulation in strings", DAFx (2009). A. Paté, J.-L. Le Carrou and B. Fabre,
["Predicting the decay time of solid body electric guitar tones"](https://hal.archives-ouvertes.fr/hal-01461740/), JASA 135 (2014). J.
Chabassier, A. Chaigne and P. Joly, ["Modeling and simulation of a grand piano"](https://inria.hal.science/hal-00768234v1), INRIA report 8181
(2012). H.-M. Lehtonen, H. Penttinen, J. Rauhala and V. Välimäki, "Analysis and modeling of piano sustain-pedal effects", JASA 122 (2007). T.
Cheng, S. Dixon and M. Mauch, "Modelling the decay of piano sounds", ICASSP (2015). P. Horváth and P. Szalai,
["Bending stiffness measurement of wounded piano strings"](https://past.isma-isaac.be/downloads/isma2016/papers/isma2016_0229.pdf), ISMA
(2016). The Steinway B's strings: M. Matthias, *Steinway Service Manual* (1990), as plotted in A. Bogucki and others, Archives of Acoustics 50
(2025), [doi 10.24425/aoa.2025.154818](https://doi.org/10.24425/aoa.2025.154818), CC BY 4.0.
