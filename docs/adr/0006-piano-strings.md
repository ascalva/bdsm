# ADR-0006: The piano's strings (milestone 4)

- Status: proposed (2026-12-23). Nothing here is built.
- Decides: the force a string gains by stretching, its own losses, the pitch and number of its partials, the data a string is made of, how the
  hammer's blow reaches the partials, and one form for strings and drumheads.
- Needs your approval because it changes the mode discretization (2.5, 7), the port contract (2.9: a loud string no longer answers a push in
  exact proportion), DESIGN.md's text with notes in four ADRs (11), and what the tests of the partials' pitch compare with (T6, T10).
- Builds on ADR-0001 (modes, contacts), ADR-0002 (bridge, dampers, small steps), ADR-0003 (threads), ADR-0005 (modes off their pitch).
- Evidence: `artifacts/adr0006/`, which is not in the repository; its `INDEX.md` says which script makes which number. The measurements come
  from a prototype of one key in C++: its one to three strings in both directions, its hammer and the soundboard. With the new force off it
  gives the engine's own forces and motions, to the last digit of the 32-bit numbers the engine exports.
- "Today" means milestone 3's strings with two corrections you approved in ADR-0004 (Q9, Q10), still to be built. Numbers: 48 kHz, an M2 Pro.

## 1. In one page

Today a piano string is a row of partials that know nothing of each other. Each has a fixed pitch, and each dies away at a rate set by two
numbers nobody has fitted. A real string differs in four ways.

1. **It stretches.** A swinging string is longer than a straight one, so its tension rises. Loud notes start a few cents sharp and settle, and
   energy passes between the string's up-and-down and its sideways motion.
2. **It loses energy by causes one can name:** the air, friction inside the steel, the rubbing of the copper winding.
3. **It is a thin rod, not a thread.** Its high partials lie lower than the usual formula puts them.
4. **In the bass it has hundreds of partials.** We stop at 96.

I propose to put all four into the model at milestone 4, each in its physical form, and to correct how a hammer's blow reaches the partials.

| Change | What you will hear | What it adds to a sample, which lasts 20.8 µs |
| --- | --- | --- |
| The stretching force | At fortissimo a note starts up to 15 cents sharp and settles over the first second. In the long tail the balance between the two directions shifts by up to 2 dB, and for moments the level too. At piano, nothing you could hear | 4.7 µs on one thread, 1.9 on four for ten loud notes. In the 1 to 3 ms in which their hammers touch, 31 and 9.5 |
| The loss law | The largest change. From A0 to C4 a note's tail falls about half as fast, while the bass loses its high partials sooner and grows darker as it rings. C4 struck hard is 10 dB louder after four seconds. (With the constants before last, 3.3) | nothing |
| The rod | The high partials of the bass lie lower, A0's 96th by 33 cents. Few listeners will notice | nothing |
| All partials up to 16 kHz | A little more sheen in the attack of the lowest octave, 50 dB below the note | 6.8 µs more on one thread and 1.9 on four |
| The blow | Little: after a hard blow the partials' levels are right within 0.6 dB on average over the keys instead of 0.95 | nothing |

The piano's strings take 33 µs of work per sample on one thread today, and 14 on four. The whole piano, with none of its planned savings
built, takes 75 on one thread. So it does not play live yet, with or without this ADR, and offline nothing here is a question of time.

**What is certain and what is not.** The force, the rod and the partials follow from the wire's length, thickness and tension. Against an
exact model of the wire, computed offline on eight keys from A0 to C7, the force puts the first partial of a hard blow within 0.1 cent of its
pitch and the next five within 0.8 (2.11). The losses do not follow from anything so simple. Their form is known, and what a wire loses by
itself has been measured on one piano wire. In a piano the string's ends take more, and our model has no ends that lose anything. For them I
propose one constant more, set so that our notes die away as on two measured pianos (3.2). Recordings let you hear the range.

**The questions,** each explained in section 14:

| | Question | I recommend |
| --- | --- | --- |
| Q1 | Compute the stretching force at every sample, for strings now and for drumheads at milestone 7? | Yes |
| Q2 | Replace the fitted loss formula by the physical law, with a wire's own constants and a share for its ends (3.2)? | Yes |
| Q3 | Compute the partials' pitch as a rod's? | Yes |
| Q4 | Keep every partial below 16 kHz, without the limit of 96? | Yes |
| Q5 | Correct the hammer's blow as ADR-0005 corrected the dampers? | Yes |
| Q6 | Let a string drop the force once it is too soft for it to matter (under 0.2 cent)? | Yes |
| Q7 | Take section 11's text into DESIGN.md and the older ADRs? | Yes |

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
end's own motion $u_b$. The slopes of different arcs cancel when they are multiplied and summed along the string, so

$$S = \sum_{\text{directions}}\Big[\tfrac12\sum_n\kappa_n q_n^2 + \frac{u_b^2}{2L}\Big],\qquad \kappa_n=\frac{n^2\pi^2}{2L}.$$

One number per string, $S$, is all the partials have to know of each other. Each of them is then pulled back by an extra force
$-\tau\kappa_n q_n$. The force is the same function in both directions, which is why it can carry energy from one to the other.

### 2.2 What it does to a note

Struck at 6 m/s, the hardest blow of the velocity curve, with all strings of the key:

| | A0 | C2 | G2 | C3 | C4 | C5 | C6 | C7 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Largest rise of the tension | 0.7% | 0.7% | 2.9% | 2.1% | 1.9% | 3.3% | 5.5% | 9.2% |
| 1st partial after 15 ms, cents above its pitch at rest | 2.8 | 3.5 | 13.8 | 10.0 | 6.7 | 10.7 | 9.0 | 0.6 |
| 1st partial after 60 ms | 3.1 | 2.0 | 10.0 | 6.5 | 0.8 | 3.8 | 2.6 | 0.0 |
| 2nd partial after 60 ms | 3.1 | 2.4 | 10.9 | 5.7 | 2.7 | 3.3 | 1.8 | 0.0 |
| 3rd partial after 60 ms | 3.5 | 2.3 | 10.8 | 6.3 | 2.3 | 3.1 | 1.7 | 0.0 |

