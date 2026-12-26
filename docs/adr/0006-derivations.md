# ADR-0006: derivations

What [ADR-0006](0006-piano-strings.md) states about the piano's strings, derived. The scripts named here (`t1_monotone.py`,
`m9_fuzz.py`, ...) and their outputs lie in its evidence folder, `artifacts/adr0006/`, which is not in the repository. ADR-0002's word
"sub-step" is used here for what ADR-0006 calls a small step.

Symbols: a string of length L, rest tension T0, mass per length mu, core section A, Young's modulus E; q_n, v_n its
partial n's coordinate and speed in one direction; u_b, v_b its bridge end's displacement and speed; T the time step;
a bar over a quantity is the mean of its values at the step's two ends; + marks the step's end. x_n = omega_n T / 2.
Written t^, q+^ and so on, a hat marks what the pass over the partials finds at the predicted tension.

## 1. The energy of stretching

A string at slope y'(x) is longer than at rest by

    S = 1/2 integral (y_v'^2 + y_h'^2) dx     [m]

to second order in the slope, both directions counted. Let xi(x) be the lengthwise displacement and g = y'^2/2. The
strain is e = xi' + g - xi' g - g^2/2 + ..., the energy per length T0 e + EA e^2 / 2. With both ends held, integral
xi' = 0. Minimizing over xi for a slow transverse motion (the lengthwise waves have settled) gives

    U = T0 S + (EA - T0)^2 S^2 / (2 EA L) + T0 (1 - T0/EA) / 2 integral g^2 dx.

For a uniform slope the last two terms add to (EA - T0) S^2 / (2L). In general the last one differs from its uniform
value by T0 (1 - T0/EA) / 2 (integral g^2 - S^2/L), which is the fraction (T0/EA) (L integral g^2 / S^2 - 1) of the whole
quartic term. T0/EA is 0.2 to 0.7% here. The second factor says how concentrated the slope is, large while the blow is one
short pulse on a long string: 5.5, 3.6 and 2.5% of the force on A0 at 1, 5 and 20 ms after a 6 m/s blow, 2.2% on C2 at
1 ms, 1.4% or less from C3 up (`t10_shape.txt`). The engine's law keeps the uniform form:

    V(S) = c S^2 / 2,   c = (EA - T0) / L  [N/m],   tension rise tau = V'(S) = c S.

If the ends give a little along the string (the bridge, the plate, wire sliding over its pins), EA/L becomes
K_ax = 1 / (L/EA + C_ends) and c = K_ax (1 - T0/EA). K_ax is data, one number per string.

Left out: the lengthwise waves themselves (their first mode lies at 400 Hz on A0 and at 1.4 kHz on F#2, so there the
tension is not uniform at higher frequencies: ADR-0009), and the part of the quartic term above.

## 2. In modes, with a moving end

y = sum q_n sin(n pi x / L) + (x/L) u_b in each direction (ADR-0001 3). The cross terms integrate to zero because
integral cos(n pi x / L) dx = 0, so

    S = sum over directions [ 1/2 sum_n kappa_n q_n^2 + u_b^2 / (2L) ],   kappa_n = n^2 pi^2 / (2L)   [1/m].

S is a sum of squares: S = q^T P q / 2 with P diagonal and positive. The force of the stretch is -V'(S) grad S:
-tau kappa_n q_n on partial n and -tau u_b / L on the end.

## 3. One step

Use the force at the mean displacement, with one mean tension per string and step:

    f_n = -tau_bar kappa_n qbar_n,   f_b = -tau_bar ubar_b / L,   tau_bar = (V(S+) - V(S)) / (S+ - S) = (c/2)(S + S+).

Work over the step: sum f_n (q_n+ - q_n) + f_b (u_b+ - u_b) = -tau_bar (S+ - S) = V(S) - V(S+), because
qbar (q+ - q) = (q+^2 - q^2)/2. The string gets back exactly what the stretch stored, at any amplitude and any T.

Both directions see the same kappa_n, so partial n's angular momentum m_n (q_v v_h - q_h v_v) changes only by what the
bridge, the hammer and the losses do. (How fast the plane turns is another matter: section 9's last paragraph.)

If the tension used, t, is not exactly tau_bar, the step's energy is off by (S+ - S)(tau_bar - t), and by nothing else.

## 4. Exactly one solution

Unknown: the mean speeds v = vbar. q+ = q + T v, qbar = q + T v / 2. Write F(v) = tau_bar(S, S+) P qbar and tau' for
d tau_bar / d S+. Then

    J = dF/dv = T tau' (P qbar)(P q+)^T + (T/2) tau_bar P.

For any x put a = q^T P x, b = q+^T P x. Since qbar = (q + q+)/2,

    x^T J x = (T/2) tau' (a b + b^2) + (T/2) tau_bar x^T P x >= (T/2) [ tau_bar x^T P x - tau' a^2 / 4 ],

