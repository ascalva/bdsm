# ADR-0001: Numerical core

- Status: proposed (awaiting review; M1 and M2 implemented against it, with the
  amendments marked "amended during M1" and "amended during/after the M2 review": 2.3,
  3.3, 3.4, 5.4, 7, 8 and questions 18-23)
- Date: 2026-11-29
- Scope: port contract, mode discretization, Craig-Bampton boundary coupling, linear
  junctions, Hunt-Crossley contact, energy audits, sleep and wake
- Source of truth: docs/DESIGN.md, sections "Numerical core contract" and "Piano assembly"

This ADR restates the contract, derives every per-sample formula the core uses, and lists
every question or disagreement with DESIGN.md (section 9). Nothing here changes a settled
decision; where an interpretation was needed it is marked **Interpretation** and repeated in
section 9 for sign-off.

Notation: $T = 1/f_s$ is the step. A superscript $^+$ marks the end of the step, no
superscript the start. A bar marks the step mean, $\bar x = (x + x^+)/2$. "Bank" means a
modal resonator (`ModalBank`).

---

## 1. Port contract in my own words

A port is the place where a resonator does work on the rest of the instrument. It carries
an **effort** $e$ (force in N, or pressure in Pa) and a **flow** $f$ (velocity in m/s, or
volume flow in m^3/s); $e f$ is power in W.

Within one step every port has exactly **one effort value**, $e_p$, meaning the effort
averaged over the step. A bank's response to its efforts is linear, so its end-of-step
port flows are an affine function of all efforts applied to it during the step:

$$
f^+ = f_\text{free} + Y_0\, e
$$

- `flow_free(p)` is $f^+_p$ with every unknown effort set to zero (known, already decided
  efforts such as an audio injection are folded into it).
- `Y0(p, q)` $= \partial f^+_p / \partial e_q$ is the instantaneous admittance. It is
  symmetric positive semidefinite and constant between control-rate or topology changes.
- `apply(e)` advances the state with the solved efforts.
- `energy()` is the stored energy $H$. In exact arithmetic every bank satisfies
  $H^+ - H = T \sum_p e_p \bar f_p - D$ with dissipation $D \ge 0$.

Two consequences shape the rest of this ADR:

1. **The power-conjugate flow is the step mean $\bar f_p$, not $f^+_p$.** Because the
   start-of-step flow $f_p$ is known, a statement about $\bar f$ and a statement about $f^+$
   are interchangeable affine statements. The contract keeps the end-of-step form as
   DESIGN.md writes it; each junction law below is written so that its energy statement
   uses $\bar f$. The contract therefore also exposes `flow_now(p)` $= f_p$.
2. A junction is a relation between port efforts and port flows that, given the affine
   maps above, fixes the efforts. Because every bank is passive (Y0 is PSD and $D \ge 0$)
   and every junction law below has non-negative dissipation, any interconnection is
   passive and cannot go unstable.

---

## 2. Mode update: pole-matched bilinear

### 2.1 Continuous model and trapezoidal rule

Each mode $n$ (index dropped below) obeys

$$
\ddot q + 2\sigma \dot q + \omega^2 q = u/m, \qquad u = \sum_p w_p e_p .
$$

The state is physical, $(q, v)$ with $v = \dot q$. Apply the trapezoidal rule with
continuous parameters $(\Sigma, \Omega)$ that will be chosen by pole matching (2.2), and the
step-mean input $u$:

$$
q^+ - q = \tfrac{T}{2}(v + v^+), \qquad
v^+ - v = T\left[-\Omega^2 \bar q - 2\Sigma \bar v + u/m\right].
$$

Substituting the first into the second and solving for $v^+$:

$$
\Delta = 1 + T\Sigma + \left(\tfrac{T\Omega}{2}\right)^2, \qquad
v^+ = v - c_v v - c_q q + y_0 u, \qquad
q^+ = q + \tfrac{T}{2}(v + v^+),
$$

$$
c_v = \frac{2\left(T\Sigma + (T\Omega/2)^2\right)}{\Delta}, \qquad
c_q = \frac{T\Omega^2}{\Delta}, \qquad
y_0 = \frac{T}{m\Delta}.
$$

This is the **delta form**: the update adds a small increment to $v$. Storing $1 - c_v$
instead (a direct-form coefficient near 1) would cost the float32 build its decay
accuracy for long-ringing low modes: with $T_{60} = 30$ s at 48 kHz,
$\sigma T \approx 4.8\cdot10^{-6}$, and a coefficient near 1 rounded to float32 carries an
absolute error of about $6\cdot10^{-8}$, a 1% error in $\sigma$.

**Decay-separated form (amended during M1).** The plain delta form still fails near
Nyquist: there $c_v \to 2$ and the decay is again a small difference of $O(1)$ numbers
(T1 measured a 2.4% $T_{60}$ error at 20 kHz, $T_{60} = 60$ s, float32). The update
matrix has $\det = 1 - c_v + \tfrac{T}{2}c_q = r^2$, so the banks store
$\delta = c_v - \tfrac{T}{2}c_q = 1 - r^2$ instead of $c_v$ and advance

$$
v^+ = v - c_q\left(q + \tfrac{T}{2}v\right) - \delta\,v + y_0 u, \qquad
q^+ = q + \tfrac{T}{2}(v + v^+).
$$

This is the same trapezoidal update, but now $\det = 1 - \delta$ exactly for *any*
rounding of $T/2$ and $c_q$: the per-step decay depends only on $\delta$, a small number
with full relative precision ($\delta = -\mathrm{expm1}(-2\sigma T)$ for a resonant pair,
$1 - z_1 z_2$ in general). Measured after the change: worst $T_{60}$ error 0.06% and worst
frequency error 0.0005 cent over 20 Hz to 0.45 fs, $T_{60}$ 0.05-60 s, at 44.1, 48 and
96 kHz in float32.

### 2.2 Pole matching

The homogeneous update has characteristic polynomial $z^2 + a_1 z + a_2$ with

$$
a_1 = -\frac{2\left(1 - (T\Omega/2)^2\right)}{\Delta}, \qquad
a_2 = \frac{1 - T\Sigma + (T\Omega/2)^2}{\Delta}.
$$

Inverting for the target discrete poles $z_1, z_2$ ($a_1 = -(z_1 + z_2)$, $a_2 = z_1 z_2$):

$$
\Omega^2 = \frac{4}{T^2}\,\frac{1 + a_1 + a_2}{1 - a_1 + a_2}, \qquad
\Sigma = \frac{2}{T}\,\frac{1 - a_2}{1 - a_1 + a_2}.
$$

For a resonant mode the targets are $z = r e^{\pm i\theta}$ with $r = e^{-\sigma T}$ and
$\theta = \omega_d T$; with $\sigma = 0$ this reduces to the familiar prewarp
$\Omega = \tfrac{2}{T}\tan(\omega T/2)$, $\Sigma = 0$. The same formulas cover two real
poles (an overdamped mode, such as the M2 lumped board) and the rigid-body mode
$z_1 = z_2 = 1$ (the hammer: $\Omega = \Sigma = 0$).

**Coefficients without cancellation.** Write $\varepsilon_i = 1 - z_i$ and
$s = \varepsilon_1 + \varepsilon_2$, $p = \varepsilon_1 \varepsilon_2$. Then
$1 + a_1 + a_2 = p$, $1 - a_2 = s - p$, $1 - a_1 + a_2 = 4 - 2s + p$, and

$$
\Delta = \frac{4}{4 - 2s + p}, \quad
c_v = s - \frac{p}{2}, \quad
\delta = s - p, \quad
c_q = \frac{p}{T}, \quad
y_0 = \frac{T(4 - 2s + p)}{4m}, \quad
\Omega^2 = \frac{p\,\Delta}{T^2}, \quad
2\Sigma = \frac{(s - p)\,\Delta}{T}.
$$

For a resonant pair, $s = 2(1 - r) + 4r\sin^2(\theta/2)$ and
$p = (1 - r)^2 + 4r\sin^2(\theta/2)$, with $1 - r = -\mathrm{expm1}(-\sigma T)$. For real
poles $s_i$ of the continuous system, $\varepsilon_i = -\mathrm{expm1}(s_i T)$. Every
quantity is formed from small, accurately computed numbers, in double, then rounded once
to the audio-path type. Validity: $1 - a_1 + a_2 > 0$ unless a pole sits at $z = -1$
(Nyquist), so every mode needs $\theta < \pi$; $\Sigma \ge 0$ iff $|z_1 z_2| \le 1$;
$\Omega^2 \ge 0$ for any conjugate pair and any real pair below 1.

The free-decay frequency and $T_{60}$ are exact by construction (T1 tests the float32
rounding, not the method). The price of the bilinear map is a warped frequency response
between the poles; the poles themselves are exact.

### 2.3 Energy and the exact discrete balance

With $H = \tfrac{m}{2}\left(v^2 + \Omega^2 q^2\right)$, multiply the velocity equation by
$T m \bar v$ and use $q^+ - q = T\bar v$:

$$
H^+ - H = T\,u\,\bar v - T\,2\Sigma m\,\bar v^2 .
$$

Since $u \bar v = \sum_p e_p w_p \bar v$, summing over modes gives the bank balance
$H^+ - H = T\sum_p e_p \bar f_p - D$, with $D = T\sum_n 2\Sigma_n m_n \bar v_n^2 \ge 0$.
**The conserved quantity uses the mapped stiffness $m\Omega^2$**, not $m\omega^2$; it is
the discrete system's energy and the one every audit uses. It differs from the physical
energy by $O((\omega T)^2)$, negligible for low modes.