The glide is small, because a piano's strings are long and tight. G2 glides most: it is the lowest plain string of our table and hangs at 502
N, half the tension of the wound string beside it. At 3 m/s the glides are a quarter to a third of these, and less at the top.

The force also moves energy between the two directions. The sideways motion hardly moves the bridge. It dies slowly and makes the singing part
of the decay, more or less of it with the loudness. Sideways against up-and-down energy of the first partial, 1 s after a blow at 6 m/s:

| | C2 | C3 | C4 | C5 |
| --- | --- | --- | --- | --- |
| All strings of the key: with the force | +1.0 dB | +1.8 dB | +1.3 dB | −1.3 dB |
| without it | +1.0 | +0.5 | −0.2 | −3.2 |
| DESIGN.md's retuning (2.3) | +1.1 | +1.6 | +0.8 | −3.0 |
| A single string: with, without, retuned | −7, −7, −7 | −3, −10, −7 | +4, −1, 0 | +12, +11, +11 |

On a lone string the difference is large. In a unison the strings also trade energy with each other through the bridge, and one to two
decibels remain. At 3 m/s it is under half a decibel.

### 2.3 Why not something cheaper

| Form | What it gets wrong | What it saves |
| --- | --- | --- |
| Leave the force out | No glide, and the balance of the tail's two directions up to 2 dB off | all of the force's cost |
| DESIGN.md's present plan: read the string's energy every 32 samples, take the tension from it, retune the partials | The first partial's glide comes out up to 29% too small: a string that swings in one plane feels its tension rise in step with its own motion, and an average misses that. The exchange is off by up to 1.7 dB in a unison and 4.5 on a single string. Energy is made and lost. (Bank, 2009, holds that on an electric guitar the glide is the part one hears most) | nearly all of it |
| Kirchhoff and Carrier's force with the partials' plain weights | Energy exact, but the top of the band is wrong: 22 dB off between 8 and 16 kHz on a loud C4, and C7's glide by 0.6 cent. Section 2.5 repairs this for nothing | nothing |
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
  loudness. (For the small steps of 2.7 during the blow I have no proof, only 1.6 million random trials without a second answer.)

A real wire breaks when its tension is about doubled. Here it stops growing there, so a freak blow stays finite; both facts still hold.

### 2.5 Its weights near the top of the band

The trapezoidal rule squeezes high frequencies, and ADR-0005 repairs what that does at each place where something touches a mode by a factor,
computed once when the instrument is loaded ("plan time"). The stretching force needs a factor of its own. With $x_n = \omega_n T/2$, half the
angle partial $n$ turns through in a step, a partial's pitch answers the tension as the real string's does if and only if

$$\kappa'_n = \kappa_n\,\frac{\tan x_n}{x_n\cos^2x_n}.$$

The factor is 1.01 at 1 kHz, 1.10 at 4 kHz and 6.6 at 16 kHz. Without it a partial at 8 kHz would follow only 68% of the glide and one at 16
kHz 15%. The upper partials of a loud string would then drift apart from the lower ones, which is why the physics roadmap
(`artifacts/physics-roadmap/`) found that a loud string's band from 8 to 16 kHz does not converge at 48 kHz. With the factor it does: struck
at 6 m/s, C4's band is then 1.8 dB from a computation at 384 kHz, against 1.9 without the force and 22 with plain weights, and other keys are
alike. The stretch $S$ is formed with these weights as well. This is a new line in the mode discretization, and part of Q1.

The factor is for a tension that changes slowly. The part that swings at twice a partial's own frequency, and so moves its energy from one
direction to the other, stays too weak near the top: 0.99 of the real string's at 1 kHz, 0.91 at 4 kHz, 0.60 at 8 kHz. No one factor repairs
both. The exchange one hears is that of the lowest partials.

### 2.6 Solving it in one pass

A partial's equation is easy once the tension is known, and the tension barely depends on anything the step still has to find. The engine uses
this in four stages. (A string too soft for the force to matter steps as today, 2.8. The others I call loud.)

1. **Predict.** Extrapolate each loud string's tension from its last three values.
2. **One pass over the partials** at that tension, as today, with six more sums per direction, and seventeen more while the hammer is on the
   string. They say how the string would answer if the tension, the bridge's motion or the hammer's force came out a little different: how
   much more it would pull, and what its stretch would be.
3. **Find the bridge's motion,** on which all strings and the board agree, with today's matrix from plan time. Each string's answer comes from
   the sums, in some tens of nanoseconds and without a pass. Repeat while the energy left out is above $10^{-13}$ of the note's.
4. **Check, then take the step.** What the sums leave out is small, and the numbers at hand give a bound on it. If it is above $10^{-10}$ of
   the note's energy, a tenth of what test T3 allows, go back to stage 2 with the tension just found. Otherwise every partial takes its step.

The note's energy is what its key's strings hold, and the hammer until it has left, read at control ticks; each key of a chord has its own.

The prediction is only the place where the pass looks. To within that tolerance the answer does not depend on it, so nothing is delayed by a
sample, and nothing is taken before it is known to be good. A step that is still above the tolerance after nine passes is computed again from
its start by a slower method, which goes on until only rounding is left.