because a b + b^2 >= -a^2/4. By Cauchy and Schwarz a^2 <= (q^T P q)(x^T P x) = 2 S x^T P x. So

    x^T J x >= (T/2) (tau_bar - tau' S / 2) x^T P x.                                                          (4.1)

For V = c S^2/2: tau_bar - tau' S/2 = c (S/4 + S+/2) >= 0. The stretch force is a monotone function of the mean speeds:
two different motions can never need the same step.

**With the cap.** A wire carries about twice its rest tension before it breaks. V(S) = c S^2/2 up to S_m = tau_max / c,
then tau_max (S - S_m/2). Condition tau_bar >= tau' S/2, with S_m = c = 1, s = S, p = S+:
- s, p <= 1: above. s, p >= 1: tau' = 0.
- s <= 1 < p: tau_bar = (p - 1/2 - s^2/2)/(p - s), tau' = (1 - tau_bar)/(p - s). The condition is
  D = p^2 - p s - p/2 + s/4 - p s^2/2 + s^3/4 + s^2/2 >= 0. At p = 1, D = 1/2 - 3s/4 + s^3/4, which falls to 0 at s = 1;
  dD/dp = 2p - s - 1/2 - s^2/2 >= 0 for p >= 1. So D >= 0.
- p < 1 < s: the condition is tau_bar (s/2 - p) + p s/2 >= 0. If p > s/2, tau_bar <= 1 <= s gives
  tau_bar (p - s/2) <= s (p - s/2) <= p s/2, since p <= s. So it holds.

**The whole step.** The masses add the strictly monotone term (2/T) m v, the springs and losses of the linear parts
monotone ones, the hammer's felt a monotone one (its force never falls as the compression at the step's end rises,
ADR-0001 5.4), and connections that conserve power keep a sum of monotone maps monotone. The sum is strongly monotone (it
grows at least as fast as the masses' term), so the step has exactly one solution, for any number of strings, contacts and
bridge rows, at any amplitude and any T.

**A ringing sub-stepped string** (section 8's held force). Take two candidate motions with held bridge speeds vh1, vh2 and
held stretch forces f1, f2. Both start from the same state, so their difference starts from zero and obeys the linear map: a
passive string at rest, driven by df and d(vh). It can only have taken energy in,

    T dR . d(vh) + df . dq_K = H(difference) + losses >= 0,

R being the linear pull at the end. As a function of q_K the held stretch force is minus the F above, so df . dq_K <= 0 by
(4.1), and T dR . d(vh) >= 0: the string's answer to the bridge is monotone, and with the bridge's masses strongly so. One
solution again.

**The sub-steps of a strike** (one tension per sub-step). The proof does not carry over: from the second sub-step on two candidate
motions no longer start from the same state. Tested instead: 1.6 million random states of a string without its hammer, K from 2 to 8,
and 60,000 pairs under a hammer, K from 2 to 5, showed no second solution and no falling answer. (A search that was free to make the
end's own mass far smaller than a real string's found one falling answer, with the cap.) Within one sub-step, with the bridge's speed
given, the proof does hold; what is open is only the K of them together with the bridge.

Checked: `t1_monotone.py` (J against differences; (4.1) on 200,000 cases; pairs; the cap on 1,000,000 cases).

The proof needs only that S is a positive quadratic form. It holds as it stands for a drumhead (section 10).

## 5. One string at a given tension

With the tension t given, partial n's step is linear. From the mode's update (ADR-0001 2.1) with y0_n its response,
vfree and qfree its mean speed and displacement with no force, h_n = y0_n kappa_n:

    qbar_n = rho_n (qfree_n + (T/4) y0_n f_n),   vbar_n = vfree_n + y0_n f_n / 2 - t h_n qbar_n / 2,
    rho_n = 1 / (1 + (T/4) t h_n),

f_n the partial's outside force: w_n F from the hammer, -M_qb,n delta / T from the end's acceleration
(delta = v_b+ - v_b). For a flexible string (T/4) y0_n kappa_n = x_n^2 cos^2 x_n / T0 with plain weights and
x_n tan x_n / T0 with section 9's: 0.07 / T0 at 4 kHz and 1.8 / T0 at 16 kHz, at 48 kHz. So rho_n differs from 1 by at
most a few percent at ff, and only at the highest partials.

**No extra column.** Scale each partial's coordinate so that kappa_n = 1 (its mass becomes m_n / kappa_n, its weights
w_n / sqrt(kappa_n)). Then h_n = y0_n, S = 1/2 sum q_n^2, and the loop reads no more memory than a linear string's.

## 6. The string's own equation, and its bridge

The unknown tension solves one scalar equation, t = tau_bar(S, S+(t; F, delta)). S+ falls slightly as t rises:
dS+/dt = -(T/2) sum kappa_n q+_n h_n rho_n qbar_n, so a fixed-point step contracts by about 2 t <(T/4) h_n>: 7e-6 to
2e-4 at ff (`t4_contraction.py`).

A pass over the modes at a predicted tension t^ gives, for each string,

    A_b = sum M_qb h qbar,         A_w = sum w h qbar,            S_f = S+ with no outside force,
    A'_b = dA_b/dt = -(T/4) sum M_qb h^2 rho qbar  (A'_w alike),  B_b, B_w = sum (M_qb or w) h rho q+,     S' = dS+/dt,

and S+ is an exact quadratic in the efforts at t^. Write e_w = F for the hammer's force and e_a = -delta_a/T for the end's
acceleration in direction a, and for any two ports x, y (weights M_qb or w)

    C_xy = (T/4) sum x y y0 h rho,       Q_xy = (T^2/8) sum x y y0 h rho^2,

    S+ = S_f + S' (t - t^) + sum_a u_b,a+^2 / (2L) + (T/2) sum_x B_x e_x + sum_xy Q_xy e_x e_y.

So the string's answer to any (F, delta) costs scalars only: its tension t, what the stretch adds to its pull on the bridge,

    dR_a = -(t/T) [A_a + A'_a (t - t^) + sum_y C_ay e_y] + t ubar_b,a / L,

and what it takes from the strike point's speed, dv = -(t/2) [A_w + A'_w (t - t^) + sum_y C_wy e_y]. The bridge
and the contacts are solved with today's constants (Y0, Z, G, the bridge's inverse) and dR, dv as known terms.

**The scalar equation.** S+ is linear in t to the order kept, S+ = S_0 + S' (t - t^) with S' <= 0 for an ordinary motion, so
below the cap t = (c/2)(S + S+) has the closed form t = (c/2)(S + S_0 - S' t^) / (1 - (c/2) S'). Near or past the cap it is
solved by Newton inside the bracket [0, tau_max], which always holds a root because the mean tension lies between those two.

**Its answer to a force.** The contact solve needs dt/dF = m (dS_0/dF + (t - t^) dS'/dF) / (1 - m S') with m = d tau_bar / d S+. Under
the cap m = c/2. Where the cap cuts between S and S+, with S_m = tau_max / c,

    m = (c/2) ((S_m - S) / (S+ - S))^2                          for S < S_m < S+,
    m = c (S_m - S+) (S - (S_m + S+)/2) / (S - S+)^2            for S+ < S_m < S,

and past it m = 0. With c/2 used there too, the alternation of contact and tension overshoots when a very loud string meets a stiff felt, and
on some of the highest keys, at three times the physical force and 85 m/s or at ten times and 50 m/s, it never came to rest. That was the
one way in which the check of round 2 could break the scheme; with the m above all of its scenes, and 4,000 more of the same kind
(`m22_corner.txt`), settle within nine passes.

**The constants C.** C_bb = (T/4) sum M_qb^2 y0 h rho depends on the state through the tension alone, since y0, h and M_qb
are data: expanded in t it is sum_k M_k (-t)^k with M_k = (T/4)^(k+1) sum M_qb^2 y0 h^(k+1) from plan time, and Q_bb = (T/2)
sum_k (k+1) M_k (-t)^k. Four terms are used for a string that only rings (t is at most a few percent of T0 there). For a
string the hammer touches the sums B, C and Q and their slopes in t are taken in the pass at t^, because its tension moves
by tens of percent in the extreme cases, and the contact is told d(dv)/dF. The same is done for every string from the second
pass of a step on: what the series leaves out does not shrink when the guess gets better, so without this a very loud
ringing string could never settle. For a ringing string's first pass B is taken at t^ only, and the bound has a term of
first order in t - t^ for it, (T/2) |delta/T| 3.42 K_b sqrt(S + S+) |t - t^| with K_b = [sum M_qb^2 h^2 z^2 / kappa]^(1/2).