**Amended during the M2 review: heavily damped physical modes.** Read $\omega$ above as
the fastest pole of the mode, not its resonance. For a mode designed from a physical
mass, damping and stiffness (`design_physical_mode`) with a fast real pole $s_f$, the
mapped damping $2\Sigma m$ and stiffness $m\Omega^2$ are the physical $c$ and $k$
scaled by about $\tanh(x)/x$, with $x = |s_f| T / 2$. The poles, so every decay time
constant, stay exact. The impedance level, however, shifts at every frequency, DC
included. Two examples:

- The M2 lumped board (0.02 kg, 500 kg/s, 2e5 N/m) is realized as 489.5 kg/s and
  1.957e5 N/m, so the bridge mobility is 2.0-2.2% high from 10 Hz to 1 kHz (0.9% at
  3 kHz).
- A felt- or damper-like element of 2 g, 2000 kg/s and 2e6 N/m would come out near a
  tenth of its physical impedance.

This follows from the fixed choices: pole matching with the modal mass as a physical
input. It is accepted here. Tables for stiff, heavily damped elements must therefore be
checked against their mobility, not only their poles. A mass correction that restores
the level, at the cost of moving the error into the mass-controlled band, would need its
own ADR.

### 2.4 Port quantities

With $f_p = \sum_n w_{pn} v_n$ and the free increment $\delta v_n = -(c_{v,n} v_n + c_{q,n} q_n)$:

$$
\texttt{flow\_now}(p) = \sum_n w_{pn} v_n, \qquad
\texttt{flow\_free}(p) = \sum_n w_{pn}(v_n + \delta v_n), \qquad
Y_0(p, q) = \sum_n w_{pn} w_{qn}\, y_{0,n}.
$$

$y_{0,n} > 0$ always, so $Y_0$ is a Gram matrix with positive weights: symmetric PSD,
the discrete counterpart of a positive-real admittance. Per step a bank costs about
$4 + 4P$ multiply-adds per mode for $P$ ports (free pass and apply pass).

---

## 3. Craig-Bampton boundary coupling

### 3.1 Reduced model of a string

A string runs from a rigid termination at $x = 0$ (agraffe) to the bridge at $x = L$. A
point on the bridge has zero displacement in every fixed-boundary mode, so a port there
would have zero weights. Craig-Bampton splits the displacement into fixed-interface modes
plus one static constraint mode per boundary degree of freedom:

$$
y(x, t) = \sum_n q_n(t)\,\phi_n(x) + u_b(t)\,\psi(x), \qquad
\phi_n = \sin\frac{n\pi x}{L}, \qquad \psi = \frac{x}{L}.
$$