I have tried to break this with 3,000 random scenes of up to 100 m/s and ten times the physical force, and with 4,000 of only the worst kind,
four such blows on a string still loud or under the hammer, some with a damper on. The bound held to within rounding in every step, no energy
appeared but what 2.7 books, and the slower method was never needed. (The prototype's chords lack that method and never needed it.)

After the strike one pass per sample is enough on every key, with 1.0 to 1.6 solutions of the bridge on average. During the strike a key
without small steps needs one pass as well up to C3, and 1.6 on D#6, the second highest of them.

### 2.7 Keys with small steps, and dampers

On 48 of the 88 keys, none below G2, ADR-0002 runs the strings and the hammer in two to five small steps per sample while the hammer is on
them. There the force acts in every small step, with that step's own tension, and section 2.6 holds for each: one pass with eleven sums, the
hammer and the tension settled from them, a bound. The bridge moves only once per sample. So the small steps are run at a guess of its speed,
the bridge is found, and they are run again at the answer. Two runs are the least, the engine today needs 2.2 on average, and at fortissimo
the force asks for 2.0 runs on G2 and up to 2.7 on C7. When the hammers of a chord touch together, the bridge has to agree with all of them at
once: ten notes on one point of the bridge need 2.8 runs, the ten highest keys 3.1. A run with the force costs 2.1 times one without. This is
the force's highest price, and it lasts 0.5 to 3 ms per blow.

Once the hammer has left, the small steps of a partial collapse into one map per sample, as today, and the force is held over it. So a ringing
string costs nearly the same on every key. The factor of 2.5 is a little different for the held force (appendix, section 9). When a key goes
from one to the other its stretch is weighed anew, which at 6 m/s changes what the strings hold by less than 150 millionths. That is entered
in the energy audit, the engine's own bookkeeping.

**A damper that falls on a loud string** ties its partials together. Its pull in each small step is one more unknown per direction, and these
are settled together with the tension, from the sums. One pass per sample is enough here too, with 1.2 to 1.8 solutions of the bridge
(`m18_damper.txt`). A string stays loud for 0.02 to 0.12 s under a falling damper.

**A damper that still lies on the string when the hammer strikes,** as in a fast repetition, is settled together with the hammer's force. Keys
without small steps take such a blow in the same form, with one step per sample and two runs. On seven keys from A0 to C6 the damper asks for
no more runs than that, and the energy the strings are left with is right within 0.02 dB.

### 2.8 Soft strings

The force's effect falls with the square of the loudness. Let $g$ be a small number. The force raises the pitch of a string whose energy is
below $g\,T_0^2/c$ by at most $870\,g$ cents. With $g = 10^{-4}$ that is 0.09 cent, far below what any ear can tell. I propose that a string
below this line steps as today, without the force, and takes it up again at twice that energy, which is 0.17 cent, or when its hammer is
thrown (then for 50 ms at least). The little energy that changes hands is booked. A string stays loud in this sense for so many seconds:

| Hammer's speed | A0 | C2 | C3 | C4 | C5 | C6 | C7 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 m/s | 0.2 | 0.3 | 0.3 | 0.1 | 0.1 | 0.05 | 0.05 |
| 2 m/s | 1.3 | 1.4 | 2.0 | 0.4 | 0.6 | 0.1 | 0.05 |
| 6 m/s | over 6 | 5.7 | over 6 | 2.7 | 3.3 | 1.9 | 0.1 |

Against the same note without this rule, the switch itself lies 70 dB or more below the sound. What remains is a slightly different timing of
the beats between a key's strings. Levels then differ by at most 0.4 dB, on C6 by 1.6, and pitches by at most 0.26 cent, on C4 for a moment by
1.4. At $g=10^{-5}$ it would be 0.04 dB, with strings loud for 2 to 25 times as long.

ADR-0003 (section 15, requirement 10) planned this rule at $10^{-9}$ of the string's energy, which keeps even soft notes loud for 2 to 20 s.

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
there within the same sample: less than a thousandth of a percent of it in the bass, 0.003% on C4 and 0.6% on C8. Today's leftover from the
finite number of partials is larger, up to 3.7%. ADR-0016, proposed beside this one, takes that away with one more partial per string. The
prototype runs with it too. The hammers of a chord then need no longer be solved as one system, but the second run of the small steps stays,
because the tension still feels the bridge. This ADR does not depend on that answer.

### 2.10 Retuning, and what must be remembered

When a control moves the tension at rest, ADR-0013 (proposed) gives every partial its new pitch and keeps its mass. The force starts from that
tension. Its weights belong to the pitch and follow at the same ticks, the change in $V$ booked. $c$ can stay: $T_0$ is below 1% of $EA$.

New to remember are each string's last three tensions, whether it is loud and since when, and for each key the energy it is held to. A new
plan takes them over, computes $S$ from the partials with its own weights and books the difference in $V$. (In the loop a partial is stored
multiplied by a constant that makes $\kappa'_n = 1$; a new plan rescales it.)

### 2.11 What it achieves

As proposed, with the loss law, the rod's partials and the rule of 2.8, against the same key at 192 kHz (good to 0.003 cent), at 6 m/s:

| | A0 | C2 | G2 | C3 | C4 | C5 | C6 | D#6 | C7 | C8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Largest error of the glide, partials 1 to 3, cents | 0.003 | 0.006 | 0.065 | 0.018 | 0.065 | 0.023 | 0.045 | 0.11 | 0.033 | 0.007 |
| Largest error of the sideways share over 1 s, dB | 0.00 | 0.00 | 0.25 | 0.01 | 0.05 | 0.05 | 0.14 | 0.19 | 0.17 | 0.04 |
| Passes or runs per sample while the hammer touches | 1.00 | 1.00 | 2.04 | 1.00 | 2.34 | 2.48 | 2.62 | 1.59 | 2.72 | 2.62 |
| Passes per sample afterwards | 1.000 | 1.000 | 1.006 | 1.000 | 1.004 | 1.005 | 1.008 | 1.005 | 1.005 | 1.002 |
| Solutions of the bridge per sample afterwards | 1.21 | 1.39 | 1.51 | 1.53 | 1.53 | 1.48 | 1.39 | 1.33 | 1.12 | 1.05 |

The glide's largest error, on D#6, is the rule for soft strings: without it 0.01 is left there, and at most 0.07 on any key. No step is off by
more than $5\cdot10^{-11}$ of the note's energy. Without losses and hammer the energy drifts by at most $1.6\cdot10^{-9}$ in ten seconds,
where T2 allows $10^{-7}$. Ten fortissimo notes at once, 29 strings on one point of the bridge, need one pass per sample and 1.9 solutions.

**Is the law itself right?** It takes the tension as equal along the string at every instant. ADR-0009's offline reference does not: it
computes the wire as a rod that bends, stretches, shears and twists, with its exact geometry. For one string held at both ends and struck at 6
m/s, on eight keys from A0 to C7, partial 1 glides by 4 to 32 cents. The force gets it right within 0.07 cent, partials 2 to 6 within 0.75,
and the level of the pull on the bridge within 0.2 dB in every octave band up to 4 kHz and 0.7 above (`artifacts/adr0009/out/n2_rod_6.txt`).

What the law misses is how the stretch travels along the wire, as sound does in steel. It also pulls the bridge lengthwise, on A0 as strongly
as up and down. That is the metallic edge of a hard bass note, and ADR-0009's subject.

## 3. The strings' own losses

### 3.1 The law

Today partial $n$ dies away at $\sigma_n = b_1 + b_2\omega_n^2$, two numbers to be fitted to recordings. A fitted curve has nothing to say
when you change a string's tension, length or material. The physical law does. A partial's decay rate is the sum of what each mechanism takes:

$$\sigma_n = \underbrace{\frac{R(\omega_n)}{2\mu}}_{\text{air}} + \frac{\omega_n}{2}\Big[\underbrace{\delta_b\,s_n + \delta_t(\omega_n)\,s_n}_{\text{bending}} + \underbrace{1/Q_d}_{\text{crystal}} + \underbrace{\delta_w(1-s_n)}_{\text{winding}} + \underbrace{1/Q_e}_{\text{ends}}\Big], \qquad s_n=\frac{Bn^2}{1+Bn^2}.$$

- **Air.** The string drags air along. $R$ is Stokes's drag on a cylinder of the string's outer diameter, and $\mu$ its mass per metre. It
  needs no constant. It takes between 31% (C8) and 72% (G2) of what a wire by itself loses in its first partial.
- **Bending.** Steel that is bent back and forth warms a little. $s_n$ is the share of a partial's stiffness that comes from bending ($B$ is
  the usual inharmonicity). It is small for low partials and grows with the pitch, up to 0.84 on A0 and 0.15 on C8. $\delta_b$ is the steel's
  loss per cycle. $\delta_t$ is the part due to heat flowing across the wire, which follows from its thickness.
- **Crystal defects.** Dislocations in the steel move with the tension and take a fixed fraction per cycle, written as a quality factor $Q_d$.
- **The winding.** On wound strings the copper turns rub. This too is a fixed fraction per cycle, $\delta_w$.

The first three are Valette's law, as Paté, Le Carrou and Fabre (2014) use it for guitars. The fourth has the form of Woodhouse (2004). The
fifth is mine: it stands for what is lost where a string passes over its pins and in the felts beside it, until milestone 10 models that.

### 3.2 The constants

| Constant | Proposed | What speaks for it |
| --- | --- | --- |
| $Q_d$, the wire | 20,000 | Published values run from 5,500 (a guitar string, fitted) to 80,000 (brass). Weinreich's piano string (311 Hz, 1977) rang on at under 2 dB per second, which asks for more than 6,600, and the string of the next paragraph for more than about 15,000 |
| $\delta_b$ | $5\cdot10^{-4}$ | For metal strings the literature gives $10^{-4}$ to $10^{-3}$ (Paté and others, 2014). The string of the next paragraph allows $1.3\cdot10^{-3}$ at most, and two measured pianos fit best with this |
| $\delta_w$ | $5\cdot10^{-5}$ | No measurement on a piano. Woodhouse's three wound guitar strings have 2 to $7\cdot10^{-5}$, but their cores are nylon |
| $Q_e$, the ends | 20,000 | Two measured pianos, at the end of this section |

**The wire.** One piano string has been measured by itself. Ege and Chaigne (2007) held 28 cm of it between massive ends and recorded how
twenty of its partials die, from 810 Hz to 17 kHz. The rates climb to 84 per second at 11.7 kHz and are back at 15 at 14.4 kHz. The authors
take the climb for the string's own loss. But that would not fall again higher up; a resonance of the ends does. So each rate is a ceiling for
the wire's own loss. With these constants, without $Q_e$, the law stays under all twenty, by 12% at least (`t7_measured_string.txt`).

**The ends.** What more a string loses in a piano can be read from pianos: from the decay of 1,511 partials over all 88 notes of one (Cheng,
Dixon and Mauch, 2015), and from five notes of a Yamaha concert grand (Lehtonen and others, 2007). Our strings, on the full board with the
approved plate and uneven unisons (6), went the same way. 1 is as in the real piano, good to about 30% (`t8_two_pianos.txt`).

| | Partials below 1.6 kHz fall, first two seconds | 1.6 to 3.2 kHz | 3.2 to 6.4 kHz | A whole note rings, first six seconds |
| --- | --- | --- | --- | --- |
| The wire alone | 0.90 times as fast | 1.12 | 0.89 | 1.10 times as long |
| Wire and ends, *proposed* | 1.03 | 1.29 | 1.12 | 0.96 |
| The same with twice the loss in bending | 1.06 | 1.48 | 1.30 | 0.96 |
| The lossy end of 3.3 | 1.34 | 2.23 | 2.08 | 0.80 |

So the lossy end is out. The wire alone lets notes ring too long, their first partials by 30%, against 16 with the ends' share. I let that
share go with the pitch, like the crystal's. About as much of it fits; a little less would, too. Bending shows in the partials that bend most:
ours lose 1.2 to 1.3 times what the real ones do, and 1.5 times with twice the constant. Below $5\cdot10^{-4}$ the comparison cannot tell. One
note of a modelled Steinway D, C#5 (Chabassier and others, 2012), asks for 1.7 to 2.5 times ours between 1 and 5 kHz. On the measured piano
the notes around it fall just as ours do. The table of strings (6) holds the sum $1/Q_d+1/Q_e = 1/10{,}000$.

### 3.3 What changes

Time for one partial to fall by 60 dB, with the bridge held still. The lossy end of what is published has $1/Q_d+1/Q_e$ = 1/5,500,
$\delta_b = 2\cdot10^{-3}$ and $\delta_w = 7\cdot10^{-5}$.

| Partial | Today | Proposed | The wire alone | Lossy end |
| --- | --- | --- | --- | --- |
| A0, 30th (853 Hz) | 21 s | 13 s | 18 s | 6.6 s |
| A0, 96th (3.5 kHz) | 8.9 s | 1.8 s | 2.2 s | 0.6 s |
| C4, 1st (262 Hz) | 14 s | 44 s | 60 s | 31 s |
| C4, 10th (2.7 kHz) | 8.8 s | 5.6 s | 8.5 s | 2.8 s |
| C6, 1st (1.05 kHz) | 7.3 s | 14 s | 21 s | 8.8 s |

On the instrument the bridge takes most of a low partial's energy, so no low note rings for a minute. What you hear is in the sideways motion
and in the bass's upper partials, where the bridge takes little and the string's own loss decides. Struck at 6 m/s on the whole soundboard,
today and with all of this ADR's changes. (This table and page one are from before the last change of the constants: the wire alone,
$\delta_b = 10^{-3}$. They are measured again after question 2.)