**Why few passes.** With the slopes A' the error of a pass at t^ is of second order in t - t^, and the end's motion moves S only by its
small share u_b^2/(2L) and through delta. So little comes back round the loop through the bridge or through a stiff contact, and one
pass with one or two bridge solves settles a ringing string to 1e-13 of its energy per step (`m14_acceptance.txt`).

## 7. When a step is accepted

**The bridge solve.** It uses each string's dR and dv from the solve before. The energy it leaves out is known at once,
without the modes: sum over the strings of |dR(new) - dR(used)| |vbar_b| T, and for a touched string the change of dv times
T times the slope of the felt's law times |d+ - d|. It is repeated while that is above 1e-13 of the note's energy.

**What a step may be off by.** The strings then take their own ends of the step, each at its own t. Three things may
differ from what was solved:

    d_bridge  = |R(own) - R(told)| |vbar_b| T        the pull the bridge was told against the string's own
    d_contact = |F - Phi(d, d+(own))| |d+(own) - d|  the felt's force against its law at the string's own motion
    d_stretch = |S+ - S| |tau_bar(S, S+) - t|        section 3

and the step's energy error is at most their sum. The engine must decide before it commits, since a string's commit is the
same loop as its next free pass. So the sum is bounded from scalars.

**The bound.** Write z_n = (T/4) h_n and x = t - t^. A partial's mean displacement at t is qbar(t) = qbar^ / (1 + u) with
u = z rho^ x, so

    qbar(t) = qbar^ (1 - u) + u^2 qbar(t)                                                                     exactly.

The first term is what the slopes A', S' carry. The second is what they leave out. By Cauchy and Schwarz, with
sum kappa qbar^2 <= S + S+ (qbar is the mean of q and q+) and rho <= 1:

    |sum M_qb h u^2 qbar|  <= x^2 R_b sqrt(S + S+),   R_b = [sum M_qb^2 h^2 z^4 / kappa]^(1/2)   (R_w alike with w),
    |S+ - S+(first order)| = 2 |sum kappa u^2 qbar (qbar + q+^)| <= 2 (1 + sqrt 2) z_max^2 x^2 (S + S+) = dS.

The efforts' own terms (B, C and the quadratic Q) are bounded in the same way, each by a plan-time sum times |x| or x^2
and |F| or |delta|/T; a series cut after four terms by its fifth. What the scalar equation of section 6 leaves over counts
too, as |S+ - S| times its residual: rounding, except near the cap. Before the commit only the S+ of the scalars is known,
off by up to dS from the string's own, so |S+ - S| is taken as |S+(scalars) - S| + dS. Then

    d_bridge  <= (t/T) (x^2 R_b sqrt(S + S+) + ...) |vbar_b| T,
    d_contact <= [Phi(d, d+ + e) - Phi(d, d+)] (|d+ - d| + e),   e = T (t/2) (x^2 R_w sqrt(S + S+) + ...) + e_c,
    d_stretch <= (|S+(scalars) - S| + dS) ((c/2) dS + residual),   dS with the efforts' terms,

all from numbers at hand after the bridge solve. In d_contact, d+ is the compression that the contact solve ended at, e_c how far its own
linear answer of the string was from the scalars' at the solved force, and e all that the string's own end can differ by. The felt's law
Phi is convex in d+ and never falls (its exponent is above 1), so its rise over e above d+ bounds its change on either side, also when
the solved force is zero and the felt is only about to touch. The step is accepted when the energy the bridge solve left out plus this
bound, summed over the strings, is under 1e-10 of the note's energy, a tenth of T3's. Otherwise the modes are read again
at the tension just found. `strproto.cpp` keeps the largest excess of the true error over the bound: never more than
rounding, on every note and every fuzz scene (`m9_fuzz.txt`).

The engine's contact solver stops at 1e-9 of the force (ADR-0001 5.4), the prototype's at rounding. In the engine that
remainder is one more term of d_contact: |F - Phi| as the solver leaves it, times |d+ - d|.

**When it is not accepted.** After nine passes the step is taken again from its start by iterating on the tensions with every string
eliminated exactly (section 5), until they repeat to 1e-14 of T0; an iteration whose changes do not shrink by a third goes on in halved
steps. The same holds for a sample of a key with sub-steps (section 8) when one of them does not settle or the bridge has not come to
rest after thirteen runs. There the bridge is at rest when its force times the speed it still misses is under 1e-14 of the note's
energy a step, the force counted as T0/1000 at least. No step is ever taken above the tolerance. With the slopes of section 6 no scene
has needed it. Forced on 1,360 samples of seven notes (`m23_damped_blow.txt`) and on 7,685 samples of 120 scenes of the worst kind
(`review/round3/forced_after.txt`), it always came to rest, with the energy closed to 3e-13 of the blows. (The prototype's chords,
`m26_chord_blow.py`, do not have it. They count the samples that would need it: none.)

The note's energy is what the key held at the throw, the hammer's included, until the hammer has left. From then on it is
what its strings hold, read again at every control tick, so that the tolerance falls with the note.

## 8. Sub-stepped keys

ADR-0002 6 advances a key's strings and hammer in K sub-steps of T/K under a bridge speed vh = v_b + delta/2 held over
the host step. The end then moves along u_b + j (T/K) vh. Give each sub-step its own tension, tau_j = tau_bar(S_j-1, S_j).
In sub-step j the stretch's work on the modes and on the end is -tau_j (S_j - S_j-1); over the host step V changes by
exactly what the string gave, if vh is the mean of the end's speed, which ADR-0002 6.3 already requires. The slow
equation of the end gains -<sum c_n tau_j kappa_n qbar_n> inside <F_B> and <tau_j ubar_j> / L.

One tension for the whole host step, tau_bar(S_0, S_K), also balances (the work telescopes), but it couples the last
sub-step back to the first and needs about one more pass. Hence one per sub-step while the hammer is on the strings.

**Once the hammer has left** the K sub-steps of a mode collapse to one linear map per host step (ADR-0002 6.6),
[q_K, v_K] = A^K [q_0, v_0] + B f for a force f held over the step. Put the stretch force on that map, held,

    f_n = -tau_bar kappa_n (q_0 + q_K) / 2,   tau_bar = tau_bar(S_0, S_K).

Its work is f_n (q_K - q_0) = -tau_bar kappa_n (q_K^2 - q_0^2)/2, which sums over the modes and the end to V(S_0) - V(S_K),
whatever K is. Each mode is solved in closed form, q_K = (q_free - g q_0)/(1 + g), g = tau_bar kappa_n B_q / 2, and sections
5 to 7 apply with kappa_n B_q / 2 in place of (T/4) h, B_v for y0 in the pulls, and the held bridge speed's change for
delta/T. So a sub-stepped key's loud string costs what any other loud string costs.

