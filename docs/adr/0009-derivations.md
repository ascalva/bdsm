# ADR-0009: derivations

What [ADR-0009](0009-nonlinear-core.md) states about strings that also move along themselves, about plates and about drumheads, derived. The
scripts named here and their outputs lie in its evidence folder, `artifacts/adr0009/`, which is not in the repository. It goes on from
[ADR-0006's derivations](0006-derivations.md), whose symbols it keeps: a string of length L, rest tension T0, mass per length mu, core section
A, Young's modulus E; T the time step; a bar is the mean of the values at the step's two ends, a plus the value at its end. C = EA - T0.

## 1. The stretch of a string that may also move along itself

x runs along the string at rest under its tension T0. The point at x moves to (x + w, y), with w(x) along the string and y(x) across it, a
vector of two directions. A short piece dx becomes nu dx long,

    nu = sqrt((1 + w')^2 + |y'|^2),        energy per length  W = T0 (nu - 1) + EA (nu - 1)^2 / 2,

EA being the slope of the tension against the stretch of the string as it lies, T0 included. (Hooke's law on the wire's unstressed length
gives exactly this, with the stiffness E A - T0 there: `rod/README.md` in the evidence folder.) To the fourth order in y', with w' counted as
two orders of y',

    W = T0 w' + T0 p + EA w'^2 / 2 + C (w' p + p^2 / 2) + ...,       p = |y'|^2 / 2,  C = EA - T0.                              (1.1)

T0 w' integrates to nothing between fixed ends and to the rest pull on a moving one. T0 p is the ordinary tension of the string, EA w'^2/2 the
stiffness of its motion along itself: both belong to the linear partials. What is left is the nonlinear part,

    V = C integral (w' p + p^2 / 2) dx.                                                                                          (1.2)

**Is the short form good enough?** (1.2) drops terms of the sixth order. Against the rod with the whole geometry (`n2_rod.py`, eight keys, 6
m/s) the two forms differ by at most 0.017 cent in the pitch of partials 1 to 6 and by 0.12 dB in any octave band up to 8 kHz of any of the
three forces on the bridge (from 8 to 16 kHz by 0.56, C3's pull along).

**It cannot run away.** Written out, (1.1) is

    W - T0 w' = T0 p + T0 w'^2 / 2 + C (w' + p)^2 / 2,                                                                            (1.3)

a sum of squares for any motion, however large. (The quartic form is known to be positive only for EA >= T0; here T0/EA is below 1%.) ADR-0006
puts a cap on its force. Here a cap would spoil the squares, so no string has one, and none needs one. And C is the wire's own stiffness,
never one lowered for the bridge's give: in (1.3) the bridge gives way through w' itself.

## 2. In partials

y = sum_n q_n sin(n pi x / L) + (x/L) u for each direction, w = sum_k w_k sin(k pi x / L) + (x/L) u_a. So the slopes are cosines,

    y' = a_0 + sum_n a_n cos(n th),   a_n = n pi q_n / L, a_0 = u / L;      w' = b_0 + sum_k b_k cos(k th),   b_k = k pi w_k / L, b_0 = u_a /
    L;

th = pi x / L. The product of two cosines is half the cosine of the sum and half that of the difference. So p is a cosine series too, p = p_0
+ sum p_k cos(k th), and each coefficient is a quadratic form in the partials:

    p_0 = 1/2 sum_dir [a_0^2 + 1/2 sum_n a_n^2], p_k = 1/2 sum_dir [sum_{n>=0} a_n a_{n+k} + 1/2 sum_{m=0..k} a_m a_{k-m}],     k >= 1.
    (2.1)

p_0 is ADR-0006's S / L. The first sum of p_k holds the pairs whose numbers differ by k, the second those whose numbers add up to k. With
(1.2),

    V = C L (p_0^2 / 2 + b_0 p_0) + C (L/2) sum_k (p_k^2 / 2 + b_k p_k).                                                          (2.2)

The stress of shape k is sigma_k = C (p_k + b_k), the part of the tension that goes as cos(k th). It pulls on partial n with

    -(n pi / L) (L/4) sigma_k [a_{n+k} + a_{n-k} (n >= k) + a_{k-n} (n <= k)],        on the end with  -sigma_k a_k / 2,           (2.3)

and the even part sigma_0 with -(n pi / L) (L/2) sigma_0 a_n and -sigma_0 a_0. In turn the density p_k drives partial k along the string with
-(k pi / L) (L/2) C p_k, the end's motion along with -C p_0. Two partials n and m that ring at f_n and f_m drive the motion along at f_n + f_m
and f_n - f_m through the shapes k = n + m and k = |n - m|. Those are the phantom partials.

**Cut to K shapes.** Leave out p_k and w_k for k > K. A partial along the string far above its driving frequency follows it without inertia:
EA b_k = -C p_k. Put into (1.3) this leaves C (T0/EA) p_k^2 / 2 of the term C p_k^2 / 2, and nothing at the bridge. So to drop both is an
error of T0/EA, 0.2 to 0.7%, in those shapes. ADR-0006's force is the case K = 0: it is right where the whole band lies below the first
partial along the string.

## 3. The step

The force (2.3) with step means: sigma_k = C (pbar_k + bbar_k), slopes abar_n, and pbar_k in the drive of the motion along. Since every p_k is
a quadratic form, p_k+ - p_k = sum_n (dp_k/da_n at abar) (a_n+ - a_n) exactly, and so the work over the step is

    -L sigma_0 dp_0 - (L/2) sum sigma_k dp_k - C L pbar_0 db_0 - (L/2) C sum pbar_k db_k = V - V+

to the last digit, dp = p+ - p, db = b+ - b: a discrete gradient, as in ADR-0006.

**What an unfinished step is off by.** The stresses depend on the motion they cause, so the step is found by rounds. A round begins with
stresses s_k. They give every partial n a pull f_n by (2.3), taken at the last round's slopes, and the partials, the bridge and the hammer
move under it. The places they reach have new densities. These drive the motion along. From both follow the stresses that should have been
used, s'_k = C (pbar_k + bbar_k).

Take the step after such a round, with s'_k in the pull on the bridge and pbar_k in the drive of the motion along. Then one thing alone is out
of order: the partials have felt f_n and not the pull that belongs to s'_k. So the energy is off by exactly

    e = L s'_0 dp_0 + (L/2) sum_k s'_k dp_k + sum_n f_n (q_n+ - q_n) - L sum_dir (s'_0 abar_0 + 1/2 sum_k s'_k abar_k) (a_0+ - a_0).    (3.1)

The first two terms are what the stretch has gained at the partials' places. The third is the work the pull has done. The last is the share of
the string's moving end, whose pull was the right one. In a finished step they cancel, by the identity above. (Leaving out the last two and
writing s'_k - s_k for s'_k is tempting and wrong: the slopes in f_n were the last round's too.)

No bound is needed: every number in (3.1) is there at the end of the round. The bridge adds its own share if one of its axes was solved with
an older pull: that pull's error times the way the axis went. The step is taken when the sizes of all these, added up over the strings, are
under 1e-10 of the note's energy. From stresses extrapolated from the last three samples that takes 2.0 to 2.8 rounds a sample in the first
tenth of a second after the hammer has left, and about two later (`n6_rounds.txt`).

(3.1) has a sign, and often the same one for many steps, because the extrapolated stresses lag behind. So what is left out can add up. Without
any losses, over 10 s, the energy of six keys struck at 6 m/s ends off by up to $6\cdot10^{-7}$ of the note's with the tolerance at 1e-10, by
up to $3\cdot10^{-8}$ at 1e-11 (2.6 to 3.0 rounds) and by up to $9\cdot10^{-11}$ at 1e-12 (`n15_lossless.txt`). With losses the string is
quiet before that can happen: $4\cdot10^{-8}$ of the note's in half a second.

## 4. One solution

Let y' and w' be the slopes at the step's start, Y and W those at its end, D = Y - y', and Pi the projection of a function on the shapes 0..K.
Compare two candidate ends. For a small change (eta, beta) of the slopes at the end, beta within the shapes, the change of the force does the
work

    Q = 1/2 integral [ t |eta|^2 + C g h + C beta (g + h) + EA beta^2 ] dx,     g = Pi(ybar'.eta),  h = Pi(Y.eta), t = T0 + C (wbar' + Pi
    pbar),   the tension at each point over the step.

(The terms: T0 and the shapes' stress on the changed slope; the change of p through the end's slope Y; the drive of the motion along; its own
stiffness.) The least over beta is at beta = -C (g + h) / (2 EA), so

    2 Q >= integral [ t |eta|^2 + C g h - C^2 (g + h)^2 / (4 EA) ] dx >= integral [ t |eta|^2 - C (g - h)^2 / 4 ] dx,

and g - h = -Pi(D.eta) / 2. A projection makes nothing larger, hence

    2 Q >= integral |eta|^2 [ t - C |D|^2 / 16 ] dx.                                                                             (4.1)

Now let the end of the step run along the straight line from one candidate to the other. If (4.1) is positive at every point of that line, the
difference of the two forces does positive work on the difference of the two motions. So the force is monotone between them as long as,
everywhere along the string and all the way along that line,

    t > C |D|^2 / 16 :

the tension over the step stays above a small number, the smaller the less the slope changes in one sample. The masses and what the string
touches add monotone terms as in ADR-0006's section 4. So two different ends cannot both solve the step, unless the wire goes slack somewhere
in one of them or on the way between them. This is for keys that make one step a sample. For small steps under a hammer there is no such
proof, as in ADR-0006.

With the weights of section 5 the slopes in V are not the partials' own. Partial n's mass and stiffness then make up for T0 in t only by the
factor 1 / (x_n tan x_n), x_n = omega_n T / 2, where that is under 1: 0.55 for a partial at 16 kHz at 48 kHz. So the condition is 0.55 T0 + C
(wbar' + Pi pbar) > C |D|^2 / 16. On eight keys from A0 to C8 the left side stays above 0.52 T0 at 6 m/s and above 0.32 T0 at 20 m/s, and the
right side below 0.0005 T0 and 0.012 T0 (`n12_slack.txt`).

## 5. Weights

A partial along the string is driven far below its own frequency by most of what drives it, so it takes ADR-0005's static anchor: exact
stiffness when driven slowly. ADR-0005 writes that anchor as a corrected mass. The same is had with the modal mass and a factor tan x_k / x_k,
x_k = omega_k T / 2, on the weight through which the stretch drives the partial, because only (weight)^2 / mass counts at one place.

A partial along is touched at a second place: its inertia pulls at the string's moving end. There the factor is x_k / sin x_k, as for every
string (ADR-0004 Q9). With the corrected mass that place would be changed too. What mass the end has besides its partials, S = mu L / 3 -
sum_k (mu L / (k pi))^2 / m_k with the factors in it, must stay positive, or the string's energy is no sum of squares. ADR-0005 (4.5) counted
49 of 88 keys at 44.1 kHz and 17 at 48 where the corrected mass makes it negative, with partials along to 16 kHz, and left the choice to this
ADR. `n19_end.py` finds the same 49 and 17. With a factor for each place, and the partials of the ADR's section 4.3, S is at least 0.0148 of
mu L / 3 at 44.1 kHz and 0.0156 at 48, both on A0, and larger on every other key.

A key with a single partial along has S / (mu L / 3) = 1 - (6 / pi^2) (x / sin x)^2. That is positive up to 0.379 of the sample rate, and at
3/8 it is 0.0115. Hence the ADR's limit for the first partial along. A limit of 0.45, which the partials across have, would leave three keys
at 48 kHz without a sum of squares. A control that stiffens the wire raises the partials along: at 44.1 kHz C#6, whose only one lies at 0.367
of the rate, would be over the edge with 3.5% more. So the plan has to take the limit for the highest value a control can give. The price of
the second factor: a tone right on a resonance along the string comes out too soft by sin x / x, which is 0.1 dB at 4 kHz, 0.4 at 8, 0.9 at 12
and 1.9 at 17.

Far below its resonance a partial along pulls at the end with its inertia alone. With the corrected mass that pull is (x / tan x)^2 of the
string's, the ratio in DESIGN.md's test T22. With the two factors it is (x / sin x) (tan x / x) (x / tan x)^2 = x^2 cos x / sin^2 x: 0.988
instead of 0.953 on C4, 0.762 instead of 0.411 on C6 (48 kHz). T22's bounds are made of that ratio, so they change with it.

The partials across keep ADR-0006's weights, sqrt(tan x / (x cos^2 x)) on each slope, so that sigma_0 moves every partial's pitch as it
should. In a product a_n a_{n+k} the two factors multiply; for k > 0 this is a choice, not a theorem. It is checked against 384 kHz: at 48 kHz
with the cut-offs of the ADR's section 4.3 every octave band of the pull along to 8 kHz is within 1.1 dB on A0, C2, C3, C4 and C5, and the
pitch within 0.14 cent (`n3_*.txt`).

**With small steps under the hammer** (ADR-0006 2.7) the partials make K steps a sample, and the even part of the tension changes from step to
step. The uneven part is the same in all of them: sigma_k = C (pbar_k + bbar_k) as in section 3, pbar_k the mean of p_k at the *sample's* two
ends, its pull (2.3) taken at the slopes (a(0) + a(K)) / 2. A force f that does not change does the work f (q_K - q_0) over the K steps,
whatever else happens in them. So the works of section 3 add up over the sample as they did over one step, and the energy closes to the last
digit. The partials along the string and the bridge make one step a sample. So over the K small steps the stretch b_0 of the string's moving
end goes in K equal parts, sigma_0 uses its value in the middle of each, and the bridge gets the mean of C pbar_0 over them: then the sum of C
(pbar_0 db_0 + bbar_0 dp_0) over the small steps is again the whole change of C b_0 p_0.

A held force moves a partial by another amount than one that changes with the small steps. In the products each slope therefore has the weight
that ADR-0006 gives a held force (its derivations, (9.2)): the square root of (tan x_s / x_s)^2 2 x / sin 2 x, x_s = x / K. Once the hammer
has left the even part is held too, and both have the same weights. The change of the even part's weights at that moment is booked, as in
ADR-0006: at most $6\cdot10^{-6}$ of the note's energy (`n14_held.txt`).

## 6. The bridge, and a force along the string

Each string gets a third static shape, w = (x/L) u_a, with stiffness EA/L, mass mu L/3 and coupling mu L (-1)^{k+1} / (k pi) to partial k
along (ADR-0001 3, the same formulas as across). Its pull on the bridge's top is EA b_0 + C p_0 plus the partials' inertia. The top stands the
lever l above the board's middle plane, the bridge's height and half the board. When the board bends it moves by l times the board's slope in
the string's direction (ADR-0002 4.2 has this for the motion sideways). So the third row's weights are l dphi/ds, averaged along the segment.

**How far the top gives way.** For a force F at height l on an endless plate of bending stiffness D and mass per area m, the ratio of the two
driving-point conductances is

    G_along / G_up = l^2 k^2 / 2,        k^4 = omega^2 m / D

(Cremer and Heckl's force and moment mobilities). The stand-in board with the plate of ADR-0012's question 6, seven times as stiff in bending
as ADR-0002's, has k = 13 / 7^(1/4) = 8 per metre at 262 Hz, and k grows as the square root of the frequency. So with the bass bridge's lever
of 55 mm the ratio is 1 at 2.7 kHz, with the treble's 30 mm at 9 kHz.

**The strings hold it.** Along itself a string with a held far end has the impedance Z(w) = -i sqrt(EA mu) cot(w L / c), c = sqrt(EA/mu): the
stiffness EA/L when driven slowly, 0.2 to 1.9 million N/m for one string, and resonances at the partials along. Let Y be the board's mobility
matrix, a its rows along the strings (one per segment) and Z the sum of the strings' impedances on each. Then the board with its strings has

    Y' = Y - Y_.a (Z^-1 + Y_aa)^-1 Y_a. .

`n16_brace.py` evaluates this at 160 frequencies per octave band. The strings' stiffness per segment runs from 0.6 to 54 million N/m, 149
million in all. The engine gets the same from its third row by itself, if every string has its end shape there and the partials along are kept
for strings at rest. In the whole-key prototype the other 87 keys' strings are folded into the board's modes once, by diagonalizing both
together (`brace.py`: 1,180 modes of the board and 745 to 795 partials along become up to 1,975 modes). Their losses are then put on the new
modes one by one, to first order in the loss. Where strings and board are strongly mixed that makes the top's give along the strings too
small, by up to 0.6 dB between 1 and 8 kHz, and the pressure that a pull along makes at the microphone too large, by up to 1.8 dB there
(`n16_brace.txt`, against the formula above).

**What a partial along loses.** Written as loss factors, 2 sigma / omega, it is the sum of three: 3.5e-4 for the steel (ADR-0006's delta_b + 1
/ Q_d; the wire is stretched here where it is bent there), 1e-3 for the winding where there is one, a guess, and 2 e EA / L for the ends. The
last is ADR-0006's law for ends that give with the lossy mobility omega e, sigma = (T0 / L) (1 + B n^2) omega e, with the stiffness of the
motion along in place of that of the motion across. It is by far the largest: 4e-3 from A0 to C3, 6e-3 on C4, 1.5e-2 on C6. The string's third
static shape has no loss of its own in the prototype.

## 7. A quiet string, and the way back

Under ADR-0006's gate the stretch is left out altogether: no tension acts on the partials, and the densities drive nothing. The string is
linear, with its three static shapes and its partials along, so it goes on holding the bridge. `n9_soft.txt` compares this with everything
coupled, and with a form in between, in which the densities still drive the motion along but nothing comes back. That form gains nothing one
hears at the gate, costs half an evaluation on every string that is not silent, and has no proof that it cannot gain energy. So it is not
used.

**The switch.** V is taken out of the energy when a string turns quiet and put in again when it turns loud, and the audit books both, as
ADR-0006 2.8 does. V has a sign here: with b_k against p_k the term b_k p_k can be larger than p_k^2 / 2 (what the wire stores in its own
stiffness makes up for it, (1.3)).

A step begins with the densities p_k of its start, which are the last step's end. A quiet string has none. If a loud step were to start from
old ones, (3.1) could not reach zero, because the change of V would then contain the difference between them and the true ones: 60 rounds, and
an error of 4e-5 to 7e-3 of the note's energy on five keys. Formed anew from the partials' places, the first loud step settles in three rounds
on each of them (`n23_switch.txt`). A retune and a new plan change the slopes' weights, L or EA, and so the densities that belong to the same
places. There the same rule holds.

## 8. Plates

A plate of thickness h, density rho, bending stiffness D = E h^3 / (12 (1 - nu^2)) that bends by more than its thickness stretches. If the
inertia of the motion in its own plane is left out, its in-plane stress derives from Airy's function F, and von Karman's equations hold:

    rho h w_tt + D lap lap w = [w, F],    lap lap F = -(E h / 2) [w, w],    [f, g] = f_xx g_yy + f_yy g_xx - 2 f_xy g_xy .

At a free edge F = dF/dn = 0. Expand w in the free plate's bending modes, w = sum q_i Phi_i, and F in the clamped plate's, lap lap Psi_k =
z_k^4 Psi_k. The stretching energy is (1 / 2 E h) integral (lap F)^2, and

    V = sum_k 1/2 c_k P_k^2,   P_k = 1/2 q^T H_k q,   H_k,ij = integral Psi_k [Phi_i, Phi_j] dS,   c_k = E h / z_k^4 .                (8.1)

The same form as (2.2) with the motion in the plane at rest at its balance: each shape's strength is a quadratic form in the modes, the energy
a sum of squares. The step is section 3's: stresses s_k = c_k Pbar_k, force -sum s_k H_k qbar, an exact balance, and the energy an unfinished
step is off by, sum s'_k dP_k + sum f_i dq_i. On a round plate the integral over the angle leaves only pairs of modes whose numbers of nodal
diameters add up to, or differ by, that of the shape, so H_k is sparse.

What differs: the H_k are not positive, a buckled plate has two rest positions, and section 4's theorem does not hold. For a small enough step
the rounds contract and the solution near the last one is unique. That a sample at 48 kHz is small enough is measured (`p1_checks.txt`,
`p2_*.txt`).

**A shell** (a cymbal's bow and bell) adds the bracket with its own shape w_0: P_k = 1/2 q^T H_k q + g_k^T q with g_k,i = integral Psi_k [w_0,
Phi_i]. Still quadratic, so nothing in the step changes.

**The motion in the plane** has its own modes. The first lie between 3 and 5 kHz on cymbals of 20 to 14 inches (`p3_inplane.txt`). Kept, they
add b_k to P_k as in (2.2).

**A drumhead held at its rim** is (8.1) with the film's stiffness and a clamped rim for the motion in the plane. Its energy is not a function
of one number S. How far the round modes are from that is in ADR-0006's `t5_drum.py`.