| Today → this ADR | A0 | C2 | C3 | C4 | C5 | C7 |
| --- | --- | --- | --- | --- | --- | --- |
| Level after 3 s against the first 0.1 s, dB | −24 → −18 | −30 → −23 | −37 → −31 | −46 → −38 | −44 → −31 | |
| Fall of the late tail, dB per second | 4.4 → 2.0 | 6.3 → 3.6 | 7.8 → 3.2 | 6.3 → 3.1 | 8.1 → 6.2 | |
| Centre of the spectrum after 1 s, Hz | 216 → 157 | 298 → 223 | 763 → 461 | 1,332 → 1,153 | 948 → 770 | 2,054 → 2,091 |

Three consequences: the instrument takes longer to come to rest; T8 and T9, on timbre and on sympathetic strings, are measured again; and G1's
eighth partial, which no damper stops because it has a node there, rings for 32 s instead of 20.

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

In cents, both strings tuned to the same first partial. This is real physics at no cost while playing, so I recommend it, even though few ears
will catch it. Test T6 allows half a cent, and at the 20th partial of A0 the old formula is 1.3 off, so T6 and T10 should take the rod.

What this leaves out is larger in the bass: the two to four centimetres of bare wire at each end of a wound string raise the 60th partial by
16 to 51 cents (roadmap 5.4). Such strings are computed offline, with the body at milestone 10a, and enter by section 6's table.