**One pass per sub-step under the hammer** (`step_sub1.inc`). With the bridge speed vh given, a sub-step of length h = T/K is
section 6's step without the bridge. From v0_n = a_n - c_n vh (a_n the partial's absolute speed, c_n = M_qb,n / m_n), the free
mean speed x0_n and z_n = (h/4) h_n the pass at the predicted tension t^ sums

    vc = sum w x0,   A = sum w h_n qbar^,   A' = -sum w h_n qbar^ z rho,   S_f = 1/2 sum kappa q+^2,
    S' = -2 sum kappa q+^ z rho qbar^,
    B = sum w h_n rho q+^,   B' = -sum w h_n rho^2 z (q+^ + 2 qbar^),   C = sum z rho y0 w^2,   D = -sum (z rho)^2 y0 w^2,
    Q = (h/2) sum z rho^2 y0 w^2,   E = -2 (h/2) sum z^2 rho^3 y0 w^2,

and with r = t - t^ the string answers a force F with

    S_j = S_f + S' r + (h/2) (B + B' r) F + (Q + E r) F^2 + |u_j|^2 / (2L),   t = tau_bar(S_j-1, S_j),
    speed of the strike point = vc - (t/2) [A + A' r + (C + D r) F] + (Y/2) F + psi . vh.

The hammer's contacts are solved with this speed and its slope in F, then the tensions again, until the energy left out is under
1e-13 of the note's: scalars only. Section 7's bound, with h for T, decides before the partials take the sub-step; above it the
sub-step's pass is made again at the tension found. At 6 m/s that happens on C7 alone, in about one sub-step of thirty.

**A damper under the hammer.** The felt of a damper that is down is one more port in each direction, with weights w_d and the law
e = -c (speed under the felt). The pass runs at a predicted effort e^, and with de = e - e^ the string answers

    speed under the felt = v_d + (Y_wd F + Y_dd de) / 2 - (t/2) [A_d + A'_d r + (C_wd + D_wd r) F + (C_dd + D_dd r) de] + psi_d . vh,
    speed of the strike point: + Y_wd de / 2 - (t/2) (C_wd + D_wd r) de,
    S_j: + (h/2) (B_d + B'_d r) de + (Q_dd + E_dd r) de^2 + 2 (Q_wd + E_wd r) F de,

the new sums being those above with w_d in place of one w or of both. e follows from F and t by one division, so the hammer's contacts
are solved as before. The bound gains the felt's speed error times (|e| + c times that error) h. The end feels (psi_d - sum c_n w_d,n)
e. At 6 m/s, from A0 to C6, with the damper at a quarter and at its full weight, this gives the iterated solution to 6e-9 of the
loudest partial, the strings' energy after the blow to 0.03 dB of a computation at 384 kHz, and asks for no further runs
(`m23_damped_blow.txt`). The one-pass form of keys without sub-steps has no such port. They take a blow on a damped string in this
form, with K = 1.

**The bridge.** The K sub-steps are run at a guess of vh, extrapolated from the last samples. The bridge is then solved with
today's constants: it is told R + Z_K d_delta, R the strings' own reaction at the guess. The sub-steps are run again at the bridge's
answer, from the forces and tensions of the run before. The string's end and the bridge use the same vh, so all that is lost is the
work on the difference between what the bridge was told and what the strings now say, |R_own - R_told| |vh| T. The sample is taken
when that is under half the tolerance; else the bridge is solved again. At 6 m/s this takes 2.0 runs a sample on G2 and up to 2.6
on C7 (`m14_acceptance.txt`, `m19_touch.txt`); without the force it takes two, on C8 2.4.

**How a push reaches the bridge within the sample.** Through the tension: dt = (c/2) dS, dS = (h/2) B dF, and dt pulls at the
bridge with the string's slope there. At ff this is under 0.0005 % of the push up to F#2, 0.002 % on C4 and 0.6 % on C8; the
bridge's speed reaches the strike point by the same shares (`m19_touch.txt`). It is what remains to be iterated if ADR-0016's
added partial takes the linear share away.

**A chord.** Keys struck together each make their runs at the same guess, the bridge is solved for all, and the runs are repeated until every
key's own reaction is within its own tolerance. On one point of the bridge, ten notes from C2 to E5 need 2.7 runs a sample, the ten highest
keys 2.9, and never more than four (`m26_chord_blow.txt`).

**A damper on a ringing string** (`step_ringd1.inc`). The felt is a dashpot, e_j = -c x (speed under the felt) in every sub-step, at
the point psi_d. On the collapsed map its K efforts are K more unknowns for each direction (ADR-0002 6.6): each moves the free end of
the sample by e_j U_jn, and the felt's speed in sub-step j is

    p_j + sum_{i<j} l_{j-i} e_i + psi_d vh - t [AD_j + AD'_j r + sum_i C_ji de_i - CD_j dv] + (Y/2) e_j,

p_j its free speed, l the string's answer at the felt i sub-steps later, the bracket what the held stretch force takes from it (de_i
and dv what the efforts and the bridge's speed differ by from the pass's guesses). One pass is made at predicted efforts, bridge
speed and tension; the K efforts, the tension and the bridge are settled in scalars; section 7's bound decides. The felt takes
h sum c (speed)^2 >= 0 out of the string. A string that is released while loud therefore costs one pass a sample like any other, with
3 K more sums. K = 1 is a key with one contact step.

## 9. The weights' anchor

At a constant tension t the discrete partial has tan(omega_d T/2) = (T/2) sqrt(W^2 + t kappa'/m), W = (2/T) tan x. So
d omega / dt = cos^2 x kappa' / (2 m W). The string has kappa / (2 m omega). They agree if and only if

    kappa'_n = kappa_n tan x_n / (x_n cos^2 x_n).                                                             (9.1)

With kappa' = kappa the partial's pitch moves by x cos^3 x / sin x of what it should: 0.99 at 1 kHz, 0.91 at 4 kHz, 0.68
at 8 kHz, 0.15 at 16 kHz, at 48 kHz. With (9.1) S reads a mode of energy E too high by 2x / sin 2x (1.05 at 4 kHz), which
matters little because S lives in the low partials: the mean tension comes out 0.04% (C3) to 0.24% (C5) high at 48 kHz, and
1.6% on C7, whose strings here make one step a sample (`m2_free.txt`).
The step stays energy exact and has one solution for any kappa' >= 0.

This is the answer to a tension that changes slowly. The part of the tension that swings at twice a partial's own frequency,
which turns its plane of vibration, is the mean of S at the step's two ends and so smaller by cos 2x than S itself, which (9.1) reads too
high by 2x / sin 2x. Against the string's own at the same energy that makes 2x / tan 2x: 0.99 at 1 kHz, 0.98 at 2 kHz, 0.91 at 4 kHz, 0.60 at
8 kHz, reversed at 16 kHz. No choice of one weight per partial repairs both.

**The held force's anchor.** On the collapsed map (no loss) a held force displaces the mode toward f/(m W^2) with
W = (2K/T) tan x_s, x_s = x/K, and q_K + q_-K = 2 cos(2x) q_0 + (1 - cos 2x)(f_+ + f_-)/(m W^2). With the force above, to
first order in t, d(omega T) = sin(2x) t kappa' / (2 m W^2). The string has T t kappa / (2 m omega), so

    kappa'_n = kappa_n (tan x_s / x_s)^2 2x / sin 2x,                                                          (9.2)

which is (9.1) at K = 1.

With losses both are right to second order in sigma T: on 22 keys within 2e-7 of the shift at the plan's pitch, and within 2e-6 after a
control has moved it by up to an octave (`t6_weights.txt`; without losses to rounding). While a control moves the pitch (ADR-0013) a
mode keeps its mass, so the same formulas hold with the x_n of the moment. They are taken at control ticks, and the change of V(S) is
booked. With the plan's weights kept, a partial at 16 kHz would follow the tension by 22% too much or too little after a move of a
hundred cents, and hardly at all after an octave up.

**A sub-stepped key has two sets.** While the hammer is on its strings the force acts in every sub-step, and the
weights are (9.1) with x at T/K. When the strings ring they are (9.2). With (9.2) in both phases C7's partials between
8 and 16 kHz come out of a 6 m/s blow 1.9 dB rms off, with a set for each phase 0.90, as without the force (0.92;
`m17_blow.txt`). S is made of the weights, so V(S) jumps when the set changes: at 6 m/s by at most 1.6e-4 of what the
strings hold, at a first blow or at a second one on the ringing string (`m28_weights_jump.txt`); at blow after blow of
up to 100 m/s with up to ten times the force by at most 11% (`m9_fuzz.txt`). The jump is booked in the audit, like the
gate's (section 11), and the predictor's history is shifted with the tension.

## 10. Drumheads

For a membrane of area A_m, film thickness h, Poisson's ratio nu, held at its rim, S = 1/2 integral |grad w|^2 dA is the
area it gains. If the film's stretch spread evenly, the strain in each direction would be S / (2 A_m) and
the tension per length would rise by c S, c = E h / (2 (1 - nu) A_m); V = c S^2/2. The ideal membrane's modes phi_n satisfy
integral grad phi_m . grad phi_n = k_n^2 integral phi_n^2 for m = n and 0 otherwise, so S = 1/2 sum kappa_n q_n^2 with
kappa_n = k_n^2 integral phi_n^2 dA. Everything in sections 3 to 9 follows unchanged for this law.

**The law itself is an approximation here.** A string's tension evens out along its length. A film held at its rim settles
into a tension that differs from place to place, and its energy is not a function of S alone. For a head moving in one
axisymmetric mode the settled plane-stress problem gives 1.18, 1.72 and 2.00 times c S^2/2 for the modes (0,1), (0,2) and
(0,3) at nu = 0.38, with 1.5, 3.1 and 4.6 times the rim's tension at the centre (`t5_drum.py`). Berger's plate law, the usual
one-tension form, has c = E h / ((1 - nu^2) A_m), 1.45 times the c above. So one tension gives the right kind of glide with a
c to be chosen for the lowest modes, and the full in-plane motion is the nonlinear core's subject (ADR-0009).

## 11. The gate

The tension's own potential energy T0 S is part of the string's energy E_s, and over an oscillation half of a partial's
energy is potential, so S is at most E_s / (2 T0) on average and the mean tension rise at most c E_s / (2 T0). A mean rise
t moves every partial by (1200 / ln 2) t / (2 T0) = 866 t / T0 cents. A string moving in one partial and one plane feels
1.5 times that, because its tension also swings at twice the partial's frequency, in step with it (Duffing's 3/8 against
the mean's 1/4). When it moves in an ellipse, its two circular components are raised by |A|^2 + 2 |B|^2 and 2 |A|^2 + |B|^2
against the mean's |A|^2 + |B|^2, so the weaker one by up to twice the mean. Under E_s = g T0^2 / c the pitch the force adds
is therefore at most 866 g cents: 0.087 cent at g = 1e-4 (650 g for motion in one plane). A string that has left the force takes it up again
only at twice the gate, so while its energy rises it can lack up to twice that.

A string leaves the force at a control tick when its energy is under the gate, and takes it up again at twice that, or at
a throw. What V(S) holds then is booked in the audit as energy taken out or put in: at most c S^2 / 2 <= g E_s / 2.

## 12. The thick string

mu y_tt = (T0 y' + kGA (y' - theta))',  I_r theta_tt = EI theta'' + kGA (y' - theta), with kGA the shear stiffness of the core (k =
0.9, G = 79 GPa) and I_r the turning inertia per length of core and winding: mu_c d^2 / 16 for the core, and for a winding of wire of
radius a at a distance R from the axis mu_w (R^2/2 + 3 a^2/8), half the mean square distance of its copper. Hinged ends: y = U sin(kx),
theta = Theta cos(kx), k = n pi / L, exactly. Per partial

    (a - w^2)(b - w^2) = (kGA k)^2 / (mu I_r),   a = (T0 + kGA) k^2 / mu,   b = (EI k^2 + kGA) / I_r,

whose lower root is the partial (the upper one starts at 121 kHz on A0 and in the megahertz on plain strings).
Theta / U = mu (a - w^2) / (kGA k). The modal mass is (L/2)(mu + I_r (Theta/U)^2). M_qb,n is unchanged, because integral cos = 0;
M_bb = mu L/3 + I_r / L.

**Bare ends** (ADR-0006 4.1). The copper lies on the middle of the string, with mu, I_r and EI of its own; the last a_1 and
a_2 of it are bare core, mu_c, I_c and EI_c. T0 and kGA are the same everywhere. In each part the equations above have four
solutions at an angular frequency w. Two travel, y = sin(ks), theta = g cos(ks), and two die away, y = exp(-es), theta = -h
exp(-es). Here k^2 and -e^2 are the roots x of

    (T0 + kGA) EI x^2 + [kGA T0 - w^2 ((T0 + kGA) I_r + mu EI)] x - w^2 mu (kGA - w^2 I_r) = 0,
    g = ((T0 + kGA) k^2 - mu w^2) / (kGA k),     h = ((T0 + kGA) e^2 + mu w^2) / (kGA e).

The force across the string is mu w^2 cos(ks) / k for the first and mu w^2 exp(-es) / e for the second, the moment EI theta'.
Where the copper ends, y, theta, the moment and the force go on evenly. A bare end can only start at its pin as sin(k_c s) +
b sinh(e_c s) / cosh(e_c a). So the four conditions leave the copper one travelling wave, R sin(k (s - a) + phi), and one
that dies, c exp(-e (s - a)). With S, C = sin and cos of k_c a, H = tanh(e_c a) and q = EI_c / EI:

    S (gk - q g_c k_c) + b H (gk + q h_c e_c) = c (gk + he),
    C (mu g_c / (kg) - mu_c / k_c) + b (mu h_c / (kg) + mu_c / e_c) = -c (mu h / (kg) + mu / e),
    R sin phi = S + bH - c,     R cos phi = (g_c C + b h_c + c h) / g.

A bare end is a phase phi for the copper's part, on the branch nearest to k_c a, and partial n lies where

    k (L - a_1 - a_2) + phi_1 + phi_2 = n pi,

one root, found by bisection when the plan is made. For a thin wire without stiffness this is tan phi = tan(r k a) / r, r^2 = mu_c /
mu. All that is left out are the dying waves that would have to cross the whole copper, less than 1e-60 here. Against a string of
finite elements (`m32_bare_ends.py`; third degree in y and theta, unequal ends, the copper stiffening the core) partials 1 to 40 of six
strings of a Steinway B agree within 0.0015 cent and the 60th within 0.012, where the elements themselves are that far off. Transfer
matrices through the three parts, the equations above in 340 digits, agree to rounding, up to 16 kHz too
(`review/bare_ends/transfer.py`): the reference for T6.

For an amplitude of 1 where the copper lies, the record of ADR-0006 section 6 takes: the mass, the integral of mu y^2 + I_r
theta^2 over all three parts; the pull on a pin, mu_c w^2 (1 / k_c - b / (e_c cosh(e_c a))) / R; M_qb,n = that pull over w^2,
because the bridge's own shape, a straight line, does no work against a partial; the mass of the bridge's end, with the bridge at a_2,

    M_bb = [mu_c a_1^3 + mu ((L - a_2)^3 - a_1^3) + mu_c (L^3 - (L - a_2)^3)] / (3 L^2) + [I_r (L - a_1 - a_2) + I_c (a_1 + a_2)] / L^2,

while its stiffness stays T0 / L (the even string's mass would be 4% too large: of A0's 97 g the partials below 16 kHz would leave 3.7
g instead of 0.05); kappa_n, the integral of y'^2; the hammer's weight, sin(k (s_h - a) + phi) with its width's factor. They agree with
the elements within 3e-5. The stretching integrals of two different partials are no longer zero: without stiffness they would be,
because T0 y'' = -mu w^2 y still makes the slopes orthogonal, and with it they reach, up to the 60th partial, at most 0.8% of the root
of the product of the two partials' own, 0.2% rms, and up to 16 kHz 6% and 1.3%. The stretch force leaves them out.

When the tension moves by dT a partial's square moves by dT kappa_n / m_n. From one root that is right within 0.05 cent for a semitone,
but up to 6 cents off after an octave. Cubics between the roots at five tensions, 0, 600 and 1,200 cents either way, each with that
slope, are right within 0.04 cent (`m37_amendment_numbers.py`).

The Steinway B's two numbers per string (`m33_bare_recorded.py`, table `bare_b.txt`): share of the length bare at each end, and by how
much the copper stiffens the core, from the smooth line through its recorded partials 1 to 40. (Key by key the bare share is 1.19 to
1.76%, 16 to 25 mm.)

    A0 1.39% 38%   A#0 1.44 50   B0 1.46 77   C1 1.49 52   C#1 1.51 78   D1 1.54 44   D#1 1.55 21   E1 1.56 25   F1 1.56 32
    F#1 1.57 12    G1 1.57 16    G#1 1.57 12  A1 1.57 12   A#1 1.56 20   B1 1.56 17   C2 1.56 10    C#2 1.56 9   D2 1.56 -3
    D#2 1.57 -8    E2 1.58 -18

The last three are below zero, which no copper does. A core 1% thinner than its number says has 4% less stiffness, so they
show how well the numbers are known, about 10 to 20%.

## 13. Losses

sigma_n = R / (2 mu) + (omega_n/2) [ delta_b s_n + delta_t(omega) s_n + 1/Q_d + delta_w (1 - s_n) ] + (T0/L) (1 + B n^2) omega_n e,
s_n = B n^2 / (1 + B n^2) the bending's share of the partial's stiffness, R = 2 pi eta + 2 pi d sqrt(pi eta rho f) the
air's drag per length and speed on a cylinder of diameter d (Stokes), delta_t Zener's thermoelastic loss of a round rod
bending, Q_d the dislocations' (frequency independent), delta_w the rubbing of the winding (wound strings only). This is
Valette's law as Pate, Le Carrou and Fabre (JASA 135, 2014) write it, plus two terms. The winding's form (a loss factor on the
tension's share, the same at every frequency) is the one Woodhouse fits to measured guitar strings (Acta Acustica 90, 2004).

**The ends.** Let what holds the string answer a force with a speed Y times the force. Partial n, q sin(n pi x / L), pulls at an end with
T0 q' - EI q''' = T0 (n pi / L) (1 + B n^2) q, and its mean energy is T0 (n pi / L)^2 (1 + B n^2) L |q|^2 / 4. The end takes the power
Re Y |force|^2 / 2. Half the ratio of the two is the decay rate,

    sigma_n = (T0 / L) (1 + B n^2) Re Y,

which is also what the bridge takes with the soundboard's Y. A pin in hard wood or a brass stud is a stiff spring k with a loss factor
eta, so Y = i omega / (k (1 + i eta)) and Re Y = omega eta / k for small eta. Both ends together: e = the sum of eta / k. The shares of
the first partial's own loss: 9% on A0, 9% on C4, 30% on C6, 68% on C8. On a string with bare ends (12) s_n = 1 - T0 kappa_n / (m_n
w_n^2), on an even one the formula above. On every string the ends take w_n e (pull)^2 / (2 m_n w_n^2), the pull being mu w_n^2 / k on
an even one. The formula above is its limit for a thin string. With the rod's frequencies it is 1% too much at A0's 40th partial, 7% at
the 96th and 60% near 16 kHz, there 12% of the whole loss, so engine and test T25 take the pull.

Constants: Q_d = 20,000, delta_b = 1.5e-4, delta_w = 0.5e-5, e = 0.6e-8 m/N, since the amendment of 2026-12-23. Before it
delta_b = 3e-4, delta_w = 5e-5, e = 1.0e-8, from the two fits below.

From two recorded grands (Steinway B, University of Iowa Musical Instrument Samples; Yamaha C5, Salamander Grand Piano V3,
Alexander Holm, CC BY 3.0). A partial's late rate is its string's own loss and what the bridge still takes, so it is a
ceiling for the first. Two programs fitted the law to the lower quarter of the late rates over all keys; 90% ranges from
drawing whole keys anew:

                          wire 1/Q, 1e-5     winding, 1e-5      bending, 1e-4      ends, 1e-8 m/N
    Steinway, first       5.4 (4.7-5.8)      0.0 (0-0.1)        1.1 (0.6-1.5)      0.78 (0.62-0.94)
    Steinway, second      4.5 (4.0-5.1)      0.1 (0-0.4)        1.5 (1.3-1.9)      1.09 (0.82-1.20)
    Yamaha, first         2.0 (1.3-2.4)      0.8 (0.2-1.7)      1.05 (0.8-1.35)    1.01 (0.89-1.16)
    Yamaha, second        1.8 (0.9-2.2)      1.2 (0.8-2.5)      1.8 (1.4-2.2)      1.01 (0.87-1.20)
    our own notes         5.3-6.7 (5)        3.1-5.5 (5)        2.3-3.5 (3)        1.36-1.38 (1)

The last row is the test on the engine's own notes, whose constants are known (in brackets). The ends come out 1.37 times too
large there, so the pianos' mean 0.6 to 0.8. The chosen set is one for both pianos; the wire's Q stays at the lossier of the
two.

The wire's (`t7_measured_string.py`), from the 20 decay rates that Ege and Chaigne (2007) read off a piano string between massive ends.
Their table and figure give no diameter; the partials' inharmonicity, B = 3.2e-4, gives 0.58 mm. Every rate is an upper bound for the
string's own, because the ends lose too, at 2.4 and at 11.7 kHz many times as much. The lowest ones, partials 9, 4 and 1, allow delta_b
= 1.3e-3 at most with Q_d = 20,000, 1.0e-3 with 17,500, and nothing any more below about 15,000. With Q_d = 20,000 and delta_b = 1.5e-4
the law stays under all 20, by 26, 14 and 16% at those three.

The ends' and the bending's (`t8_two_pianos.py`, `t9_ends.py`). The decay rates of 1,511 partials of one piano over its 88 notes (Cheng,
Dixon and Mauch, ICASSP 2015) and the ring times of five notes of a Yamaha grand (Lehtonen and others, 2007), against ours on the full
board, the median over twelve drawn tables of uneven unisons (ADR-0006 section 6). Ours over theirs: the decay below 1.6 kHz, to 3.2, to
6.4; the ring time; the typical miss of these four; then the decay by region, A0 to B2 | C3 to B4 | C5 to B6 between 1 and 2.5 kHz, and
C7 to C8 between 2.5 and 5 kHz.

    delta_b   Q       e          <1.6   3.2   6.4   ring   miss     A0-B2  C3-B4  C5-B6  C7-C8
    3e-4      20,000  0          0.88  0.94  0.83   1.11    14%     1.11   0.92   0.70   0.38
    5e-4      14,000  0          0.96  1.09  1.04   1.05     7%     1.27   1.03   0.78   0.43
    3e-4      20,000  1.0e-8     0.94  1.03  1.01   1.01     5%     1.19   0.99   0.90   0.83
    5e-4      20,000  1.0e-8     0.96  1.10  1.15   1.00     9%     1.25   1.04   0.90   0.83
    3e-4      20,000  0.6e-8     0.91  1.00  0.95   1.05     7%     1.16   0.96   0.83   0.62
    3e-4      20,000  2.0e-8     0.99  1.11  1.24   0.92    14%     1.25   1.06   1.08   1.40
    3e-4      14,000  1.0e-8     1.00  1.13  1.16   0.95    10%     1.28   1.06   0.94   0.87

    1.5e-4    20,000  0.6e-8     0.82  0.91  0.87   1.07    16%     0.97   0.94   0.82   0.61   (winding 0.5e-5; chosen)

In the second row the ends take the same share of every cycle on every string. An end that resists without a spring (Re Y constant) leaves
the top octave at half the measured rate too. What no row mends, C3 to B4 below 1 kHz at 0.65 of the measured rate, is there where the
bridge takes most.

With the unisons tuned +1, 0 and -1 cent, as the engine had them, the comparison is not to be trusted: all partials then beat with one
pattern in f t, whose first gap, at 577 Hz s, lies inside the two seconds measured for every partial above 290 Hz.

**Loud notes lose more** (`decay/d13_louder.py`). The same partial of the same key falls faster in a loud note than in a soft one; beats and
unisons are the same in both and cancel. On the Steinway's eight single strings between 0.5 and 1.6 kHz it is 2.1, 1.9, 1.2, 0.7 and 0.3
dB/s from 0.2 to 0.7 s, to 1.2, 2, 4 and 7 s (errors 0.4 at first, 0.02 at last); at the start 0.6 below 0.5 kHz and 4 above 1 kHz. It
shrinks as the note's amplitude does. The pairs have half of it at the start, the Yamaha's single strings 0.2 to 0.5 for a third of the
difference in loudness. The force of stretching, with the motion along the string (ADR-0009), makes 0.01 of it (`decay/n4_loud_again.py`:
eight keys at 0.75 and 2.4 m/s). A loss that goes with the amplitude is what dry friction gives while it only creeps. We know of no law
with constants, so none is in the model, and loud low notes will ring a little longer than a Steinway's.

## 14. What real strings have besides (proposed, ADR-0006 6)

**An uneven wire.** Let the diameter be d (1 + eta(x)), eta small. The mass per length goes as 1 + 2 eta, and the first order of
Rayleigh's quotient gives

    delta f_n / f_n = -(2/L) integral eta sin^2(n pi x / L) dx = -(mean of eta) + (1/L) integral eta cos(2 n pi x / L) dx.

The tuner takes the first term out. The second is another number for every partial. For eta = white noise smoothed by exp(-x^2 / 2
b^2), with rms s / d, it has the rms

    (s / d) sqrt(b sqrt(pi) / L) exp(-(2 n pi b / L)^2 / 2)

With s = 0.5 micrometre and b = 8 mm (2 cm over sqrt(2 pi)) that is 0.13 cent at C4 as long as the partial's half wave is longer than
the wandering. Both recorded grands have 0.09 to 0.11 cent for a string above 1 kHz that comes back at another loudness. On a string of
4,000 masses the first order is right within 0.0004 cent.

**Two directions of its own.** If the ends hold the string at L in one direction and at L - D in the one across, the partials of the
second lie 1731 D / L cents higher. If the wire is stiffer by the share b in the one direction, the frequency of partial n differs by half
of that times the bending's share, b s_n / 2. With both the two pitches of partial n are

    e_n = 1731 (D / L + b s_n / 2)   cents apart.

The axes lie at an angle a against the hammer's. Then the string's two motions for each partial are cos a and sin a of the blow, and
they pull on the bridge along (cos a, sin a) and (-sin a, cos a). Written in the bridge's own axes instead, the same string has the
frequencies w^2 (1 +- e cos 2a) and a coupling of the two motions of each partial, k = w^2 e sin 2a (e here as a share, not in cents).

What the bridge takes from the two tones together is (T0/L) (1 + B n^2) (Re Y_down + Re Y_across), whatever a: it is the trace of the
matrix that couples them.

**Nine strings that stand alone,** B0 to E1 of the Steinway and A0, C1 and E flat 1 of the Yamaha, measured without a line finder first
(`m42_swing.py`): how far each partial strays from a smooth fall over seven seconds. Up to the 12th partial it is 0.2 to 0.3 dB rms, from
the 13th on 1.2 to 2.0, the same at every loudness. Ours stray by 0.1 to 0.4. Each string by itself, its swing and the distance of its two
tones fitted partial by partial on the full board (`decay/d16_each_string.py`):

                          Steinway B                                     Yamaha C5
                          B0     C1     D flat 1  D1     E flat 1  E1    A0     C1     E flat 1
    D / L, cents          0.0    0.7    1.3       0.5    1.0       0.6   0.5    0.8    0.5
    b, %                  0.5    2.2    1.2       0.8    0.0       2.0   5.0    4.8    0.0
    angle, degrees        55     30     60        50     40        45    40     25     35

Straight axes, at 0 or 90 degrees, are worse by 49 to 180 in the sum of squares over some 50 readings a string, each in units of its error.
A law with two causes has as many numbers and fits better by 51 over all nine: the ends hold the string at two places down and across, and the
wire is stiffer along an axis of its own, which then lies at 15 to 58 degrees. But as a population the nine strings do not tell the two laws
apart (`d18_two_axes.py`, `d19_population.py`), so the simpler one stands. They are likeliest (`d14_angle.py`) with b = 2% rms, D between 0
and 0.3 mm rms, and 45 degrees give or take 20; any angle is less likely by a factor of e^6 to e^12. A hammer that pushes across as hard as
down on straight axes gives the swing as well. But then the bridge makes the one tone fall by 3.9 dB/s faster than the other. Recorded are 1.3
and 1.5; at 45 degrees it is 1.7, at any angle 2.5 (`d10_same_reading.py`, one program for all).

**The bass** (`decay/d15_final.py`; partials from 0.5 to 1.6 kHz, full board, medians, dB/s from 0.2 to 2 s and from 2 to 6 s, then the
swing in dB):

                               A0 to E1, single       F1 to E2, pairs        F2 to B2, triples
    Steinway B, loud           6.8   4.5   1.8        4.9   3.6   3.6        6.9   4.3   3.9
    ... medium                 4.7   3.5   1.6        4.4   3.4   3.5        5.8   3.8   3.6
    Yamaha C5, loud            4.7   3.4   1.3        5.3   3.0   2.8        8.5   2.8   3.4
    ... soft                   4.0   3.3   1.1        5.0   2.9   2.6        8.6   2.8   3.5
    ours, today                4.0   3.9   0.0        3.4   3.6   5.8        5.9   4.5   4.1
    ... with all of this       5.6   5.1   1.4        4.8   4.1   3.4        7.3   4.5   3.3

    ours, loss 1.5 times       5.4   5.4   0.0
    ours, pull 1.3 times       4.4   4.8   0.1

The computed bridge takes 5.4 dB/s from the two tones of a single string together, by the program that reads 3.9 on the Steinway and 1.6
on the Yamaha. So it gives way across too easily there, and that is why the single strings then fall too fast after two seconds.

**Three strings to a key,** C3 to E flat 5, by the programs that took the recordings apart (`m38_lines.py`; from 0.6 to 1.2 kHz, to 2.4, to
5):

                                     distance of two strings       tones in one partial       share of strings
                                     off its track, cents rms      within 20 dB               with a second tone
    recorded Steinway B              0.33  0.20  0.20              3.2  4.3  4.5              0.12  0.26  0.32
    recorded Yamaha C5               0.18  0.23  0.20              2.5  3.4  4.6              0.03  0.09  0.33
    1.5 cents, 1.5% (today)          0.14  0.08  0.04              2.7  2.9  3.0              0.09  0.05  0.04
    0.35%, nothing else              0.08  0.04  0.03              3.0  3.0  3.0              0.10  0.02  0.03
    ... and the uneven wire          0.19  0.13  0.11              3.2  3.1  2.9              0.13  0.04  0.02
    all of it, one tuner             0.24  0.16  0.16              2.6  3.3  4.2              0.04  0.15  0.30
    ... with axes at any angle       0.23  0.13  0.12              2.5  2.9  3.5              0.04  0.07  0.12

(All of it: 0.65 cent rms from the tuner on every key, 0.35% between the strings, D = 0.2 mm, b = 2%, 25 to 65 degrees. The rows above it
are tuned 1.1 cents wide to C4 and 4.5% more with every key.)

**The treble** (`m40_treble.py`, linear, computed concert grand, forty drawings a key). Cents between the outermost tones of the first
partial within 16 dB of the strongest, as the report counts them: recorded Steinway / Yamaha C5 to B5 3.5 / 2.3, C6 to B6 4.4 / 3.8, C7
to C8 9.2 / 7.1, growing by 3.7 +- 0.5 and 4.7 +- 0.3% a key. All of it: 2.9, 4.0, 8.4, growing by 4.3%. In the engine
(`irregular_treble.py`, simplified board) the first partials from F sharp 6 to B6, C7 to F7 and F sharp 7 to C8 have then fallen by 18, 16
and 23 dB after half a second, today by 24, 20 and 28, with the same width by tuning alone by 17, 13 and 23. Recorded, up to F7: 18 and 16
on the Steinway, 17 and 24 on the Yamaha.

**What it does to a note** (`m35_irregular.py`: 36 recordings of the Steinway, C3 to C6, the same partials and stretches of time, ten
drawn tables). The swing that a note's partials share: recorded 1.37 dB; today's table 1.66; 0.35% alone 2.35; with the uneven wire
1.90; with all of it 1.61. With +1, 0 and -1 cent and perfect wires 5.33, with real ones 1.84. The engine's own notes
(`irregular_notes.py`, thirteen keys, two speeds, simplified board) have 1.75 +- 0.18 today and 1.75 +- 0.15 with all of it; by the same
program the Steinway has 1.49 +- 0.08 and the Yamaha 1.28 +- 0.14.