For the stiff string with hinged ends ($y = y'' = 0$), $\psi$ is exact: it solves
$EI\,y'''' - T y'' = 0$ with unit end displacement and $y'' = 0$ at both ends. The reduced
mass and stiffness matrices are

$$
M = \begin{bmatrix} \operatorname{diag}(m_n) & M_{qb} \\ M_{qb}^\mathsf{T} & M_{bb}\end{bmatrix},
\qquad
K = \begin{bmatrix} \operatorname{diag}(k_n) & 0 \\ 0 & K_{bb}\end{bmatrix},
$$

$$
m_n = \frac{\mu L}{2}, \qquad
M_{qb,n} = \int_0^L \mu\,\phi_n\psi\,dx = \mu L\,\frac{(-1)^{n+1}}{n\pi}, \qquad
M_{bb} = \frac{\mu L}{3}, \qquad
K_{bb} = \frac{T_s}{L}
$$

($T_s$ the tension; the stiffness term adds nothing to $K_{bb}$ since $\psi'' = 0$). The
stiffness coupling is zero, the Craig-Bampton property: the modes keep their analytic
frequencies, and all coupling is inertial through $M_{qb}$. $K_{bb} = T_s/L$ is the static
spring each string adds to the bridge.

An interior port $i$ at $x_i$ (hammer, damper, pickup) sees
$f_i = \sum_n w_{in} v_n + \psi_i v_b$ with $w_{in} = \phi_n(x_i)$ and $\psi_i = x_i/L$.

### 3.2 Discrete equations

Trapezoidal rule, step-mean efforts, and $\bar{\ddot u}_b = (v_b^+ - v_b)/T$:

$$
m_n\frac{v_n^+ - v_n}{T} + M_{qb,n}\frac{v_b^+ - v_b}{T} + c_n \bar v_n + k_n \bar q_n
= \sum_i w_{in} e_i,
$$

$$
M_{bb}\frac{v_b^+ - v_b}{T} + \sum_n M_{qb,n}\frac{v_n^+ - v_n}{T} + K_{bb}\bar u_b
= \sum_i \psi_i e_i + \bar R,
$$

where $\bar R$ is the force the host (bridge) exerts on the string's end; the string pushes
on the host with $-\bar R$.

The first line is exactly the bank update of section 2 if the inertial coupling is treated
as one more port, $\beta$, with weights $w_{\beta n} = M_{qb,n}$ (kg) and effort
$e_\beta = -(v_b^+ - v_b)/T$ (minus the mean boundary acceleration). Its flow
$\sum_n M_{qb,n} v_n$ is a momentum. So a Craig-Bampton string **is** a `ModalBank` with
ports {interior ports, $\beta$} plus four boundary constants
$(M_{bb}, K_{bb}, \psi_i)$ and two boundary states $(u_b, v_b)$. No special mode code.

**Energy.** With $H_s = \tfrac12 \hat v^\mathsf{T} M \hat v + \tfrac12 \hat q^\mathsf{T} K \hat q$
($\hat v = [v; v_b]$, $\hat q = [q; u_b]$), multiplying the mode equations by $T\bar v_n$ and
the boundary equation by $T\bar v_b$ and summing gives exactly

$$
H_s^+ - H_s = T\sum_i e_i \bar f_i + T\,\bar R\,\bar v_b - T\sum_n c_n \bar v_n^2 .
$$

$H_s$ uses $k_n = m_n\Omega_n^2$ (mapped), consistent with the bank.

### 3.3 The string seen from the bridge: hybrid relation

Let $\delta = v_b^+ - v_b$. Using the bank's affine map for ports $i$ and $\beta$
($P_\text{free}$, $P_\text{now}$ are $\beta$'s free and current flows, $Y$ its $Y_0$
blocks) and $u_b^+ = u_b + \tfrac{T}{2}(2v_b + \delta)$:

$$
\bar R = Z_s\,\delta + R_0 + \sum_i G_i e_i, \qquad
f_i^+ = \tilde f_i + \sum_j Y_{ij} e_j - G_i\,\delta,
$$

$$
Z_s = \frac{M_{bb} - Y_{\beta\beta}/T}{T} + \frac{K_{bb}T}{4}, \quad
R_0 = \frac{P_\text{free} - P_\text{now}}{T} + K_{bb}\left(u_b + \tfrac{T}{2}v_b\right)
- \sum_i \psi_i e_{\text{ext},i}, \quad
G_i = \frac{Y_{\beta i}}{T} - \psi_i, \quad
\tilde f_i = f_{\text{free},i} + \psi_i v_b .
$$

Here $e_i$ are the efforts the cluster solves at interior ports. A known external effort
$e_{\text{ext},i}$ is folded into the free pass (section 1), so it reaches $P_\text{free}$
through $Y_{\beta i}e_{\text{ext},i}$. Its full share of $\bar R$ is $G_i e_{\text{ext},i}$,
so $R_0$ carries the remaining $-\psi_i e_{\text{ext},i}$, the constraint mode's lever arm
(amended after the M2 review: the first draft omitted it; the code always had it).

**Passivity (corrected after the M2 review).** The off-diagonal terms are antisymmetric
($-G_i$ and $+G_i$), so the symmetric part of the hybrid matrix is
$\operatorname{diag}(Y, Z_s)$. $Z_s > 0$ makes the one-step relation monotone, so the
per-sample solve is well posed, but it does not bound the stored energy $H_s$ of 3.2, and
the first draft was wrong to call it the passivity condition. The string is passive when
$H_s \ge 0$, that is when the Craig-Bampton mass matrix is positive definite and
$K_{bb} \ge 0$. The mass matrix is positive definite if and only if its Schur complement is
positive,

$$
S = M_{bb} - \sum_n \frac{M_{qb,n}^2}{m_n} > 0 .
$$

With $y_{0,n} = T/(m_n\Delta_n)$ and $\Delta_n \ge 1$,

$$
M_{bb} - \frac{Y_{\beta\beta}}{T} = M_{bb} - \sum_n \frac{M_{qb,n}^2}{m_n\Delta_n}
= S + \sum_n \frac{M_{qb,n}^2}{m_n}\Big(1 - \frac{1}{\Delta_n}\Big) \;\ge\; S,
$$

so $S > 0$ implies $Z_s > 0$, but not conversely. The warping slack can be as large as $S$
itself ($9.9\cdot10^{-6}$ kg against $S = 1.03\cdot10^{-5}$ kg for a 220 Hz, 0.6 m string
with 72 modes), and a component with $S \le 0$ inside the slack passes a $Z_s$ check, then
diverges on a light host. `CBString::prepare()` therefore requires
$S > 10^{-6}M_{bb}$ (computed from the weights and masses the bank stores), every
$m_n > 0$, $K_{bb} \ge 0$ and $Z_s > 0$. The analytic string constants always pass: across
the piano table, $S/M_{bb} \ge 6\cdot10^{-3}$.

For the string, $S$ equals $(2\mu L/\pi^2)\sum_{n > N} n^{-2} \approx 2\mu L/(\pi^2 N)$: the
mass the truncated modes leave at the boundary. It tends to zero as $N \to \infty$, which
is why a string end has no lumped mass. $Z_s$ is of the order of the characteristic
impedance $\sqrt{T_s\mu}$, as a discrete string end must be. All of $Z_s$, $G_i$, $Y_{ij}$
are control-rate constants (they move with tension).

$G_i$ is the part of an interior force that reaches the boundary within the same step. For
the string it is the truncation residual of the sine series of $x/L$,

$$
G_i = \sum_n \frac{2(-1)^{n+1}\sin(n\pi x_i)}{n\pi\Delta_n} - x_i,
\qquad |G_i| < \frac{2}{\pi N(1 - x_i)},
$$

about $10^{-3}$ at the C4 strike point. A wrong sign pattern of $M_{qb}$ or a wrong $\psi_i$
leaves $Z_s$, the free-mass eigenfrequencies and every energy audit unchanged (they depend on
$M_{qb}^2$, and the audits are self-consistent) but makes $G_i$ of order one, so a hammer
force reaches the bridge before its wave can. The tests check $G_i$ against this series and
check that an interior impulse reaches the bridge no earlier than the wave travel time.

### 3.4 Strings on bridge segments: the per-sample solve

String $s$ hangs on host port $h(s)$ with weight $w_s$: $v_{b,s} = w_s f_{h(s)}$ at all
times, so $\delta_s = w_s \Delta_h$ with $\Delta_h = f_h^+ - f_h$, and the host port receives
effort $-w_s\bar R_s$. (Vertical polarization $w = 1$; horizontal $w = \sqrt{\kappa_h}$,
section 5.2.)

**Establishing the invariant (amended after the M2 review).** Each step keeps
$v_{b,s} = w_s f_{h(s)}$: the boundary moves to the host port's actual end-of-step velocity.
Nothing in a step establishes it. `Cluster::prepare()` and `Cluster::sync_boundaries()` set
$v_{b,s} = w_s f_{h(s)}$ and $u_{b,s} = w_s x_{h(s)}$, with $x_h = \sum_n w_{hn} q_n$ the host
port displacement (an unattached string gets $u_b = v_b = 0$). Call `sync_boundaries()`
after changing a host's state directly (`set_state`, `clear`) or after
`CBString::reset_boundary()`. Otherwise the next step snaps $v_b$ onto the host motion, and
the energy of that snap, $\tfrac12 M_{bb}$ times the change of $v_b^2$ plus the coupling
term, appears in no audit (2.4e-2 of the step's energy scale in the review's example).
Attaching a string to a ringing host and re-running `prepare()` is exact for the same
reason. Hosts of strings never sleep in M2 (section 8), so sleep cannot break the invariant.

Let $Y_H$ be the host's $Y_0$ block over its segment ports and
$e_{J,h}$ any junction efforts at those ports. The host flow equation

$$
\Delta_h = (f_{\text{free},h} - f_h) + \sum_{h'} Y_{H,hh'}\Big(e_{J,h'} - \sum_{s \in h'} w_s \bar R_s\Big)
$$

with $\bar R_s = Z_s w_s \Delta_{h(s)} + R_{0,s} + \sum_i G_{si}e_{si}$ is linear in $\Delta$:

$$
(I + Y_H Z_H)\,\Delta = (f_\text{free} - f)_H + Y_H\left(e_{J,H} - R_{0,H} - \hat G e_S\right),
$$

$$
Z_H = \operatorname{diag}_h\Big(\sum_{s\in h} w_s^2 Z_s\Big), \quad
R_{0,H} = \Big(\sum_{s\in h} w_s R_{0,s}\Big)_h, \quad
(\hat G e_S)_h = \sum_{s \in h} w_s \sum_i G_{si} e_{si}.
$$

Per sample: each string computes $R_{0,s}$ and $\tilde f_{si}$ from its free pass, the
segments solve $\Delta = \mathcal M[\cdots]$ with $\mathcal M = (I + Y_H Z_H)^{-1}$, and each
string reads its $\delta_s$ back. The strings are eliminated analytically; only the
$H\times H$ system remains (H = 1 in M2, 16 for the piano). $\mathcal M$ is recomputed at
control rate when tensions change ($H^3 = 4096$ multiply-adds for 16 segments), so tension
automation never recompiles. $\mathcal M Y_H$ is symmetric (push-through identity), so all
derived admittances stay symmetric.

**Energy across the attachment.** The host gains $-T w_s \bar R_s \bar f_h$ and the
string gains $T\bar R_s \bar v_b = T \bar R_s w_s \bar f_h$: they cancel exactly, so the
attachment is lossless by construction.

### 3.5 Effective admittance at solver ports

Junctions and contacts act on *solver ports*: interior ports of strings, host ports, and
ports of plain banks (hammers). After the segment elimination, the end-of-step flows at
solver ports are affine in the solver-port efforts, $f_S^+ = \varphi_S + \mathcal Y e_S$, with

$$
\mathcal Y_{si,s'j} = [s = s']\,Y_{s,ij} + G_{si}\,w_s(\mathcal M Y_H)_{h(s)h(s')}\,w_{s'}G_{s'j},
\qquad
\mathcal Y_{si,h} = -G_{si}\,w_s(\mathcal M Y_H)_{h(s)h},
\qquad
\mathcal Y_{h,h'} = (\mathcal M Y_H)_{hh'},
$$

plain-bank ports keep their own $Y_0$. $\varphi_S$ is the same elimination evaluated with
$e_S = 0$. Each entry is $O(1)$ given $\mathcal M Y_H$, so a solver can build only the block
for currently active contacts (needed at M3, where 230 hammer ports exist but few are
active).

---

## 4. Linear junctions

A junction $j$ acts on a weighted combination of solver-port flows, $f_{\text{rel},j} = C_j f$,
with force $\lambda_j$ and port efforts $e = -C^\mathsf{T}\lambda$. Its absorbed power is
$\lambda_j \bar f_{\text{rel},j}$.

- **Rigid**: $C_j f^+ = 0$.
- **Spring-damper** $(k, c)$, relative displacement $x$ tracked by the junction:
  $\lambda = k\bar x + c\bar f_\text{rel}$ with $x^+ = x + \tfrac{T}{2}(f_\text{rel} + f_\text{rel}^+)$, so

$$
\lambda = k x + g\,(f_\text{rel} + f^+_\text{rel}), \qquad g = \frac{kT}{4} + \frac{c}{2},
$$

  and $\lambda\bar f_\text{rel} T = \tfrac{k}{2}(x^{+2} - x^2) + Tc\,\bar f_\text{rel}^2$:
  lossless spring, non-negative damper.

Both fit $C f^+ - S\lambda = r$ with $S_{jj} = 1/g_j$, $r_j = -(k_j x_j/g_j + f_{\text{rel},j})$
for spring-dampers and $S_{jj} = r_j = 0$ for rigid ones. With $f^+ = \varphi + \mathcal Y e$:

$$
\underbrace{(C\mathcal Y C^\mathsf{T} + S)}_{A}\,\lambda = C\varphi - r, \qquad e = -C^\mathsf{T}\lambda .
$$

$A$ is symmetric positive definite, factored (Cholesky) off the audio thread or at
control rate. This is DESIGN.md's $e = K\cdot(\text{residual of free flows})$ with
$K = -C^\mathsf{T}A^{-1}$.

**Rigid junctions constrain the end-of-step flow.** The mean-flow alternative
$f_\text{rel} + f_\text{rel}^+ = 0$ is exactly energy-neutral (it is the $g \to \infty$
limit of the trapezoidal damper) but lets any violation ring at Nyquist. The end-of-step
form projects the violation away each step; its power $\lambda f_\text{rel}/2$ is non-zero
only by the previous step's rounding residual. The audits report it as constraint work and
require it to stay at rounding level. A junction added between parts already moving
apart dissipates the mismatch in one step (an inelastic join), which the 20 ms fade of
Tier C topology changes already implies.

---

## 5. Exciters and the Hunt-Crossley contact

### 5.1 Hammer

The hammer is a `ModalBank` with one rigid-body mode ($z_1 = z_2 = 1$):
$v_H^+ = v_H + (T/m_H)u$. One port of weight 1 gives `flow_free` $= v_H$ and
$Y_0 = T/m_H$. Free flight, contact and rebound need no special code.

### 5.2 Hammer to string geometry

The contact compression is $d = x_H - (\cos\theta\, y_v + \sin\theta\, y_h)$, where $y_v$, $y_h$
are the vertical and horizontal displacements at the strike point. The constraint row is
$C = [1, -\cos\theta, -\sin\theta]$ over (hammer port, vertical port, horizontal port), so
the force splits as $(\cos\theta, \sin\theta)F$ and the contact power stays $F\dot d$.
**Interpretation:** DESIGN.md's "95% vertical, 5% horizontal" sets the direction,
$\tan\theta = 0.05/0.95$ ($\theta = 3.0°$). Literal fractions 0.95 and 0.05 would not form a
unit direction.

**Interpretation:** the horizontal polarization's "reduced bridge admittance (factor 0.1)"
is an attachment weight $w = \sqrt{0.1}$ on the same segment degree of freedom, so the
horizontal string sees $0.1\,Y_\text{segment}$ and the two polarizations exchange energy
through the bridge (the physical origin of polarization coupling).

**Consequence found in M2.** With both polarizations at the same frequency, the
combination $-w\,y_v + y_h$ (weights $(1, w)$) exerts no net force on the segment: it is
an exact dark mode, holds about a quarter of the hammer's horizontal-leaning excitation,
and never reaches the board. The two-stage decay then disappears from the output. A small
polarization frequency offset breaks the degeneracy (Weinreich's mechanism): with 0.3
cent the C4 output shows a first stage at $T_{60} = 2.3$ s and an aftersound at 13.7 s.
M2 adds `polarization_detune_cents` (piano-table default 0.3); see PROGRESS.md.

### 5.3 Contact law in discrete-gradient form

DESIGN.md's law is $F = k d^\alpha + c\,d^\alpha \dot d$ for $d > 0$, else 0. With
$V(d) = k[d]_+^{\alpha+1}/(\alpha+1)$ and $\Delta d = d^+ - d$:

$$
F_\text{el}(d, d^+) = \frac{V(d^+) - V(d)}{d^+ - d}, \qquad
F = \max\!\left(0,\; F_\text{el}\left(1 + \frac{c}{k}\frac{\Delta d}{T}\right)\right).
$$

As $T \to 0$, $F_\text{el} \to k d^\alpha$ and $(c/k)\Delta d/T \to (c/k)\dot d$, so
$F \to k d^\alpha + c d^\alpha \dot d$. The damping term uses the same discrete-gradient
factor $F_\text{el}$ in place of $k d^\alpha$.

**Energy.** The work done on the contact over the step is $F\Delta d = \Delta V + D_c$ with
$D_c = (F - F_\text{el})\Delta d$:

- unclamped: $D_c = (c/k)F_\text{el}\,\Delta d^2/T \ge 0$, because $V$ is non-decreasing
  so $F_\text{el} \ge 0$;
- clamped ($F = 0$): clamping needs $1 + (c/k)\Delta d/T < 0$, hence $\Delta d < 0$, hence
  $D_c = -F_\text{el}\Delta d \ge 0$.

So the elastic part conserves energy exactly and the dissipated power is never negative,
as DESIGN.md requires. **Interpretation:** the clamp at $F \ge 0$ (no adhesion) is added;
DESIGN.md's law can turn slightly attractive at the end of restitution.

**Numerics of $F_\text{el}$.** If both $d, d^+ \le 0$, $F_\text{el} = 0$. If they straddle 0,
the direct quotient has no cancellation. If both are positive and
$|\Delta d| < 10^{-4}\,\bar d$, use the midpoint series
$F_\text{el} = k[\bar d^{\,\alpha} + \alpha(\alpha-1)\bar d^{\,\alpha-2}h^2/6]$ with
$h = \Delta d/2$ (truncation $O((h/\bar d)^4) < 10^{-16}$); otherwise the quotient (at most
4 digits lost, $10^{-12}$ relative). The Newton derivative uses the matching expressions.

### 5.4 Reduced contact system and Newton, nested with the linear solve

Solver-port efforts are $e_S = -C_L^\mathsf{T}\lambda - C_C^\mathsf{T}F$ (linear junctions and
contacts). Eliminating the linear junctions from section 4:

$$
\lambda = \lambda_0 - A^{-1}C_L\mathcal Y C_C^\mathsf{T} F, \qquad
\lambda_0 = A^{-1}(C_L\varphi - r),
$$

$$
\dot d^+ = C_C f^+ = a - B F, \qquad
a = C_C(\varphi - \mathcal Y C_L^\mathsf{T}\lambda_0), \qquad
B = C_C\mathcal Y C_C^\mathsf{T} - C_C\mathcal Y C_L^\mathsf{T} A^{-1} C_L \mathcal Y C_C^\mathsf{T}.
$$

$B$ is the symmetric positive semidefinite Schur complement. The compression update is
trapezoidal, so $\Delta d = \Delta d_\text{free} - \tfrac{T}{2}BF$ with
$\Delta d_\text{free} = \tfrac{T}{2}(\dot d + a)$. The affine map $(a, B)$ **is** the
linear cluster solve in closed form: evaluating it inside a Newton iteration is DESIGN.md's
"cheap linear solve re-run inside each iteration".

For one contact the unknown is the scalar $F$:

$$
R(F) = F - \Phi\!\left(\Delta d_\text{free} - \tfrac{T}{2}bF\right), \qquad
R'(F) = 1 + \tfrac{T}{2}\,b\,\Phi'(\Delta d).
$$

$\Phi$ is non-decreasing in $\Delta d$ (the secant slope of the convex $V$ rises with $d^+$,
and the damping factor keeps it monotone), so $R$ is strictly increasing with a unique
root in the bracket $[0, \Phi(\Delta d_\text{free})]$: $R(0) \le 0 \le R(\Phi(\Delta d_\text{free}))$.

- Warm start from the previous step's force, linearly extrapolated from the last two
  steps (amended during M1), clipped into the bracket. At onset, when the force before the
  last one is zero, the start is cold (amended after the second M2 review): after a restrike
  or a fast re-contact the root is 10-25 times the small onset force, and from a cold start
  the solve takes the secant start from the classified bracket (below).
- Safeguarded Newton: a step that leaves the bracket, or is not finite, is replaced by
  bisection, and the bracket shrinks with the sign of $R$.
- **Root side of $x = 0$ (amended after the M2 review).** $x = d + \Delta d_\text{free} -
  \tfrac{T}{2}bF$ is the end compression, and $F_0 = (d + \Delta d_\text{free})/(\tfrac{T}{2}b)$ ends
  the step at $x = 0$. If $F_0$ lies in the bracket, one law evaluation at $x = 0$ exactly
  (not at $x(F_0)$, which rounds) gives the sign of $R(F_0)$ and so the side of $x = 0$ the
  root is on; $F_0$ becomes the lower end (root with $x^* < 0$: the contact opens within the
  step) or the upper end. For $d \le 0$, $\Phi(d, 0) = 0$ and no evaluation is needed. When
  $F_0$ is the upper end its residual is known, and a warm start outside the bracket starts
  at the secant point between $(0, -\Phi(\Delta d_\text{free}))$ and $(F_0, R(F_0))$.
- **Two step variables (amended during M1 and after the M2 review).** With
  $\kappa = \tfrac{T}{2}b\,\Phi'$, the step is Newton on $\log\Phi(x) - \log F(x)$ in $\log x$ when
  all of these hold, and Newton on $R$ in $F$ otherwise:
  - $\kappa > 1$ (stiff). In $F$ a stiff power law converges only linearly, by a factor of
    about $1 - 1/\alpha$ per step, whenever the free prediction overshoots; in $\log x$ the
    power law is nearly linear. The T4 fuzz found this (about 50 000 non-convergences in 98
    double-precision scenes; zero after).
  - The elastic part of $\Phi'$, $\partial_{d^+}F_\text{el}\,(1 + \tfrac{c}{k}\Delta d/T)$, is at least the
    damping part $F_\text{el}\,\tfrac{c}{k}/T$. $\log x$ linearizes the power law, not the
    damping factor. With ordinary damped felt ($c/k$ of 0.5-1 s/m) the damping part
    dominates; T3 then failed on 15 of 63 treble runs at $c/k = 1$ s/m (review finding).
  - Power-law-like: the log-log slope $x\Phi'/\Phi \ge 1$, and $x > 0$, and the root has
    $x^* > 0$. With $d > 0$ the secant $\Phi(d, x)$ tends to $V(d)/d$ as $x \to 0^+$ (log-log
    slope $\to 0$), and there $\log x$ crawled toward $x = 0^+$ while the step test passed: the
    review found forces up to 99.9% below the root flagged converged.
- From the clamped region ($\Phi = 0$: the damping factor is $\le 0$) Newton would jump to
  $F = 0$. Instead the bracket shrinks to the clamp boundary $x_c = d - Tk/c$, where
  $R(F_c) = F_c > 0$, and the step is Newton from $F_c$ with the boundary's one-sided slope
  $1 + \tfrac{T}{2}b\,F_\text{el}\,\tfrac{c}{k}/T$; a step outside the bracket bisects.
- At most 6 iterations. Converged when the step is finite,
  $|F_{k+1} - F_k| \le 10^{-9}\max(F_{k+1}, F_\text{tiny})$, and the residual agrees with it,
  $|R(F_k)| \le 2(1 + \kappa)\,10^{-9}\max(F_k, F_\text{tiny})$ (near the root
  $|R| = (1 + \kappa)|F_{k+1} - F_k|$ in both variables). Without the residual test a tiny
  $\log x$ step far from the root, or one that overflowed to $-\infty$ (where
  $\infty \le 10^{-9}\infty$ passed), counted as convergence. The result is $F_{k+1}$, one Newton
  step past the last evaluation. Where $(1 + \kappa)\,10^{-9} > 1$ the residual test allows
  $|R| > F$ and decides nothing (amended after the second M2 review: a barely touching
  contact, $d = 6\cdot10^{-12}$ m, whose root releases $0.7\,\mu$m past $x = 0$, met it from
  $x = 0$, where $\kappa = 2\cdot10^{14}$, and stopped $6\cdot10^{-5}$ below the root). Such a step
  is confirmed by one more evaluation at $F_{k+1}$ and converges only if
  $|R(F_{k+1})| \le 10^{-9}F_{k+1}$ plus the rounding of $x$ times $\Phi'$; since $R' \ge 1$,
  $|F_{k+1} - F^*| \le |R(F_{k+1})|$. That input now ends unconverged, with the passive
  fallback. The predicate is a function (`solve_contact_step_converged`) with a direct test:
  the slope gate and the root-side test keep every solve input away from the overflow and
  the crawl it guards against.
  On non-convergence the solver returns the **passive** end of the bracket, judged at
  the returned force: the upper end if the contact is still compressing there
  ($F \ge \Phi \ge F_\text{el}$), the lower end if it is releasing there
  ($F \le \Phi \le F_\text{el}$), else the force that leaves $d$ unchanged (no work), clamped
  into the bracket (when $|\Delta d_\text{free}|$ is below half an ulp of $d$, $d + \Delta d_\text{free}$
  rounds to $d$, and that force could be negative or above $\Phi$; seen only below
  $10^{-150}$ m). A single contact therefore never creates energy, converged or not, and
  every result lies in $[0, \Phi(\Delta d_\text{free})]$. DESIGN.md says "keep the last iterate";
  the last iterate can create energy (the fuzz found a scene that blew up), so this is a
  proposed change. The event is still counted; T3 requires zero. A cluster with one contact
  retries a missed solve once from its result (amended after the second M2 review: a
  restrike used up the 6 iterations from a poor warm start). With two or more contacts a
  failed joint solve takes the freeze force below, so passivity holds for any number of
  contacts, converged or not (question 20).
  On 120 000 random problems over the fuzz law ranges (`tests/cpp/test_contact.cpp`,
  checked against bisection) there are no false convergences, and 4.6% miss the tolerance
  in 6 iterations, mostly from cold or far warm starts (before: 745 false convergences,
  34% unconverged). The test bounds each of its four families at about twice the measured
  count (1294, 475, 3606 and 200 of 30 000), so losing a safeguard fails it: bisecting from
  the clamped region instead of the boundary Newton step gives 4283 in the first family.
- Active set: if $d \le 0$ and $d + \Delta d_\text{free} \le 0$, then $R(0) = 0$ exactly and
  the contact is skipped. If that holds for every contact, the solve ends there.
- **Several active contacts (amended after the M2 review).** Unisons on one hammer,
  simultaneous hammers, and later snare wires and the hi-hat's rim contacts. Every contact
  satisfies $F_c = \Phi_c(x_c(F))$ with $x = d + \Delta d_\text{free} - \tfrac{T}{2}BF$, and the solve is
  judged on the **joint residual** $G_c = F_c - \Phi_c(x_c(F))$, evaluated with every contact's
  final force: converged when $|G_c| \le 10^{-9}\max(F_c, F_\text{tiny})$ for every $c$ (plus the
  rounding of $x_c$ times $\Phi_c'$, which matters only for a tiny force sharing ports with
  large ones). Block Gauss-Seidel stopped after 8 sweeps on the last change instead; each
  scalar solve was passive only against the other forces as they stood mid-sweep, and two
  stiff lossless walls on a 10 mg port created 170 $E_0$ with every flag reading converged
  (its rate is about $\kappa_0\kappa_1 B_{01}^2/((1+\kappa_0)(1+\kappa_1)B_{00}B_{11})$, near 1 when
  stiff contacts share a light port). The algorithm:
  1. Evaluate $G$ at the warm start. Contacts with $|G_c| > 10^{-3}\max(F_c, \Phi_c)$ (onset,
     release, a clamp) get a scalar solve with the other forces held, in order; its bracket,
     root-side test and $\log x$ variable put them in the right region, where an F-space
     joint step would crawl. (Without these scalar solves the joint Newton failed on 550 and
     91 steps of the two wall scenes below; the gate value between 0 and 0.1 changed nothing.)
  2. Joint safeguarded Newton on the live contacts $A$ ($F_c > 0$ or $\Phi_c > 0$, or live at
     an earlier evaluation of the step: amended after the second M2 review, when a contact
     at its activation boundary left and rejoined the set from one evaluation to the next):
     $(I + \mathrm{diag}(\Phi')\tfrac{T}{2}B_{AA})\,\delta F = -G_A$, nonsingular because $B$ is PSD
     (the matrix's eigenvalues are real and at least 1), solved by LU with partial pivoting
     (`la::lu_factor`). Armijo backtracking on $\sum_c G_c^2$ with projection onto $F \ge 0$;
     a Gauss-Seidel sweep when the Newton step is not finite (it still descends on the
     problem's convex complementary energy); the scalar solve, with its safeguards and
     passive fallback, when one contact is live. That step converges only if the joint
     residual meets the tolerance too; a missed scalar solve keeps its passive bracket end
     (every other contact then has $F = \Phi = 0$).
  3. Once $G$ meets the tolerance, one more Newton step from that evaluated point polishes
     $F$, as the scalar solve's last step does, so the residual left in the energy balance
     is second order (without it the wall scenes' energy drifted to 10 times T4's double
     bound).
  4. At most 16 joint evaluations (8 until the second M2 review: with the freeze below, a
     Newton cut off one evaluation short of quadratic convergence lost a nearly exact force
     split, and three walls on a 10 mg port failed 4 799 steps a second with 8 and none
     with 16). A converged step stops at its first acceptable evaluation, so only failing
     steps pay for the budget. If the evaluations run out, the step counts as not converged
     (once per step, for every active contact), and every force becomes the freeze force.

  **The freeze (amended after the second M2 review).** A failed joint solve used to end
  with one Gauss-Seidel sweep, which left each force passive only against the other forces
  as they stood mid-sweep. On stiff contacts sharing light bodies those forces did negative
  work, and failed steps compounded: two walls on a 16 mg body at 22.05 kHz went from
  $E_0 + W = 0.12$ J to $1.4\cdot10^{9}$ J in 1 322 steps, and 11 of 72 stiff chains of
  1 mg-0.1 g bodies went non-finite. The freeze force solves the linear complementarity
  problem over all contacts
  $$
  F \ge 0, \qquad w = (g - \Delta d_\text{free}) + \tfrac{T}{2}(B + E)\,F \ge 0, \qquad F\cdot w = 0,
  $$
  with $g_c = \max(0, -d_c)$, an open contact's gap (0 for a closed one), and $E$ a small
  diagonal regularization. With $\Delta d = \Delta d_\text{free} - \tfrac{T}{2}BF$, a contact with
  $F_c > 0$ ends at $\Delta d_c = g_c$ (up to $\tfrac{T}{2}E_{cc}F_c$): a closed contact stops
  compressing, and an open one stops at $x = 0$. A contact with $F_c = 0$ has
  $\Delta d_c \le g_c$: it releases or stays open. Every contact's actual work
  $F\Delta d - (V(d^+) - V(d))$ is then $\ge 0$: zero for a closed contact that holds,
  $-\Delta V \ge 0$ for one that releases, $F_c g_c \ge 0$ for an open one that comes to touch,
  and 0 for one that stays open. Passivity therefore holds for any number of contacts,
  converged or not. The freeze conserves rather than dissipates: a held contact's compression
  rate reverses (trapezoidal $\Delta d = 0$).
  - $B$ can be singular (unison strings on one hammer, walls on one port).
    $E_{cc} = \epsilon B_{cc}$ makes the matrix positive definite, and the problem is solved on
    the unit-diagonal scaling $S\tfrac{T}{2}(B + E)S$, $S = \mathrm{diag}(\tfrac{T}{2}B_{cc})^{-1/2}$,
    by Murty's least-index principal pivoting (`lcp_least_index`: Cholesky of the basic
    block, then flip the least index whose basic variable is negative). On a P-matrix it
    ends after at most $2^C - 1$ pivots; the cap is $2^C$.
  - $\epsilon = 10^{-12}$. Floor: `la::cholesky_factor` refuses pivots below $10^{-13}$ of the
    diagonal, and with $B$ singular the smallest pivot is about $\epsilon$. It is raised to
    $16\,C\,\varepsilon \max_c C_c\mathcal Y C_c^\mathsf{T}/B_{cc}$ where junctions cancel most of a
    row's own admittance and so amplify the rounding of $B$. Ceiling: before refinement a
    closed contact compresses by $\tfrac{T}{2}E_{cc}F_c$, and its work is off by at most
    $2\epsilon\sqrt{(\alpha + 1)\kappa/\alpha}$ of the step's energy scale (its kinetic and stored
    parts), under the audit's $10^{-9}$ for $\kappa$ up to about $2\cdot10^5$. One step of
    iterative refinement toward the unregularized equations, kept only if every force stays
    $\ge 0$, leaves $O(\epsilon^2)$.
  - Past the pivot cap (never seen) every contact is glued instead,
    $\tfrac{T}{2}(B + E)F = \Delta d_\text{free}$, refined the same way: every $\Delta d$ is about 0
    and every contact's work about 0, whatever the sign of $F$ (a glued contact may pull). A
    contact held by rigid junctions ($B_{cc}$ below $10^{-9}$ of $C_c\mathcal Y C_c^\mathsf{T}$: no force
    moves it, and its freeze force would be unbounded) is left out and keeps its law, a
    scalar solve with the others' freeze forces, passive on its own.
  - The step still counts as a Newton failure; `Cluster::contact_freezes()` and
    `contact_glues()` count the freezes, and `set_freeze_pivot_limit()` (a testing aid) forces
    the glue. Cost on stiff 1 mg chains (release build): the freeze itself takes 125 ns for 3
    contacts (2 pivots) and 250 ns for 4 (3 pivots); a failed step, 16 evaluations and the
    freeze, has a median of 3.9-4.5 µs and a 99th percentile of 4.2-6.4 µs, against
    1.7-3.2 µs for a converged step of the same scenes (one sample at 48 kHz is 20.8 µs).
  - Against the previous fallback, on the second review's programs (double): the two walls
    stay below $E_0 + W$, with the worst contact work $-2\cdot10^{-15}$ J instead of
    $-1.3\cdot10^{9}$ J; the 72 chains stay finite, with energy growth below $10^{-11}$ of
    $E_0 + W$; 3 000 random scenes with 2-4 contacts on 1 mg-1 g bodies have no failure of
    T4's double bound (3 before), no scene creating more than $10^{-6}$ of its scale (14),
    worst growth $1.5\cdot10^{-5}$ ($1.1\cdot10^{11}$), and 7 384 failed steps (9 708). Where the
    joint Newton cannot converge (chains of 1 mg bodies pushed by 20 N, $\omega_c T$ of 10-17 at
    the operating compression; a 1 µg body on 20 kN walls, $\omega_c T$ near 1000), the lossless
    freeze lets the failing step recur, often every other step on a period-2 orbit of the
    trapezoidal rule, where the old sweep dissipated and drifted out (question 23). No freeze
    has reached the pivot cap: 159 088 freezes in the 72 chains and 5 972 in the 3 000 random
    scenes, none glued.

  Storage is allocated from the arena in `init`, bounded by the contact capacity. Each
  contact's state is written from the final forces, including its scalar problem given the
  others' final forces, which the scalar solve reproduces. Regression scenes (double, 1 s,
  `tests/cpp/test_contact.cpp`): the two wall scenes of the review and a 0.1 g hammer at
  3 m/s on two bodies, with zero failures, per-step balance below $6\cdot10^{-16}$, and an
  energy excess of at most $7\cdot10^{-4}$ of T4's double bound (before: 2 237 and 47 997
  failed steps, $1.7\cdot10^{2}$ and $2.8\cdot10^{2}\,E_0$ created by one contact, and the impact
  ending at $E_0(1 + 1.8\cdot10^{-8})$). Three walls on one 10 mg port (the second review's
  cycling scene) must converge as well. Scenes that must fail some steps (two walls on a
  16 mg body at 22.05 kHz, also with every freeze glued; a stiff three-contact chain of 1 mg
  bodies; a 10 mg body pushed into a stiff wall, for the scalar fallback) are checked on
  every step: finite, within T4's double bound, every contact's $F\Delta d - \Delta V$, computed
  from the law's potential, above $-10^{-12}$ of the step scale with the audit's own measure
  agreeing, and `newton_failures` counting exactly the steps whose joint residual, rebuilt
  from `ContactState`, misses the tolerance. On the M2 key the coupling is weak (the
  hammer-mass cross term $T/m_H \approx 2\cdot10^{-3}$ s/kg against a string driving-point
  admittance of about $0.2$ s/kg): a unison-3 strike costs 29% less than the 8-sweep
  Gauss-Seidel did.
- After the solve the compression advances with the *actual* flows,
  $\Delta d = \tfrac{T}{2}(\dot d + \dot d^+)$, which keeps the contact's state consistent
  with the banks bit for bit. The audit books each contact's law dissipation
  $(\Phi - F_\text{el})\Delta d$ at that motion, which matches the actual work only where the
  law is met (so the per-step balance also tests the solve's residual), and, separately,
  the actual dissipation $F\Delta d - (V(d^+) - V(d))$, the passivity measure that holds
  converged or not (section 7).

**Precision.** The contact and junction solve runs in double in every build (a few dozen
operations per active contact per sample); banks stay float32 in release builds. The
$10^{-9}$ tolerance cannot be met in float32 (see 9.2).

---

## 6. Per-sample schedule (as implemented)

1. Exciters and injections read smoothed controls; known external efforts are folded into
   each bank's free pass.
2. Every awake bank runs its free pass: $\delta v$, `flow_now`, `flow_free` for all ports.
   Sleeping banks report zeros.
3. Each cluster: strings compute $R_{0,s}$ and $\tilde f$; segments solve
   $\Delta^0 = \mathcal M[\ldots]$ with $e_S = 0$; solver-port free flows $\varphi$; linear
   junctions $\lambda_0$; contacts $a$, active set, Newton; then $\lambda$, $e_S$, final
   $\Delta$, $\delta_s$, $\bar R_s$, and every bank's port efforts.
4. Banks apply efforts; strings advance $(u_b, v_b)$; junctions advance $x$ and $d$;
   taps and telemetry are written.

No unit delay appears anywhere inside a cluster.

---

## 7. Energy audits

Every bank, string boundary, junction and contact reports stored energy; every bank,
damper and contact reports dissipation for the step; external efforts report input work
$W = T\sum e_\text{ext}\bar f$. Per step:

$$
\epsilon_k = \frac{\left|\,(H^{k+1} - H^k) - (W_k - D_k)\,\right|}
{\max\left(H^k, H^{k+1}, |W_k| + D_k, H_\text{floor}\right)} .
$$

T3 requires $\epsilon_k < 10^{-9}$ in double builds; T2 requires
$|H^k - H^0|/H^0 < 10^{-7}$ over 10 s for a lossless network after the input stops.

**External work at string ports (amended after the M2 review).** An interior port's flow
includes the constraint mode, $\bar f_i = \bar f_{\text{bank},i} + \psi_i \bar v_b$, so a
string's external work is
$T\sum_i e_{\text{ext},i}\bar f_{\text{bank},i} + T\sum_i e_{\text{ext},i}\psi_i\bar v_b$. The
string's bank reports the first sum; the cluster adds the second
(`Cluster::apply_phase`). It pairs with the $-\psi_i e_{\text{ext},i}$ term of $R_0$ (3.3).

**Normalization (amended during M1).** The denominator also includes the gross port work
of this step and the previous one, $G_k = T\sum_p |e_p|\max(|f_p|, |f_{\text{free},p}|, |f^+_p|)$
over every bank port. Rounding in a junction solve is proportional to the efforts and
flows it handles, not to the stored energy, and the two can differ by fifteen orders of
magnitude: the fuzz found a 100 N impulse on a rigidly grounded port, where the stored
energy was $10^{-39}$ J and the (cancelling) external and constraint work $10^{-24}$ J.
The previous step enters because a rigid junction projects away that step's rounding
residual.

**T4 energy bound (amended after the M2 review).** At every step $k$,

$$
H^k - H^0 - W_{0..k} - \sum_{j \le k,\ \text{impulse}} \min\bigl(|r_j|,\ c\,S_j\bigr)
\le \tau\,\bigl(H^0 + \max(W_{0..k}, 0)\bigr) + 100\,\varepsilon\sum_{j \le k} G_j ,
$$

with $\tau = 10^{-2}$, $\varepsilon$ = FLT_EPSILON and $c = 100\,\varepsilon$ on the float audio path,
and $\tau = 10^{-9}$, $\varepsilon$ = DBL_EPSILON and $c = \tau$ in double. Rounding grows with the
gross work, so it is bounded in units of $\varepsilon\sum G$; an energy source grows with the
stored energy and meets the first term. The M1 form divided the excess by
$H^0 + W + \sum G$ (float tolerance $10^{-3}$). $\sum G$ grows with the stored energy too, so
that ratio levels off at the growth rate over the gross power per stored joule: a growing
pole pair reached $102\,(H^0 + W)$ in 1 s while it stayed at $8\cdot10^{-4}$.

$r_j = (H^{j+1} - H^j) - (W_j - D_j)$ is the audit's residual on the steps that carry an
impulse (about ten per scene), and $S_j$ that step's scale (the denominator of
$\epsilon_j$ above, with the gross work). Up to $c\,S_j$ it is the input work's own rounding,
which is not counted as excess; a larger residual is an error and stays in the excess. In
double $c = \tau$, which the per-step balance check enforces on its own. Float has no
per-step check, and with $c = \tau = 10^{-2}$ it forgave real errors of about 1% of $S_j$ on
every impulse step: external work booked at 98% of the truth passed the default float run
with no violation (worst 0.23 of the bound). With $c = 100$ FLT_EPSILON (amended after the
second M2 review) that mutant fails 735 of 995 scenes, worst 2.6 times the bound, and the
clean run's worst stays $2.25\cdot10^{-3}$. An impulse on a port held by nearly redundant
rigid rows does rounding-level work, amplified by the rows' conditioning (up to about
$1000\,\varepsilon G$ in about 11 000 double scenes), which no fixed multiple of
$\varepsilon\sum G$ bounds. Without that term one resting scene in about 10 000 failed the
double bound at its first step (11.6 times the bound), as did seed 0xd0b1e2ff of the M1
generator (2.35 times).

The review's growth cases (`t4_hole*.cpp`: negative dampers and growing poles, run with
this bound) score 24 to 570 times the bound in float for the negative dampers and 1.04 to
600 for the growing poles: every growth of 2% of the input or more fails, and a 1% growth
passes, as $\tau = 10^{-2}$ allows (scored before the float cap above, which can only raise
the scores). In double they score $10^4$ to $10^8$. The same scenes without the defect score
at most $6.3\cdot10^{-4}$ (float) and $2.8\cdot10^{-5}$ (double), and the fuzz scenes at most
$2.3\cdot10^{-2}$ (float) and $1.2\cdot10^{-2}$ (double) of the bound in 10 000 scenes each
(unchanged with the float cap). On the fuzz generator itself, every spring-damper given
$c \to c - 10^{-4}kT$ (an energy source booked consistently, so the per-step balance stays
exact) fails the float bound in 18 of the default 995 scenes; the M1 form flagged none.
Every run also requires each step's booked dissipation $D_k \ge -10^{-12}$ of the step
scale: every term is non-negative by construction, and energy booked as negative
dissipation balances exactly. The double run also checks every contact's actual
dissipation $F\Delta d - \Delta V \ge -10^{-9}$ of the step scale on every step, converged or
not, and the per-step balance on the steps whose contact solve converged. The default
`ctest` runs 1000 float and 100 double scenes; fuzz-full runs 10 000 of each.

Release builds keep a cheap per-bank energy estimate, updated at control rate, for sleep
and the safety monitor.

---

## 8. Sleep and wake (amended after the M2 review)

The first draft of this section had a dimensionally wrong threshold, let a sleeping bank
ignore efforts below it, and applied to every bank, Craig-Bampton strings included. The
review showed that each of these breaks the exact audit (errors of $10^{-7}$ to
$8\cdot10^{-2}$ against T3's $10^{-9}$, all latent: no M2 assembly enables sleep). The rules
below replace it. They are implemented in `ModalBank` and `Cluster::prepare()`.

**Going to sleep.**

- A bank with sleep enabled is *quiet* at a control tick (every 32 samples) when its energy
  is below the sleep energy $E_\text{sleep}$ and, at every step since the previous tick, the
  net effort $e_{\text{ext},p} + e_p$ on each port stayed at or below that port's quiet
  threshold $e_{\text{wake},p}$ (code: `quiet_effort`).
- It zeroes its state and sleeps at the quiet tick that follows
  $\lceil t_\text{hold} f_s / 32\rceil$ consecutive quiet ticks, so its energy has been
  observed below the threshold over at least $t_\text{hold}$ (default 50 ms, DESIGN.md),
  counted at the bank's own sample rate. It sleeps within one control period of the end of
  the hold when $t_\text{hold} f_s$ is a multiple of 32 (48 and 96 kHz), within two
  otherwise. The first draft slept one period early (49.3 to 50.0 ms of quiet). `init`
  resets every sleep setting. A failed `init` leaves the bank uninitialized (no ports):
  `set_sleep` then returns `not_ready`, and `Cluster::add_bank` refuses the bank.
- `set_sleep` accepts holds from 0 to one hour (`kMaxHoldS`) and refuses a longer one,
  changing nothing. The tick count is computed in double and capped at $2^{31}-2$
  (`kMaxHoldTicks`) before it becomes an `int`, so the quiet-tick counter cannot overflow
  either. Below 19 MHz an hour stays under the cap, so every accepted hold is counted
  exactly at audio rates; the default 50 ms reaches the cap only above
  $1.37\cdot10^{12}$ Hz. The conversion used to be unchecked, which is undefined behaviour
  past `INT_MAX`: on x86-64 a hold of $10^9$ s became `INT_MIN`, and the bank slept at its
  first quiet tick.
- The discarded energy, the bank's whole energy at that tick, is reported as dissipation.
  For the banks the M2 rule below admits, that is everything sleep removes from the
  cluster, so the audit stays exact: the T3 sleep test balances every step to
  $6\cdot10^{-16}$, sleep and wake transitions included.

**Default quiet threshold (corrected).** The effort that puts at most $E_\text{sleep}$ into
port $p$'s driving point in one step from rest:

$$
e_{\text{wake},p} = \sqrt{\frac{2E_\text{sleep}}{T\,Y_{0,pp}}} .
$$

One step of effort $e$ at port $p$ from rest stores
$\tfrac12 T e^2 \sum_n w_{pn}^2 y_{0,n}(1 - T\Sigma_n/\Delta_n) \le \tfrac12 T Y_{0,pp} e^2$.
The first draft's $\sqrt{2E_\text{sleep}/Y_{0,pp}}$ is not an effort (its unit is
kg m s$^{-1.5}$) and was $\sqrt{f_s}$ times too small (219 at 48 kHz). Each port has its own
threshold. A Craig-Bampton $\beta$ port, whose effort is an acceleration, gets one in
m/s$^2$, about 2400 times the hammer port's for the C4 string; a single scalar cannot serve
both. A caller can override a port's threshold.

**Waking (changed).** A sleeping bank wakes on any nonzero effort: a known external effort
in its free pass, or a solved effort in its apply. It integrates that effort from the zero
state, bit for bit as an awake bank at rest would. No effort is ever dropped, so the audit
stays exact. Until it wakes it keeps its place in its cluster with zero `flow_now` and
`flow_free` and an unchanged $Y_0$, which is exactly right for a bank at rest; plans never
change on sleep. The first draft ignored efforts below the wake threshold while the cluster
still solved with the bank's $Y_0$, so each ignored effort created or destroyed unaudited
energy, and a bank woken in apply skipped a pending external effort that the audit still
counted (2.5e-3 relative error).

A consequence: a bank coupled through a spring or damper to a moving neighbour sleeps one
step at a time, because the junction force is never exactly zero (the T3 sleep test's
spring-coupled resonator cycles 30 times in 1.6 s). In M2, sleep pays off for banks behind
open contacts (a struck resonator, a resting hammer) and banks without couplings.

**Which banks may sleep in M2.** In a cluster, a bank may sleep only if it is not a
Craig-Bampton string's bank, hosts no string, and has no rigid-junction port. Otherwise
another part of the cluster stores a term that depends on the bank's state, and zeroing the
bank changes that term with no audit record:

- A string's bank: the boundary coupling $v_b\sum_n M_{qb,n}v_n$ of $H_s$ is lost with the
  modes; it is indefinite, so sleep could even create energy. While the modes sleep the
  cluster still eliminates the string with $Z_s$ built on the residual mass, which assumes
  the modes respond to the $\beta$ effort (review: 7.7e-2 relative error at the sleep step,
  6.4e-4 per step while asleep).
- A host: its strings keep $v_b = w f_h$, $u_b$ and the coupling term, and the next step
  snaps $v_b$ to zero (1.2e-3 per step).
- A bank on a rigid junction: the junction assumes $C f = 0$ at the start of each step.
  Zeroing one side violates it, and the next step's projection dissipates the mismatch (an
  inelastic join, section 4) as constraint work, which the balance treats as rounding.

Spring-dampers and contacts keep their own state (extension, compression) and see the
sleeping bank's zero flow consistently. `Cluster::prepare()` enforces the rule: it returns
`Status::invalid_argument` if a bank outside the rule has sleep enabled, and it locks sleep
on every bank outside the rule. A locked bank never sleeps, and its `set_sleep` returns
`invalid_argument`.

**Deferred: the output-contribution bound.** DESIGN.md asks for a bound on the output
contribution, $\hat a = g_\text{out}\sum_n |w_{\text{out},n}|\sqrt{v_n^2 + \Omega_n^2 q_n^2}$,
below the equivalent of $-110$ dBFS. Banks have no output tap yet (the M2 output is the
board velocity, read by the assembly), so only the energy test is implemented, with
$E_\text{sleep}$ set by the assembly from its output gain (9.13). The bound comes with the
mic matrix.

**Open question for M3: sleep for Craig-Bampton strings.** The M3 budget relies on string
sleep (PROGRESS.md, open question 2). Proposal, for your decision:

1. While a string's modes sleep, the cluster eliminates it with sleeping constants:
   $Z_\text{sleep} = M_{bb}/T + K_{bb}T/4$ (the boundary carries the full $M_{bb}$, since the
   modes no longer respond) and $G_i = -\psi_i$, and drops the $P$ terms from $R_0$ (they
   are zero while the modes sleep).
2. The host blocks $Z_H$, $\mathcal M$ and $\mathcal M Y_H$ are rebuilt at control rate when a
   string's sleep state changes, so strings sleep and wake only at control ticks. The cost
   is that of a tension change, one $H\times H$ inverse per tick.
3. A string's discard is its energy change at sleep, $E_\text{bank} + v_b\sum_n M_{qb,n}v_n$
   (the boundary keeps $\tfrac12 M_{bb}v_b^2 + \tfrac12 K_{bb}u_b^2$). That can be negative,
   so a string may fall asleep only while the discard is non-negative.
4. A host never sleeps while an attached string is awake: a host sleeps with its strings,
   as a group.
5. A look-ahead wake for contacts that are about to close: a sleeping string with a contact
   wakes one control period before the contact can close, so a struck string has its awake
   constants by the time the hammer arrives.

Please confirm this direction, or say whether string sleep should wait for the
contiguous-mode layout of PROGRESS.md open question 2.

---

## 9. Questions and disagreements with DESIGN.md

Each needs a yes, a no, or an edit to DESIGN.md. None is silently applied beyond what is
marked as an interpretation.

1. **Mean flow versus end-of-step flow (contract).** The exact discrete power balance pairs
   efforts with step-mean flows. I keep DESIGN.md's end-of-step contract and write each
   junction law so its energy uses $\bar f$. Rigid junctions constrain $f^+_\text{rel} = 0$
   (section 4), exact up to rounding when the constraint held at the start of the step.
   Please confirm.
2. **Solver precision.** A Newton tolerance of $10^{-9}$ relative needs double. Proposal:
   junction and contact math in double in every build, banks in float32. Cost is
   negligible on desktop. The Cortex-M7 in a Daisy Seed (STM32H750, FPv5-D16) has a
   hardware double unit, but a Cortex-M4 target would not.
3. **Hunt-Crossley damping and adhesion.** Proposal: discrete damping
   $F_\text{el}\cdot(c/k)\Delta d/T$ and a clamp $F \ge 0$ (no attractive force at the end
   of restitution). Dissipation stays non-negative in both branches.
4. **Hammer force split.** Implemented as a direction with $\tan\theta = 0.05/0.95$, which
   puts 99.86% of the force on the vertical polarization and 5.26% on the horizontal one
   ($\cos\theta$, $\sin\theta$). Confirm, or say if literal 0.95/0.05 fractions are wanted
   (they break the contact geometry).
5. **Horizontal bridge admittance.** Implemented as weight $\sqrt{0.1}$ on the vertical
   segment degree of freedom (section 5.2). The alternative, a separate horizontal bridge
   degree of freedom, doubles the segment system to 32 x 32 at M3. Which one?
6. **Board loading above the modal range (affects M3).** DESIGN.md drives the high-band
   FDN with the segment forces but does not say whether the FDN loads the bridge. If it
   does not, treble strings (whose partials sit above about 1.5 kHz) lose almost no energy
   to the board and ring too long. Proposal: a passive per-segment resistance at the
   infinite-plate impedance $8\sqrt{D\rho h}$ (about 400 kg/s for 9 mm spruce), whose
   absorbed power drives the FDN.
7. **The M2 lumped board.** One overdamped mode: 20 g local mass, 500 kg/s resistance,
   200 kN/m stiffness. This puts the bridge admittance near $2\cdot10^{-3}$ s/kg over
   100 Hz to 3 kHz, which gives C4 a vertical $T_{60}$ near 3 s. These are placeholders
   until the M3 board.
8. **Damped frequency.** Pole matching targets $\omega_d$, and the stiff-string formula is
   taken as $\omega_d$. The difference from the undamped value, $\sigma^2/(2\omega)$, is
   below $10^{-6}$ cent for every string mode.
9. **Felt stiffness units.** $k$ is in N/m$^\alpha$, so interpolating $k$ between keys with
   different exponents mixes units. Proposal: per-key tables give $\alpha$ and the force at
   1 mm compression, $F_1$; then $k = F_1/(10^{-3})^\alpha$. M2 values are literature-scale
   placeholders, refined at M10.
10. **Mapped energy.** Audits use $m\Omega^2$ (section 2.3). Fine for T2/T3. Physical-energy
    readouts (such as tension modulation's $E(t)$ at M7) should use the same quantity so
    the modulation stays consistent with the discrete energy.
11. **T4 runtime.** 10k scenes of 1 s is several CPU-minutes. Proposal: 1k scenes in the
    default `ctest`, the full 10k in a labeled job (`ctest -L fuzz`) run by CI and
    recorded in PROGRESS.md.
12. **Where each test lives.** T1 to T5 are Catch2 tests on the core. T6 to T8 are pytest
    tests through `pmcore` and `tools/analysis`, because they need the feature extractors.
    T3 also has a pytest check on the M2 assembly.
13. **Sleep threshold for banks without an output tap.** Strings radiate only through the
    board, so "-110 dBFS equivalent" is defined through an energy threshold the assembly
    derives from its output gain. Please confirm.
14. **Scene JSON in C++.** The plan compiler is M4. Until then scenes are parsed in Python
    (`tools/render`) and mapped onto C++ spec structs through the bindings; the core has
    no JSON parser yet.
15. **Tooling choices that DESIGN.md implies but does not name** (asking before
    keeping them): numpy, scipy (both already pulled in by pyloudnorm and scikit-fem),
    matplotlib (spectrogram PNGs), jsonschema (scene validation); the PyPI wheels of
    cmake, ninja and clang-format as pinned dev tools. RealtimeSanitizer needs upstream
    clang 20 or newer: local runs use Homebrew LLVM, CI uses apt.llvm.org clang.
16. **Conventions that differ from the rest of the code directory.** DESIGN.md says
    Python 3.12 and GitHub Actions; the parent `code/CLAUDE.md` says Python 3.14 and GitLab
    with semantic-release. I followed DESIGN.md. Which should win for this repo?
17. **Hammer width.** A point contact excites every mode up to the cap. A real hammer is
    1-2 cm wide, which low-passes the excitation. A width-averaged port weight is an easy
    addition (one parameter). Not in M2 unless requested.
18. **Newton fallback (found by the T4 fuzz).** DESIGN.md says "on non-convergence keep the
    last iterate". The last iterate can create energy; one fuzz scene blew up that way.
    Proposal: return the passive end of the bracket (section 5.4), which keeps a single
    contact passive whether or not Newton converged. With two or more contacts a failed joint
    solve takes the freeze force (5.4, question 20), so passivity holds for any number of
    contacts, converged or not. Non-convergences are counted; T3 requires zero.
19. **T4 and Newton counts.** The random contacts span regimes far stiffer and faster than
    any instrument; a few of their contact steps still miss $10^{-9}$ (3 of 19.1 M active
    contact steps in the default 1000 float scenes on arm64, 48 before the second M2
    review's changes; 1 of 1.2 M in the 100 double scenes; in fuzz-full 71 of 183 M float
    and 92 of 185 M double, against 1 660 double before). T4 therefore reports Newton
    non-convergences instead of failing on them (its pass conditions in DESIGN.md are
    finiteness and the energy bound). The double run checks every contact's actual work
    $F\Delta d - \Delta V$ on every step, unconverged ones included. With about one unconverged
    step per 100 double scenes that check alone would not catch a fallback that creates
    energy (the second review kept the last iterate and T4 still passed), so the fallbacks
    are tested on scenes that fail on purpose (5.4: scalar fallbacks on a stiff wall,
    freezes on two walls and a stiff chain). T3, on the hammer, requires zero.
20. **Joint solve of several contacts (found in the M2 review, amended after the second).**
    DESIGN.md asks for "Newton on the reduced system"; M1 implemented block Gauss-Seidel,
    which the review showed can stop with forces that create energy. Section 5.4 solves the
    live contacts jointly. The second review showed that the joint solve's last fallback, one
    Gauss-Seidel sweep, was not passive either and grew without bound on stiff light bodies
    (two walls on 16 mg: $1.4\cdot10^{9}$ J from 0.12 J in 1 322 steps). A failed joint solve
    now takes the freeze force (5.4): the solution of a small linear complementarity problem,
    by principal pivoting (125-250 ns for 3-4 contacts), which holds every closed contact and
    stops every open one at $x = 0$, so every contact is passive, converged or not. The step
    is still counted. Proposal: keep the freeze as the multi-contact fallback, counted, with
    zero required in T3. Confirm, or name another fallback.
21. **Scalar-solve changes beyond the review's fixes.** The review asked for the root-side
    test at $x = 0$, the elastic-dominance condition for $\log x$, residual-checked
    convergence, and a bisection from the clamped region. Three further changes, measured
    on 120 000 random problems drawn like those of `test_contact.cpp` (non-convergence in
    6 iterations): the log-log-slope condition for $\log x$ (stiff near release 36% -> 9%);
    the Newton step from the clamp boundary instead of a plain bisection (damped felt near
    release 7.5% -> 1.2%, every near-root warm start converging); the secant start from the
    classified bracket (cold starts on stiff near-release problems 2353 -> 0 failures of
    about 6000). None of them produced a false convergence. After the second review four
    more: an F step where $(1 + \kappa)\,10^{-9} > 1$ converges only when one more evaluation
    confirms it (a false convergence $6\cdot10^{-5}$ from the root, at $\kappa = 2\cdot10^{14}$); the
    no-work force is clamped into the bracket (it fell outside below $10^{-150}$ m); at onset
    the warm start is cold; a cluster with one contact retries a missed solve once (unison-1
    restrikes: 101 failing runs of 3 696 at 22.05 kHz before, none now at 22.05, 44.1, 48 or
    96 kHz). None changes a converged result of the 120 000 random problems. Please confirm.
22. **T4 generator and bound.** Banks draw 1-16 ports (the generic kernels for more than 4
    ports, the 16-segment board's path, had no check) and scenes up to 3 contacts (the joint
    solve with three). The default `ctest` T4 takes 42 s instead of 26 s in release on the
    development machine (the 16-port banks cost most of it; 3 contacts add 5-10%), and
    fuzz-full, which now runs 10 000 double scenes as well, about 13 minutes. The double count
    is `PM_FUZZ_DOUBLE_SCENES`, or all scenes from 10 000 up. The review's bound with
    $100\,$DBL_EPSILON alone failed one double scene in about 10 000 on rounding (section 7).
    Instead of raising that constant (to about $10^4$, which would still not bound a worse
    conditioned scene), each impulse step's audit residual, up to $\tau$ times the step's
    scale in double and $100$ FLT_EPSILON times it in float, is subtracted from the excess
    (float used $\tau$ too until the second review: that forgave errors of 1% of the step's
    scale, and external work booked at 98% of the truth passed). Please confirm.
23. **Joint evaluation budget, and recurring failures under the freeze (second M2
    review).** The joint Newton gets 16 evaluations (8 before; DESIGN.md says "at most 6
    iterations", for one contact). With the freeze as the fallback a Newton cut off one
    evaluation short of convergence costs more than a counted failure: the freeze replaced a
    nearly exact force split with a very different one, 4 799 times a second on three walls
    on a 10 mg port, and in 3 000 random multi-contact scenes 8 evaluations failed 122 075
    steps against 7 384 with 16. Only failing steps pay for the budget (about 4-6 µs on
    stiff 4-contact chains). The freeze is lossless, so where the F-space joint Newton
    cannot converge at all (chains of 1 mg bodies pushed by 20 N, $\omega_c T$ of 10-17; a
    1 µg body on 20 kN walls, $\omega_c T$ near 1000) the failing step recurs, often every other
    step on a period-2 orbit of the trapezoidal rule, as long as the push lasts; the old,
    non-passive sweep dissipated and drifted out (72 stiff chains: 3 316 failed steps before,
    159 088 now; the 1 µg scene: 3 before, 47 999 of 48 000 now; every one passive). No
    instrument in DESIGN.md is near this regime: the M2 hammer is 8 g, T4's bodies are 0.1 g
    or heavier (3 failures in 19.1 M contact steps), and the 14 784 unison-2 and -3 restrike
    runs of the second review's stress (22.05 and 48 kHz) fail none. A $\log x$ joint Newton,
    or a semismooth one on the complementarity form, would converge there; neither is in
    this change. Are 16 evaluations acceptable, and recurring, passive failures in that
    regime until an instrument needs it?