## 5. How many partials

Today we keep every partial below 16 kHz, but at most 96 in each direction. The limit cuts the 22 lowest keys, A0 to F#2. On A0 it ends the
string at 3.5 kHz, where the real one goes on. Struck at 6 m/s and heard at 2.5 m, the part we leave out has 34 dB SPL in the first quarter of
a second, against 84 for the whole note. That is quiet, but the ear is most sensitive there and in silence hears down to −3 dB. On C2, where
it starts at 9 kHz, it has −2. Between 16 and 21.6 kHz C6 has the most, 5 dB, and hearing needs 66 there.

So I recommend all partials below 16 kHz: with the rod's frequencies 22,998 instead of 18,300. Keeping the limit leaves the lowest octave's
attack a little dull. Going up to 0.45 of the sample rate, as the roadmap has it, adds another 4,800 that nobody can hear.

## 6. The string as a table

One day a string will be measured data: its scaling, its bare ends, its losses. So the piano's builder reads a table, and formulas are one way
to fill it. Each record of its `PianoString` describes one direction of one string: per partial the frequency, the decay rate, the mass, the
shape at the hammer and at the damper, and the pull on the bridge, and the end's mass and stiffness.

**No two strings alike.** Until now every triple was tuned +1, 0 and −1 cent, and all partials of all notes beat in one pattern that sweeps
down through the sound. On 2026-12-23 you chose, by ear, strings that each have their own pitch and stiffness. The pitches are a fixed table,
with 1.5 cents between the highest and the lowest string of a triple on average, as expert tuners leave a grand (*Physics Today*). The
stiffness $B$ differs by 1.5% rms. That is an estimate, because I found no measurement of a unison's strings one by one: wire made to a
hundredth of a millimetre differs by up to 1.3 to 2.5% in $B$, and half a millimetre of speaking length adds 0.3% at C4 and 4% at C8.

Milestone 4 adds to that record $\kappa_n$ for each partial (`stretch_per_m`, in 1/m) and $1/L$ for the end (`end_stretch_per_m`). And it adds
one record per string for what the two directions share:

| New field | Unit | What it is |
| --- | --- | --- |
| `stretch_stiffness_n_m` | N/m | $c$. From $EA/L$, or less if the bridge gives or the string slides over its pins |
| `rest_tension_n`, `stretch_limit_n` | N | $T_0$, and the rise at which the tension stops growing (default $T_0$) |

The formulas that fill the records get five inputs more: the winding's diameter, the steel's shear modulus, and the losses' three constants.
The factors of sections 2.5 and 7 are not data. They depend on the sample rate and are computed at plan time.

## 7. How the blow reaches the partials

A mode driven away from its own frequency answers too strongly or too weakly under the trapezoidal rule. ADR-0005 corrected this at the
dampers with a factor $1/\cos x_n$ on each partial's weight. It left the place where the hammer strikes alone, because under a felt that
stiffens as it is pressed nobody had checked it (its Q5). I have checked it on all 88 keys against 768 kHz. Here $x_n$ is half the angle
partial $n$ turns through in one *contact step*, which on a key with small steps is one of these. Right after the blow:

| At 6 m/s | A0 | E1 | C2 | G2 | C3 | C4 | C5 | C6 | C7 | C8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Contact steps per sample | 1 | 1 | 1 | 2 | 1 | 2 | 2 | 2 | 2 | 4 |
| Partials' levels, plain, dB | 0.17 | 0.25 | 0.45 | 0.23 | 0.88 | 0.65 | 0.49 | 0.47 | 0.47 | 0.21 |
| the same, corrected | 0.08 | 0.13 | 0.25 | 0.15 | 0.59 | 0.57 | 0.48 | 0.30 | 0.63 | 0.22 |
| Contact time, plain, % | −0.02 | −0.04 | −0.08 | −0.03 | −0.20 | −0.07 | −0.19 | −0.20 | −0.57 | −0.34 |
| the same, corrected | −0.04 | 0.02 | 0.04 | 0.02 | 0.08 | 0.04 | −0.01 | 0.00 | 0.21 | 0.05 |

The levels' errors are root mean squares over the partials within 50 dB of the loudest. Over all 88 keys the error of the levels falls from
0.95 to 0.63 dB and that of the contact time from 0.33% to 0.13%; the levels come out better on 84 keys. At 3 m/s it is 0.90 against 0.61 dB.
Test T7 still holds: C4's contact lasts 2.47 ms at the softest blow and 1.83 at the hardest, falling all the way.

So I recommend the dampers' correction for the hammer too. It also saves small steps. Their number follows from a rule (ADR-0002 6.7): at 6
m/s no octave band may be off by more than 1 dB. Read in the force on the bridge, that asks for them on 41 keys today, 100 steps in all; on 33
keys with this ADR's strings and plain weights, 82 in all; and on 33 with the correction too, but 73 in all.

## 8. One form for strings and drumheads

A drumhead stretches as a string does. Its stretch is the area it gains, $S=\tfrac12\int|\nabla w|^2dA$. In the modes of an ideal head this is
again $\tfrac12\sum\kappa_nq_n^2$, with $\kappa_n = k_n^2\int\phi_n^2dA$, and if the film shares the stretch evenly its tension rises by $cS$
with $c = Eh/(2(1-\nu)A)$, $h$ being its thickness. Then all of section 2 holds, the proofs too. I ran a 12-inch head through the same
compiled step, unchanged and without a cap, struck by a beater at 5 m/s. The tension nearly triples, the pitch starts 0.9 of a semitone high,
and the glide stays within 0.15 cent of the reference. One pass per sample was enough throughout, the blow included.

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
| the same ten under their hammers, for 1 to 3 ms | 31.3 | 9.5 |
| the same ten released while loud, for up to 0.12 s | 13.0 | 6.8 |
| the ten highest keys under their hammers | 11.5 | 3.9 |
| every string of the piano loud | 34.0 | 14.1 |
| The losses, the rod, the table, the blow's factor and all others | 0 | 0 |

The partials' work is taken to run 3.5 times as fast on four threads. The scalars and the repeated solutions of the bridge (0.28 µs) stay on
one. The scalars are timed for ringing strings, some 20 ns each; for blows and falling dampers they are counted. A blow on a damped string,
which is rare, costs up to half as much again, by count. All this comes on top of milestone 3. There the strings alone, on a synthetic board
and without small steps, take 33.4 µs on one thread and 14.3 on four, and 41.3 and 21.0 while eight hammers touch. The assembled piano takes
75 at rest on one thread and 82 with eight keys ringing; nobody has measured it on four, and two savings are still to come. Beside the strings
alone the new partials leave 4.6 µs of a sample on four threads, enough for some 80 loud strings or 30 notes. A fortissimo passage with the
pedal down can ask for more. This ADR sets no limit on the number of loud strings: a live one would make a render differ from what was played.

## 10. Tests

| Test | Passes when |
| --- | --- |
| T2, with the force on | the energy of a lossless struck key drifts by less than $10^{-7}$ in 10 s, on nine keys from A0 to C8 |
| T3, with the force on | every step balances to $10^{-9}$ of the note's energy (2.6), and no step's error exceeds its bound by more than rounding, $10^{-10}$ of that energy: a loud key, a chord of ten with its hammers down, a damper falling and half falling on loud strings, a key struck while its damper is down or half down, a string leaving and taking up the force, a new plan and a retune on loud strings. After a blow on a damped string its energy is within 0.1 dB of a stored computation at 384 kHz |
| T4, more scenes | 1,000 more, half of them the worst kind of 2.6: random keys struck again and again at up to 100 m/s with up to ten times the physical force, dampers on some: finite, energy never above what the blows put in and 2.7 and 2.8 book, no step taken above its tolerance, the slower method asked for in none |
| T6, T10 (changed) | a string alone: every partial to 16 kHz within 0.5 cent of the rod's frequencies; under a sweep of the tension within 1 cent of the rod's at the moment's tension |
| T21, more scenes | a loud chord, a loud key with small steps and a release are bit-identical at 1, 2, 3, 4, 6 and 8 threads and for blocks of 1 to 1,024 samples |
| New: stretch | A0, C2, G2, C3, G3, C4, C5, C6, D#6, C7 at 6 m/s, at 44.1, 48 and 96 kHz: the glide of partials 1 to 3 within 0.1 cent of a stored reference between 60 and 600 ms (0.2 with the rule of 2.8); the sideways share within 0.4 dB over a second, for partials within 60 dB of their peak; over the first half second the spectrum of the bridge's force from 8 to 16 kHz, smoothed over 20 Hz, no more than 0.3 dB rms further from its reference than the string without the force is from its own (plain weights miss this by 3 to 9 dB at 48 kHz on every key but C7); at most 1.02 passes per sample after the strike |
| New: losses | with the bridge held, each partial's $T_{60}$ within 1% of the law on every key |
| New: blow | all 88 keys at 6 m/s with today's numbers of small steps, 0.25 ms after the hammer has left, against the same key at 768 kHz: over the keys the partials' levels within 0.7 dB rms and the contact times within 0.2% rms (plain weights: 0.95 and 0.33); no contact time off by more than 0.8% |
| New: hammers that cannot touch | the exact test runs beside the engine's bound, made as 2.9 says, on loud strings: no missed contact |

The references are made once by the prototype at 192 kHz, a program independent of the engine, and committed as small tables of numbers. A
unit test of the step compares it with a single partial, whose motion has a closed formula (Duffing's oscillator).

## 11. The text to approve

**DESIGN.md, "Settled decisions", mode discretization:** the list "(the dampers', the strings' coupling to the bridge, the board's ports)"
becomes "(the dampers', the hammers', the strings' coupling to the bridge, the board's ports)", and after "the modes keeping their modal mass"
comes "; the stretch force has weights of its own (ADR-0006)".

**"Discretization (fixed)",** in the resonance anchor's item, instead of "The hammer's contact port stays plain until … (ADR-0005 Q5)":

> The hammer's contact port takes it too, with x\_n at the rate of its contact steps (ADR-0006). The stretch force's weights are kappa'\_n =
> kappa\_n tan x\_n / (x\_n cos^2 x\_n), x\_n at the rate at which the force acts, so that every partial's pitch follows the tension as the
> string's does. Held over the K sub-steps of a ringing sub-stepped string: kappa\_n (tan x\_s / x\_s)^2 2 x\_n / sin 2 x\_n, x\_s = x\_n / K.

**"Port contract",** after the item on `Y0`:

> - A resonator with a global nonlinearity (a loud string) adds to its flows a part that is not affine in the efforts. Its `Y0` stays the
>   constant one. The rest enters the solve as a known term and is asked again until the energy it leaves out is under the step's tolerance
>   (ADR-0006).

**"Global nonlinearities (per resonator, control rate)"** becomes "Global nonlinearities (per resonator)". Its first item is replaced by the
text below. The second begins "A change of the rest tension by a control: mode frequencies are recomputed from the resonator's own dispersion
relation at the new tension; the stiffness term does not scale with T." and goes on as it is:

> - Stretch of strings and drumheads (every sample, ADR-0006): S = 1/2 sum kappa'\_n q\_n^2, for a string over both directions and with u\_b^2
>   / (2 L) for its bridge end; energy V = c S^2 / 2, and beyond a rise of the tension that the table sets (T0 for strings) a straight line;
>   force -tau kappa'\_n (step-mean q\_n) with tau = (V(S+) - V(S)) / (S+ - S). It conserves energy exactly and has one solution (proved but
>   for the sub-steps under a hammer). A string under 1e-4 T0^2 / c of energy steps without it.

**"Strings":** the physical inputs add "the winding's diameter, the shear modulus and three loss constants". After the formula, which stays as
the thin wire's, and instead of the items on loss and on modes:

> The engine uses the thick string's frequencies: hinged Timoshenko, with the winding's rotary inertia (ADR-0006). At the 96th partial of A0
> they lie 33 cents below the formula.
>
> - Loss per mode: the sum of air drag, bending, thermoelastic, dislocation and winding losses and a share for the string's ends (ADR-0006
>   section 3), from the string's geometry and its three constants, calibrated at M10.
> - Modes: every partial below min(16 kHz, 0.45 fs). About 23.0k string modes in total (234 strings, two polarizations each).

In the item on controls "pitch follows the formula" becomes "pitch follows the thick string's law". **"Per-sample schedule",** step 3 ends "…,
and a loud string's answer asked again (ADR-0006)". **Elsewhere:** 18.3k becomes 23.0k in "Parameter tiers" and "Performance budget". The
membranes' item says "The stretch force gives the downward pitch glide …, with a c chosen for the lowest modes (ADR-0006)". M4's row says "the
strings of ADR-0006" for "piano-string tension modulation", and its definition of done adds "ADR-0006's tests pass". The risk "Bass modal
truncation" goes. The list of papers gains those named at the end of this ADR. **Tests:** T2, T3, T4, T6, T10 and T21 as section 10 words
them, its four new rows with the next free numbers, and in T22 "the stretch force's weights: a small constant tension moves each partial's
pitch as it moves the string's, within 1e-9 of the shift (1e-5 with losses), after a control has moved it too".

**Notes in older ADRs,** a sentence each that points here: ADR-0001 section 1 (a loud string's flows are not affine) · ADR-0002 6.5 to 6.7 (a
loud key's small steps are run again at the bridge's answer instead of superposed; the bound on closing contacts uses the string's whole
energy; the table of small steps is new) · ADR-0003 4.3 and 4.4 (the solver alone knows the bridge's motion with a loud string; S3's extra
term; the same bound; the audit's places) and section 15, requirement 10 (the rule of 2.8, with its energy booked) · ADR-0005 Q5 (answered).

## 12. In what order to build it

In five branches. (1) The table's new fields, the loss law, the rod's frequencies and the partials without the limit: no new code runs while
playing; T6 and T10 change, T8 and T9 are measured again, T21's frozen reference is taken anew once. (2) The blow's factor, with T7, its new
test and the table of small steps again. (3) The force on the serial step, for keys without small steps: sums, scalars, bound, slower method,
energy, the rule for soft strings; T2, T3, T4. (4) The keys with small steps, and dampers. (5) The threads, T21, the benchmarks.

## 13. What remains uncertain, and what is left out

- **How large the glide is on a real piano.** I have found no measurement. The bridge gives a little along the string, which takes 2 to 5% off
  the tension's rise (`artifacts/adr0009/out/n18_give.txt`). A wire that slides over its pins shares the rise with its silent ends: 13% less
  at C2, 50% at C7, if it slides freely (roadmap 5.5). So the glide may be a tenth smaller than in 2.2, at the top up to half. If a recording
  says so, `stretch_stiffness_n_m` goes down and nothing else changes.
- **The loss constants** (3.2): one string was measured by itself, none with a winding, and the ends' share is fitted to two pianos.
- **The price of a blow** on the keys with small steps (section 9). In a trial the bridge's solution learned from the last two runs how each
  felt answers: 2.6 runs instead of 2.8. With ADR-0016 one run looks possible; that is not designed.

## Recordings

In `artifacts/adr0006/audio/`. Each file has the note as it is today, half a second of silence, and the note after the change, at the same
gain: one key alone, on the whole soundboard, without room or case noise.

- Everything proposed here: `A0_ff_all.wav`, and the same for C2, C3, C4, C5 and C7 (6 m/s); `A0_mf_all.wav`, `C4_mf_all.wav` (2 m/s). The
  force alone: `C3_ff_1_stretch.wav`, and the same for C4 and C5. The losses alone: `A0_ff_2_loss.wav`, `C4_ff_2_loss.wav`. The rod, the
  partials above the 96th and the blow alone: `A0_ff_3_thick_string.wav`, `A0_ff_4_all_partials.wav`, `C8_ff_6_hammer_port.wav`.
- For question 2, sent with it: the Prelude in C, bars 1 to 11, on the whole piano, today's formula against several sets of constants.

## 14. The questions

**Q1. Shall the engine compute the stretching force at every sample, in the exact form of section 2, for strings and later for drumheads?**
(a) Yes, *recommended*: the only form here that keeps the energy exactly and gets both the glide and the exchange right. It brings a factor in
the mode discretization (2.5), an exception in the port contract (2.9), and section 9's cost. (b) DESIGN.md's retuning at control rate:
cheaper; most of the glide, but the tail's balance off by up to 1.7 dB. (c) No force: loud notes start on pitch.

**Q2. Shall the physical loss law replace the fitted formula?** (a) Yes, with the wire's own constants and a share for its ends (3.2),
*recommended*: nearest to two measured pianos. (b) Yes, with the wire's alone: notes ring a little too long. (c) Yes, with the lossy end: they
die too soon, by a fifth to a third. (d) Keep $b_1 + b_2\omega^2$ until milestone 10.

**Q3. Shall the partials have the rod's frequencies?** (a) Yes, *recommended*: free, and right. (b) Keep the thin wire's formula.

**Q4. How many partials?** (a) All below 16 kHz, *recommended*: 22,998 instead of 18,300, 6.8 µs more on one thread and 1.9 on four. (b) At
most 96, as now. (c) All below 0.45 of the sample rate, as the roadmap has it: 27,788, the last 4,800 of which nobody can hear.

**Q5. Shall the hammer's blow take the same correction as the dampers' pull?** (a) Yes, *recommended*: on average it takes a third off the
errors in the partials' levels, it saves a tenth of the small steps, and it closes ADR-0005's open question. (b) Leave it as it is.

**Q6. May a string drop the force when it is too soft for it to matter?** (a) Yes, below $10^{-4}\,T_0^2/c$, *recommended*: less than 0.2
cent, and beats that run a little differently (2.8). (b) Lower, at $10^{-5}$: closer still, but strings stay loud 2 to 25 times as long. (c)
Never: every string always costs the loud rate.

**Q7. Shall section 11's text go into DESIGN.md, and its notes into ADR-0001, 0002, 0003 and 0005?** (a) Yes, *recommended*. (b) With changes.

## Papers

G. F. Carrier, "On the non-linear vibration problem of the elastic string" (1945). G. Weinreich, "Coupled piano strings", JASA 62 (1977), and
[his lecture](https://www.speech.kth.se/music/5_lectures/weinreic/motion.html). J. Woodhouse, "Plucked guitar transients", Acta Acustica 90
(2004). K. Ege and A. Chaigne, ["End conditions of piano strings"](https://arxiv.org/abs/1101.4511) (2007). B. Bank, "Energy-based synthesis
of tension modulation in strings", DAFx (2009). A. Paté, J.-L. Le Carrou and B. Fabre,
["Predicting the decay time of solid body electric guitar tones"](https://hal.archives-ouvertes.fr/hal-01461740/), JASA 135 (2014). J.
Chabassier, A. Chaigne and P. Joly, ["Modeling and simulation of a grand piano"](https://inria.hal.science/hal-00768234v1), INRIA report 8181
(2012). H.-M. Lehtonen, H. Penttinen, J. Rauhala and V. Välimäki, "Analysis and modeling of piano sustain-pedal effects", JASA 122 (2007). T.
Cheng, S. Dixon and M. Mauch, "Modelling the decay of piano sounds", ICASSP (2015).
