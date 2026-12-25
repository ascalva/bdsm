# ADR-0001: Numerical core

- Status: accepted on 2026-12-01 (merged to `main` in PR #1) and amended by ADR-0005: 2.2,
  2.3, section 10's decision on heavily damped modes, and sentences of 3.2, 3.3 and
  question 10; and on 2026-12-08 by your A6 review (section 1's sub-stepped components: the
  sentence that bounds the passes, in place, and the note after them, which marks it); and on
  2026-12-23 by ADR-0006 (section 1: a loud string's flows are not affine). M1 and
  M2 were implemented against it, with the amendments marked "amended during M1", "amended
  during/after the M2 review", "amended after the third review" and "amended after its
  verification": 2.1, 2.3, 3.3, 3.4, 5.4, 7, 8 and questions 15 and 18-23. Section 10 records
  the decisions on its open questions.
- Amended on 2026-12-23 by ADR-0013 to ADR-0017: dated notes in sections 1, 3.3, 3.4, 5.4, 6
  and 7. What they describe is not built yet.
- Date: 2026-11-29; 3.4 amended 2026-12-23 by ADR-0012 (a string on several ports)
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

**Amended by ADR-0006 (2026-12-23).** From M4 on, a loud string pulls back harder the further it
is stretched, so its end-of-step flows are not an affine function of the efforts. $Y_0$ stays
the constant matrix of the string without that force; what the force adds enters the solve as a
known term, and the string is asked again until the energy left out is below the step's
tolerance (ADR-0006 2.6 and 2.9).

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

**Sub-stepped components (ADR-0002).** A component may advance its state in $K \ge 2$
equal sub-steps $\tau = T/K$ per host step. Its modes are designed by 2.2 at $Kf_s$; its
mode set is the host rate's.

Toward the host, each host step still ends with one effort per host port, paired with the
host's step-mean flow (question 9.1). Each string boundary of the component, on host port
$h$ with weight $w$, presents the hybrid relation $\bar R = Z^{(K)}\delta + R_0^{(K)}$ with
$\delta = w\Delta_h$, and the host eliminates it as a Craig-Bampton string (3.4), with
$v_b = wf_h$ and $u_b = wx_h$ at every host node. While none of the component's contacts is
live or can close within the step, the relation is affine and the host solves the step
once; otherwise the component is not affine in $\hat v$, and the host solves the step once
per pass (below), each time with that pass's contact forces frozen in $R_0^{(K)}$.

Inside the step the component sees the current host step's mean flow
$\hat v = v_b + \delta/2$, held over all $K$ sub-steps; there is no unit delay. At each
host node its fixed-interface modes take the impulse
$v_n \leftarrow v_n - c_n(\hat v - \hat v_\text{prev})$, $c_n = M_{qb,n}/m_n$, which keeps
$v_n + c_n\hat v$ continuous. Inside the step they receive no $\beta$ effort, and its
interior port flows are $f_i = \sum_n w_{in}v_n + \psi_i\hat v$. Its boundary obeys
$\bar R = S\delta/T + K_{bb}(u_b + \tfrac T2v_b + \tfrac T4\delta) - \langle F_B\rangle - \sum_i\kappa_i\langle e_i\rangle$
(ADR-0002 6.2). Its stored energy at host nodes is
$H_s = \sum_n\big(\tfrac12m_n(v_n + c_n\hat v)^2 + \tfrac12m_n\Omega_n^2q_n^2\big) + \tfrac12Sv_b^2 + \tfrac12K_{bb}u_b^2$,
and its power balance over the host step is exact for the committed state, which is
superposed onto the host's solved $\hat v$; a pass held at any other flow leaves the
defect $T(\bar v_b - \hat v)(\langle F_B\rangle + \sum_i\kappa_i\langle e_i\rangle)$ of
ADR-0002 6.3 and is never committed. Here
$F_B = \sum_n c_n(m_n\Omega_n^2\bar q_n + 2\Sigma_nm_n\bar v_n)$ per sub-step,
$\kappa_i = \psi_i - \sum_n c_nw_{in}$, and $\langle x\rangle$ is the host-step mean of
sub-step means.

While none of its contacts is live or can close within the step, $Z^{(K)}$ and $R_0^{(K)}$
are those of ADR-0002 6.4. Otherwise the step is solved by passes: (1) starting from the
predicted $\hat v^\circ$ (ADR-0002 6.5), solve the contacts of every sub-step by 5.4 at step
$\tau$ with the component's own admittances, the host held at $\hat v$; (2) solve the host
step with those contact forces frozen, re-solving its host-rate contacts; (3) superpose the
component's state onto the host's $\hat v$. The step is accepted when every contact meets
5.4's joint tolerance at the superposed motion in every sub-step; otherwise the next pass
starts from that $\hat v$, up to $P_\text{max} = 4$ host solves (passes), plus at most one per
sub-stepped key first found closable at the $P_\text{max}$-th solve or a later one. A step
that still misses, or whose inner solve fell back, counts as a Newton failure; it is
committed with the superposed motion once $\hat v$ has converged to $10^{-12}$ relative or
after $P_\text{max}$ passes, and its contacts' actual work is checked and reported as in 5.4.

At $K = 1$ this is the contract above, to $10^{-12}$ relative (measured $1.2\cdot10^{-13}$).

**Amended (2026-12-08, your A6 review: decisions 3 and 5).** In double a pass is accepted
while another can follow only when every contact meets $10^{-12}$ of its force (plus 5.4's
rounding term), and the last pass by 5.4's joint tolerance, whose miss is the Newton failure
above (ADR-0002 6.5 item 5; the optional float build judges every pass by 5.4's tolerance).
Decision 5 amends in place the sentence above that bounds the passes, which read "up to
$P_\text{max} = 4$ passes" (ADR-0002 6.10 quotes it as amended): a contact first found able
to close at the last solve still runs, and the host is solved once more for all keys so
found; a key first found closable at that extra solve adds one more.

**Amended 2026-12-23 by ADR-0016 (built in M3).** At a port of a sub-stepped component the
constraint mode's lever may differ from small step to small step; its mean over the host
step stays $\psi_i$. A soft contact that lies far enough from the boundary its component
hangs on is solved once, before the host, with its own component and the junctions that sit
on it. The passes above stay for contacts near a boundary. And by ADR-0014 and ADR-0015
$Y_0$ is constant while a plan runs wherever bodies are coupled; at a string's own ports it
follows the pitch at control ticks, and in small systems that are solved anew in every
sample it may change with each of them.

**Amended 2026-12-23 by ADR-0017 (not built yet).** A body made of linear modes may also answer
for a whole block of $B$ samples. It then gives its free flows for each of the next $B$ samples,
and its *lag tables*: what a unit push at one port does at another $r$ samples later. Both forms
give the same step, up to the order of its sums.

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

**Amended by ADR-0005.** The mass and the weights do not enter the poles: $c_q = p/T$,
$\delta = s - p$ and $c_v$ depend on $s$ and $p$ only; the mass enters only
$y_0 = T(4 - 2s + p)/(4m)$ and the energy's coefficients, and the weights only the port
quantities (2.4). So a mode's level is chosen after its poles, by its role's exactness anchor:
plain (the modal mass and plain weights, this section's design), resonance (the modal mass;
port weights multiplied by $\sqrt{1 + (T\Omega/2)^2}$, which is $1/\cos x$ in the lossless
limit, $x = \omega T/2$ with $\omega^2 = \omega_d^2 + \sigma^2$; weights read through an
acceleration multiplied by $x_d/\sin x_d$, $x_d = \omega_dT/2$, ADR-0004's
$x_n = \pi f_n/f_s$) or static (the mass $m' = m\omega^2/\Omega^2$). Each makes the mode
exact at one frequency only: far above resonance relative to a trapezoidal mass, the ratio
tending to $u/\tan u$ there ($u = \omega_\text{drive}T/2$; plain); at its peak in the lossless
limit, the peak ratio being $\sigma T/\tanh\sigma T$ with loss (resonance); or at DC, for any
damping (static). One mode cannot carry two: with $m'$ its conductance at resonance is
$(\sin x/x)^2$ of the continuous one, and with compensated weights its static compliance is
$(x/\sin x)^2$ of it. ADR-0005 assigns the anchors by the mode's role and adds the ports'
static correction.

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

**Amended by ADR-0005.** With the static anchor the mass is $m' = k/\Omega^2$,
$k = m(\omega_d^2 + \sigma^2)$, computed from the same $s$ and $p$ as
$m' = kT^2(4 - 2s + p)/(4p)$. Then $m'\Omega^2 = k$, the discrete static compliance
$y_0/c_q$ is $1/k$, and the conserved quantity is $\tfrac12(m'v^2 + kq^2)$: the physical energy
under a static load and when ringing at the mode's resonance. The audits use it as stored, and
the balance above holds term by term with $m'$ in place of $m$. A port spring that carries the
kept modes' static correction (ADR-0005; ADR-0004's residual compliance) stores
$\tfrac12e_s^\mathsf TCe_s$ and balances exactly for any symmetric $C$, positive semidefinite or
not, so its passivity is checked at plan time, not by the audit.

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

**Amended by ADR-0005**, which is that ADR. Its static anchor is this mass correction, given to
the modes a table names static: modes driven far below resonance through an internal
coupling. The M2 lumped board keeps this section's design, as accepted on 2026-12-01 (section
10). Heavily damped physical elements built from M6 on, those with two real poles (a fast real
pole as above), take the bilinear design instead (ADR-0002 5.4's, for synthetic elements;
ADR-0005 Q6): mass, damping and stiffness exact, each real pole's decay rate
$\mathrm{atanh}(x)/x$ of the physical ($x = |s|T/2$; within 1% up to $x = 0.17$, so T1 covers
the slow pole), the fast pole frequency-warped; for the 2 g element above, 1.000 of the
physical mobility to 3 kHz and 0.999 at 10 kHz at 48 kHz, its fast pole at $z = -0.82$. An
element with an underdamped resonance, however damped, keeps pole matching with its role's
anchor. Every table is tested by mobility at its anchors.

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

$H_s$ uses $k_n = m_n\Omega_n^2$ (mapped), consistent with the bank (a static-anchored mode:
$m'_n$ and the physical $k_n$; ADR-0005).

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
$m_n > 0$, $K_{bb} \ge 0$ and $Z_s > 0$. An anchor that lightens a mode (static) or raises
its coupling weight (resonance: ADR-0004 Q9's $x_n/\sin x_n$, $x_n = \pi f_n/f_s$) lowers
$S$; prepare() judges the stored values, so it judges every anchor (ADR-0005). The analytic
string constants always pass: across the piano table, $S/M_{bb} \ge 6\cdot10^{-3}$.

For the string, $S$ equals $(2\mu L/\pi^2)\sum_{n > N} n^{-2} \approx 2\mu L/(\pi^2 N)$: the
mass the truncated modes leave at the boundary. It tends to zero as $N \to \infty$, which
is why a string end has no lumped mass. $Z_s$ is of the order of the characteristic
impedance $\sqrt{T_s\mu}$, as a discrete string end must be. All of $Z_s$, $G_i$, $Y_{ij}$
are control-rate constants (they move with tension).

**Amended 2026-12-23 by ADR-0013 (not built yet).** While a string is retuned live, $Z_s$
stands still: the modes keep their masses and their weights at the bridge, and $M_{bb}$
gives way by as much as the new pitch asks. The bound $S > 10^{-6}M_{bb}$ then holds at
every tick, and it ends the range of a plan. $Y_{ij}$ and $G_i$ at the string's own ports
follow the pitch at ticks.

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

**Amended 2026-12-23 (ADR-0012).** On the live board a string hangs on up to four ports and on its
key's local modes: $v_{b,s} = \sum_j W_{sj} f_j + (L\ell)_s$, and port $j$ receives
$-\sum_s W_{sj}\bar R_s$ (ADR-0012 A.1). The invariant and the solve keep their form with $W$ in place
of $w$.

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

**Amended 2026-12-23 by ADR-0013, ADR-0014 and ADR-0016 (the last built in M3).** $\mathcal M$
belongs to the plan. Neither tensions nor dampers change it while the plan runs.

**Energy across the attachment.** The host gains $-T w_s \bar R_s \bar f_h$ and the
string gains $T\bar R_s \bar v_b = T \bar R_s w_s \bar f_h$: they cancel exactly, so the
attachment is lossless by construction. **Amended 2026-12-23 (ADR-0012):** with several ports they
cancel to rounding.

**Amended 2026-12-23 by ADR-0017 (not built yet).** On the simplified board the segments are
still solved in every sample. What a string brings into the solve then has two parts: the sum
that its modes give if its end moves on evenly from the block's start, worked out 16 samples
ahead, and a short sum over the changes of the segment's speed since then. The string takes in
the block's 16 changes at the block's end. Each row's speed is carried through the block from its
forces, with its rounding kept beside it, and taken anew from the board's modes at the next
block's start, so no drift builds up (ADR-0017, A.4).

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

**Amended 2026-12-23 by ADR-0017 (not built yet).** The compression of a resting hammer's
contact is no longer integrated in every sample. It is read from the string's place when its
key is solved sample by sample again.

**Amended 2026-12-23 by ADR-0016 and ADR-0015 (not built yet).** A soft contact that lies
far enough from its component's boundary no longer enters this system: it is solved first,
with its own component alone, by the same Newton and to the same tolerance (ADR-0016). More
than some thirty contacts on one body, snare wires or the hi-hat's rims, are solved group by
group until the same joint residual is met (ADR-0015, section 6). What is left for the joint
solve below are contacts near a boundary, and a few on one body.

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
  the solve takes the secant start from the classified bracket (below). Moving a contact's
  compression (`Cluster::set_contact_compression`, which `StringKey::strike` uses) clears its
  force history, so a restrike during contact starts cold as well (amended after the third
  review: it had warm-started from the old contact, 164.3 N against a root of 32.6 N on
  note 82).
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
  $1 + \tfrac{T}{2}b\,F_\text{el}\,\tfrac{c}{k}/T$; a step outside the bracket bisects the bracket
  as shrunk (amended after the third review: it took the midpoint of the bracket before the
  shrink, back in the clamped region, whose evaluation then widened the bracket again).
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
  proposed change. The event is still counted; T3 requires zero. With two or more contacts a
  failed joint solve takes a fallback force whose passivity is checked (below, question 20).
- **Retry of a lone contact's missed solve (amended after the second and third M2
  reviews).** A missed solve continues from its bracket and next iterate for up to 12 more
  iterations (`solve_contact_resume`: the same iterations as one longer solve); if that
  misses too, a fresh 6-iteration solve starts from the passive bracket end
  (`Cluster::contact_update_retried`). The continuation serves a fast closure, where damping
  dominates $\Phi'$ and the iterates climb linearly from the secant start: 50-100 m/s throws
  at 11-22 kHz need 7-12 iterations in all, and a re-contact at the 100 m/s cap on
  $\lambda = 1$ s/m felt needs 13, 7 of them in the continuation (amended after its
  verification: with 6 more instead of 12, 42 of 8 448 restrikes during contact at 22.05 kHz
  failed; random hammers need up to 16 with felt exponents of 3.6-4, and up to 24, with the
  restart, with exponents of 4-7; a T3 case needs those 7). The restart serves a contact
  that releases within
  about $10^{-11}$ m of $x = 0$ at the end of the step: there the Newton steps leave the
  bracket, the iterates bisect, and the root lies within rounding of the passive end, where
  a fresh solve converges in one or two iterations. Measured on unison-1 keys (88 notes; 20
  strikes 0.3-3 ms apart with two MIDI patterns, 10 throws of 6-100 m/s 0.5-5 ms apart,
  single throws; 11.025-96 kHz; 19 536 runs per precision) and on 432 pushed-wall scenes:
  the second review's retry (6 iterations from the passive end) failed 4 027 runs; a fresh
  12-iteration retry failed none of them but needed all 12 at 11-22 kHz, and failed 14 wall
  steps; the continuation alone needed at most 6 more there but failed 252 wall steps; both
  stages fail none, and none of 3 456 more one-contact scenes (873 failed some step
  before). The same retry serves a gate solve and a lone live contact in the joint solve
  below: 30 failing runs of the unison-2 and -3 sweep before, none now. Bursts of 3-5 strikes
  all within 1 ms (gaps of 4-7 samples at 22.05 kHz; 88 notes, unison 1-3, three MIDI
  patterns and 50 m/s): 467 failing runs of 10 560 at the second review, none now. Only a
  missed step pays: at most 29 law evaluations for a lone contact (8 + 12 + 8, and the
  joint residual below).
- **A lone contact is judged by the joint residual (amended after the third review).** As
  with several contacts (below), its step converges if the final force meets the joint
  tolerance, $|F - \Phi(x(F))| \le 10^{-9}F$ plus the rounding of $x$ times $\Phi'$, even when
  the scalar solve missed. The scalar step test has no rounding term, and a fast release on
  damped felt decays toward the damping clamp, where $\Phi$ is a small difference whose
  rounding, $\Phi'$ times an ulp of $x$, exceeds $10^{-9}F$: 200 iterations converge no better
  there, and the passive end lies within the joint tolerance (a 10 g body thrown at 30 m/s
  on $\lambda = 1$ s/m felt counted 14 such steps as failures in 0.1 s; now none). With that
  and the retries, single-contact scenes still fail only in a corner far from any
  instrument: milligram bodies bouncing on nearly linear walls of meganewtons at 1 mm
  ($\kappa$ of $10^3$-$10^6$), where the warm start extrapolated at a re-onset lies 15-40 times
  above the root and the solve needs 21-24 iterations (4 of 24 000 random one-wall scenes over
  0.1 mg-1 kg and walls of 1 N-10 MN at 1 mm, 28 of 12 000 over 0.1 mg-10 g and 1 kN-10 MN;
  every one a body below 10 mg on a wall above 0.15 MN). There the opposite gap shows too: at
  $\kappa$ of $10^6$ and above the joint tolerance asks for the force to about 16 ulps, and a
  converged scalar solve, stopped once its Newton step is below $10^{-9}F$, can leave a joint
  residual above it, which `newton_failures` does not count (amended after its verification:
  up to $1.5\cdot10^4$ times the tolerance at $\kappa = 7.5\cdot10^8$, the force $5.4\cdot10^{-11}$
  from the bisection root, on a 0.22 mg body pushed with 2 MN into a linear wall, whose free
  increment of $3.7\cdot10^4$ m per step cancels against the force; 31 851 such steps in 3 000
  random one-wall scenes over 0.1 mg-1 kg and 1 N-10 MN at 1 mm, 97% of them on bodies below
  10 mg, none doing work below $-2.9\cdot10^{-14}$ of the step scale). With a second contact in
  the cluster the joint residual decides, and a step like that converges or fails as judged.
  Checking the joint residual after every converged lone
  solve would cost a law evaluation per contact step on the piano path, and the key reaches
  neither case: 15 840 throws (88 notes, felt $\lambda$ of 0.1, 0.3 and 1 s/m, 2-100 m/s,
  11.025-96 kHz, unison 1-3; 21 M steps) have no failed step and no converged one above the
  joint tolerance (the worst at 0.15 of it).
  On 120 000 random problems over the fuzz law ranges (`tests/cpp/test_contact.cpp`,
  checked against bisection) there are no false convergences, and 4.57% miss the tolerance
  in 6 iterations, mostly from cold or far warm starts (before: 745 false convergences,
  34% unconverged). The test bounds each of its four families at about twice the measured
  count (1248, 428, 3606 and 200 of 30 000; 1294 and 475 in the first two before the
  clamped region bisected the shrunk bracket, which converged 93 more problems and moved no
  converged force by more than an ulp), so losing a safeguard fails it: bisecting from the
  clamped region instead of the boundary Newton step gives 4283 in the first family.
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
     release, a clamp) get a scalar solve with the other forces held, in order, retried as
     above; its bracket, root-side test and $\log x$ variable put them in the right region,
     where an F-space joint step would crawl. (Without these scalar solves the joint Newton
     failed on 550 and 91 steps of the two wall scenes below; the gate value between 0 and
     0.1 changed nothing.)
  2. Joint safeguarded Newton on the live contacts $A$ ($F_c > 0$ or $\Phi_c > 0$, or live at
     an earlier evaluation of the step: amended after the second M2 review, when a contact
     at its activation boundary left and rejoined the set from one evaluation to the next):
     $(I + \mathrm{diag}(\Phi')\tfrac{T}{2}B_{AA})\,\delta F = -G_A$, nonsingular because $B$ is PSD
     (the matrix's eigenvalues are real and at least 1), solved by LU with partial pivoting
     (`la::lu_factor`). Armijo backtracking on $\sum_c G_c^2$ with projection onto $F \ge 0$.
     A contact clamped by its damping ($\Phi_c = 0$ where $F_\text{el} > 0$) whose force misses
     its tolerance enters the step with the law's linear extension past the clamp boundary
     $x_{cl} = d - Tk/c$, the residual $F_c - F_\text{el}\tfrac{c}{k}(x_c - x_{cl})/T$ and the slope
     $F_\text{el}\tfrac{c}{k}/T$, as the scalar solve steps from the boundary; the merit and the
     tolerance keep $G$ (amended after the third review: with $\Phi_c' = 0$ the step sent that
     force to zero and the line search crawled; at the onset of a unison-3 throw at the
     100 m/s cap on $\lambda = 1$ s/m felt the gate's solves, made one after another, leave two
     contacts clamped once all three forces act, and 8 of 76 032 throws over 88 notes,
     $\lambda$ of 0.1-1 s/m, 6-100 m/s, 11.025-96 kHz and unison 1-3 failed a step, balance up to
     $1.4\cdot10^{-4}$; none now). It does so only where that extension's root, with the other
     forces held, is a positive force: where the damping factor is positive at the contact's
     end compression without its own force, $x_c + \tfrac{T}{2}B_{cc}F_c$. Elsewhere the scalar
     root is $F_c = 0$, and $\Phi_c' = 0$ steps right to it (amended after its verification: the
     extension's step went far below zero, the projection cut it off there, and the other
     contacts moved as if it had not; at a release on felt of $\lambda = 7.4$ s/m the LU left
     $1.5\cdot10^{-16}$ N on one such contact, and the other two overshot their roots by 1%
     until the evaluations ran out, a step that passed before the extension). A rejected
     trial point halves the step length, or quarters it if its merit is above $10^3$ times
     the current one, $10^4$ after the full step (amended after its verification: at fast
     unison onsets the gate's solves, made one after another, leave the first contacts
     carrying nearly the whole load and released once all forces act; the full steps raised
     the merit $10^5$- to $3\cdot10^7$-fold, and halving accepted $t = 1/8$ three times at 4
     evaluations each, one short of convergence on a default treble key restruck at 100 m/s at
     11.025 kHz. A converging full step can overshoot $10^3$- to $10^4$-fold, and half of it is
     then mostly accepted: 93 of 124 times on two walls on a 16 mg body, which with the lower
     bar after the full step failed 4 steps of 2000). Measured with the verifiers' spec fuzz
     of T3 (default and random hammers of 2-30 g, 10-2000 N at 1 mm, felt exponents of 1.5-7,
     $\lambda$ of 0-10 s/m and $v_\text{max}$ of 50-100 m/s; single strikes, restrikes during
     contact and bursts of 3-5 strikes inside 1 ms at MIDI velocities; unison 1-3;
     11.025-96 kHz; double key with the audit; 13 classes of 820 000 runs on each of two seed
     sets; arm64 clang only): before the third review 47 564 and 47 276 runs failed, after it
     68 and 72, 48 of which had passed before, and now 0 and 3. None fails that passed before
     the third review; the 3 (unison 3, $\lambda$ of 6.0 and 9.0 s/m at 22.05 kHz and 0.81 s/m
     at 11.025 kHz) failed then as well. The scalar solve, with its safeguards, retry and passive
     fallback, when one contact is live: that step converges if the joint residual meets
     the tolerance; otherwise a missed scalar solve keeps its passive bracket end (every
     other contact then has $F = \Phi = 0$), and a scalar root the joint residual does not
     confirm fails. A Newton step that is not finite ends the Newton (amended after the
     third review: a Gauss-Seidel sweep there counted as one evaluation, so one step could
     run 16 sweeps of up to $9C$ law evaluations: 780 for 8 walls on a 0.14 mg body at 96 kHz,
     43 µs against a 10.4 µs period); the fallback's sweeps, bounded on their own, follow.
  3. Once $G$ meets the tolerance, one more Newton step from that evaluated point polishes
     $F$, as the scalar solve's last step does, so the residual left in the energy balance
     is second order (without it the wall scenes' energy drifted to 10 times T4's double
     bound).
  4. At most 16 joint evaluations (8 until the second M2 review: with the freeze below, a
     Newton cut off one evaluation short of quadratic convergence lost a nearly exact force
     split, and three walls on a 10 mg port failed 4 799 steps a second with 8 and none
     with 16). A converged step stops at its first acceptable evaluation, so only failing
     steps pay for the budget. If the evaluations run out, the fallback below replaces the
     forces, and unless its sweeps converge after all the step counts as not converged
     (once per step, for every active contact).

  **The fallback (amended after the second and third M2 reviews).** A failed joint solve
  used to end with one Gauss-Seidel sweep, which left each force passive only against the
  other forces as they stood mid-sweep: two walls on a 16 mg body at 22.05 kHz went from
  $E_0 + W = 0.12$ J to $1.4\cdot10^{9}$ J in 1 322 steps, and 11 of 72 stiff chains of
  1 mg-0.1 g bodies went non-finite. The second review's replacement, the freeze below, was
  passive in exact arithmetic but not as built, and it dissipated nothing (third review): a
  regularization raised for every row once any row was amplified, with one refinement step
  dropped whenever a force would turn negative, did $-1.1\cdot10^{-3}$, $-0.17$ and
  $-5\cdot10^{-3}$ of the step scale on failed steps of three junction-amplified fuzz scenes
  (T4 ratios $1.5\cdot10^9$, $8\cdot10^{30}$, $10^{13}$); damped stiff chains locked into a
  period-2 orbit (wall - 3 x 10 mg - wall, $\lambda = 0.3$ s/m, 20 N: 23 999 of 48 000 steps
  failed, and 1.19 mJ of 5.33 mJ stayed kinetic); and its LCP solver cycled (below). Now
  candidate forces replace the Newton's, each **checked**: the predicted work of every
  contact, $w_c = (F_c - F_\text{el}(d_c, d_c + \Delta d_c))\Delta d_c = F_c\Delta d_c -
  (V(d_c + \Delta d_c) - V(d_c))$ with $\Delta d = \Delta d_\text{free} - \tfrac{T}{2}BF$, must be at
  least $-10^{-12}$ of the step's energy scale $S$ (`passivity_margin`). $S$ is a lower bound
  of the audit's step scale (section 7): the contacts' stored energy before and after the
  step, and the gross work $T|e|\max(|f|, |f_\text{free}|)$ at the bank ports whose effort is
  the solver's alone (not host ports). So a candidate that passes is passive within
  $10^{-12}$ of the audit's scale per contact at the motion the solver predicts, computed in
  double, 1000 times inside T4's per-contact double check (amended after its verification:
  the check covers the predicted motion only, and three things escape it, all measured below:
  the prediction's rounding where junctions amplify it, float banks, and steps whose gross
  work dwarfs the stored energy). In order:
  1. Up to 8 Gauss-Seidel sweeps from the Newton's forces, each contact's scalar solve with
     the others held. Sweeps that meet the joint tolerance end the step converged (and
     polished); the first sweep that passes the check is taken. It keeps the laws' damping.
     Damped stiff chains of 1 mg bodies need up to 8 (with 4, six chain configurations
     stayed in the period-2 orbit; 16 settled no more).
  2. The freeze, the linear complementarity problem
     $$
     F \ge 0, \qquad w = (g - \Delta d_\text{free}) + \tfrac{T}{2}(B + E)\,F \ge 0, \qquad F\cdot w = 0,
     $$
     with $g_c = \max(0, -d_c)$, an open contact's gap (0 for a closed one), and $E$ a small
     diagonal regularization. A contact with $F_c > 0$ ends at $\Delta d_c = g_c$ (up to
     $\tfrac{T}{2}E_{cc}F_c$): a closed contact stops compressing, an open one stops at $x = 0$.
     A contact with $F_c = 0$ has $\Delta d_c \le g_c$: it releases or stays open. In exact
     arithmetic every contact's work is then $\ge 0$: zero for a closed contact that holds,
     $-\Delta V \ge 0$ for one that releases, $F_c g_c \ge 0$ for an open one that comes to
     touch, 0 for one that stays open. It conserves rather than dissipates: a held contact's
     compression rate reverses (trapezoidal $\Delta d = 0$).
  3. The glue, $\tfrac{T}{2}(B + E)F = \Delta d_\text{free}$: every $\Delta d$ about 0 and every
     contact's work about 0, whatever the sign of $F$ (a glued contact may pull).
  4. If none passes, the candidate whose worst contact does the least negative work.

  Every one counts as a Newton failure; `contact_fallback_sweeps()`, `contact_freezes()`,
  `contact_glues()` and `contact_unverified()` count the steps that took each.
  - $B$ can be singular (unison strings on one hammer, walls on one port). The freeze and
    the glue run on the unit-diagonal scaling $S\tfrac{T}{2}(B + E)S$,
    $S = \mathrm{diag}(\tfrac{T}{2}B_{cc})^{-1/2}$, with $E_{cc} = \epsilon_c B_{cc}$ per row:
    $\epsilon_c = \max(10^{-12}, 16\,n\,\varepsilon\,a_c)$ over the $n$ free contacts, where
    $a_c = C_c\mathcal Y C_c^\mathsf{T}/B_{cc}$ is how much junctions amplify the rounding of row $c$
    of $B$ ($\epsilon_c \ge n\varepsilon a_c$ covers that row's share of the rounding, by
    Gershgorin on the scaled matrix). Floor: `la::cholesky_factor` refuses pivots below
    $10^{-13}$ of the diagonal, and with $B$ singular the smallest pivot is about
    $\epsilon$. If the matrix still does not factor, every $\epsilon_c$ goes up by $10^3$, at
    most 3 times (never needed in the fuzz below); after that only the sweeps' forces are
    candidates. Before refinement a held contact compresses by $\tfrac{T}{2}E_{cc}F_c$, and its
    work is off by up to about $2\epsilon_c\sqrt{(\alpha + 1)\kappa/\alpha}$ of the step's scale;
    up to 3 steps of iterative refinement toward the unregularized equations on the basic
    set, each force projected onto $\ge 0$ after each step, take that out where the basic
    block is well conditioned (the glue's refinement keeps any sign).
  - The LCP solver is Murty's least-index principal pivoting (`lcp_least_index`): solve the
    basic block's equations by Cholesky, then flip the least index whose basic $z_i$ or
    non-basic $w_i$ is below $-(10^{-12}\,\text{size}_i + \max_a \epsilon_a|z_a|)$, the
    second term the regularization's own change to the basic equations. On a P-matrix it
    ends after at most $2^n - 1$ pivots in exact arithmetic and never revisits a basis; in
    floating point it cycled (third review): in fuzz scene 481 (8 contacts on opposed,
    duplicate and scaled rows) the basis $\{0, 1, 3, 5, 7\}$ has $z_3 = -z_7 = 1.06\cdot10^{10}$,
    whose rounding left $w_2 = -9.1\cdot10^{-9}$ and flipped 2 in; the re-solve gave
    $z_2 = -0.65$ and flipped it out, index 2 cycling to the cap of $2^{\min(n,20)}$ pivots (41 µs
    for that step, 150 ms with 12 open contacts added). That $w_2$ is the value with FMA
    contraction, as arm64 builds compute it (amended after its verification; since the explicit
    fused multiply-adds of ADR-0002's floating-point rules, every arm64 build fuses it): without
    FMA (x86-64 without `-mfma`, or MSVC) $w_2 = +1.67\cdot10^{-8}$, and the same problem does not
    cycle and solves in 6 pivots. With the regularization's scale (0.01 on that basis) it ends
    in 6 pivots on every build. A basis that repeats one of the last 16 (a 64-bit hash of each)
    also stops it at once, and the budget is $2n^2 + 8$ pivots; a failed LCP leaves the glue.
    The stop on a repeated basis is tested on a cycle that no rounding decides ($n = 1$,
    $M = [1]$, $q = [0.25]$ and a tolerance of $-2$ flip index 0 in and out in exact
    arithmetic): $-2$ on every build, $-1$ without the stop.
  - A contact held by rigid junctions ($B_{cc}$ below $10^{-9}$ of $C_c\mathcal Y C_c^\mathsf{T}$: no
    force moves it, and its freeze force would be unbounded) is left out of the freeze and
    the glue and keeps its law, a scalar solve with the others' forces, which moves another
    contact $d$ by at most $(B_{cc}B_{dd})^{1/2}\tfrac{T}{2}F_c$ ($B$ is PSD).
  - **Worst case per sample.** Law evaluations (`ContactLaw` force, elastic or potential): a
    lone contact at most 29 (a 6-iteration solve and its two retries, with their setup, and
    the joint residual after a missed chain); $C \ge 2$ contacts, $R$ of them rigid rows, at
    most $139C + 16R + 448$: the warm-start residual and the one after the gate ($2C$), the
    gate's retried solves ($28C$), 16 joint evaluations of up to $C + 28$ each, the stored
    energy before ($C$), 8 sweeps of up to $11C$ (solves, residual, check), the freeze's and
    the glue's checks ($4C$) and rigid rows ($16R$). That is 865 for unison 3 and 1 560 for 8
    contacts; the passivity fuzz below (8 contacts at most) measured 812 without a junction
    and 891 with one. `Cluster::contact_law_evaluations()` counts them (amended after its
    verification), and a test holds the bound on scenes that fail steps: milligram bodies on
    meganewton walls reach 29, a stiff three-contact chain 285 of 865, and 16 walls whose laws
    overflow, so that every joint Newton step is not finite, 1 497 of 2 672 (with a sweep on a
    non-finite step, as before the third review, 3 396). Pivots: at most $2n^2 + 8$, each a Cholesky of the basic block
    ($m^3/3$ flops); the fuzz measured 17. Time (release, min of 5 runs per step): fuzz
    scene 481's worst step 29.5 µs (42.4 µs before, with its LCP cycling to the cap), 40.2 µs
    with 12 open contacts added (143 ms); 8 walls on a 0.14 mg body at 96 kHz, which fail
    every step, 27.7 µs worst (42.5 µs) but 20.8 µs per step on average (8.0 µs), twice the
    10.4 µs period: every step runs the 8 sweeps. On stiff 1 mg chains a failed step costs a
    median of 8.9-12.5 µs and a 99th percentile of 11.3-18.3 µs (3.2-4.5 and 4.7-5.4 µs
    under the freeze before), against medians of 0.2-3.0 µs for a converged one, and the
    chains fail far fewer steps (13-4 367 against 2 982-23 999 a second); one sample reached
    30.2 µs. Larger $C$: question 23. The default key did not enter the fallback in 13 376
    unison-2 and -3 runs (felt $\lambda$ of 0.1-1 s/m at 6-100 m/s, and 20 strikes 0.3-3 ms
    apart; 11.025-96 kHz), nor in the verification's 79 200 (88 notes, unison 2-3, $\lambda$ of
    0.1, 0.4 and 1 s/m, 0.5-100 m/s, single strikes and restrikes, 11.025-96 kHz, float and
    double). That holds for those runs only (amended after its verification): default treble
    keys restruck at 50-100 m/s at 11.025 kHz on felt of $\lambda$ 0.18-0.97 s/m took the
    sweeps in 8 of 80 000 runs before the line-search change above, and random unison-3
    hammers on felt of $\lambda$ 1-10 s/m at 22.05 kHz in 23 of 40 000 (none below 2.3 s/m); in
    the spec fuzz above 3 runs of 1.64 M still take them (arm64 clang). Valid but extreme
    hammers (1 µg-0.1 kg, felt of 130 N-$10^{10}$ N at 1 mm, unison 3) took the fallback in
    1 953-2 830 of 7 560 runs per rate, within T4's double bound (worst ratio
    $8.7\cdot10^{-7}$; at the third review's code).
  - Measured against the second review's fallback (double; final code, the clamp-boundary
    step above included):
    - damped chain wall - 3 x 10 mg - wall above: 1 failed step in 1 s instead of 23 999,
      kinetic energy at most $4\cdot10^{-33}$ J from 0.1 s on; the chain scan (2-4 contacts,
      1 mg-1 g, 2-100 N, $\lambda$ 0.1-1 s/m): every configuration settles, at most 107 failed
      steps in 1 s (13 configurations failed 23 981-24 000 steps and kept 0.6-30% of their
      energy kinetic before);
    - the three junction-amplified fuzz scenes, 2000 steps (worst failed-step total contact
      work over the step scale; T4 ratio): 497 $-1.1\cdot10^{-3} \to -2.4\cdot10^{-9}$,
      $1.5\cdot10^9 \to 0$; 104425 $-0.17 \to -1.6\cdot10^{-11}$, $8\cdot10^{30} \to 0$;
      302251 $-5\cdot10^{-3} \to -4\cdot10^{-15}$, $10^{13} \to 0.035$. Scene 285 (no
      junction): $-2.7\cdot10^{-8} \to -3.5\cdot10^{-12}$. These are arm64 clang's numbers at
      the third review (amended after its verification). Scene 497's work is set by the
      rounding of the predicted motion, so by the code generation: per contact, on steps that
      took a checked candidate, now $-6.3\cdot10^{-7}$ of the scale with Apple clang on arm64,
      $-4.6\cdot10^{-7}$ with g++-16 and with clang 23 Debug, and $-2.9\cdot10^{-6}$ on x86_64
      without FMA, T4's excess 0 on all four. It is real energy: on x86_64 at the third
      review's code those steps created $6.05\cdot10^7$ J over the run, 5.6% of $E_0$, while
      dissipation kept T4's excess at 0. The prediction's rounding there is about
      $\varepsilon$ times the junction's amplification of $3\cdot10^8$ times the cancelling
      increments; the test adds each contact's floor,
      $16\varepsilon A(|\Delta d_\text{free}| + |\tfrac{T}{2}B_{cc}F|)(|F| + |F_\text{el}| + |\Phi|)$
      with $A$ the row's own admittance over $B_{cc}$, up to $6\cdot10^{-5}$ of the scale in 497,
      and with it the checked steps of
      the six review scenes stay above $-5.3\cdot10^{-13}$ on all four;
    - the review's passivity fuzz (1000 scenes of 2-8 contacts, 1 µg-1 kg, $\omega_c T$ of
      1-$10^4$, 2000 steps, without and with a junction): failed steps with total contact
      work below $-10^{-9}$ of the scale 123 $\to$ 0 and 143 $\to$ 16, below $-10^{-6}$
      0 and 70 $\to$ 0, worst $-5\cdot10^{-10}$ and $-2.2\cdot10^{-7}$; T4 ratio 27.8 $\to$ 0.71
      without junctions and $10^6 \to 4\cdot10^3$ with (that $4\cdot10^3$ is a scene with no
      failed step and every contact passive, the same before: the junction solve's own
      rounding); no non-finite scene; failed steps
      603 946 $\to$ 503 517 and 356 907 $\to$ 304 066 (14 011 and 31 122 took the sweeps;
      4 841 and 4 280 no checked candidate); at most 812 and 891 law evaluations and 14 and
      17 pivots in a step. Those are totals over a step's contacts and the $\omega_c T$ range
      1-$10^4$ (amended after its verification). Per contact, the measure of the check and of
      T4's double check, failed steps that took a checked candidate do down to $-5.5\cdot10^{-5}$
      of the scale with a junction (and $-4.5\cdot10^{-3}$ over $\omega_c T$ of 0.01-$10^4$:
      below; both at the third review's code). Over 5 000 scenes with $\omega_c T$ of
      0.01-$10^4$, without a junction, T4's double bound failed in 10 scenes before the third
      review, 9 after it, and 7 now, with 6 956 steps unverified (8 000 after the third
      review); over 2 500 where about a quarter of the multi-body scenes carry a junction, in
      10, 8 and 8;
    - 3 000 random scenes with 2-4 contacts on 1 mg-1 g bodies: no failure of T4's double
      bound, worst growth $1.3\cdot10^{-5}$ ($1.5\cdot10^{-5}$), 6 failed steps (7 384), none
      since the line-search change above;
      the 72 stiff chains (chainvar): finite, worst growth $5.2\cdot10^{-12}$, 14 496 failed
      steps (159 088), all but 19 of them in undamped chains. Since the line-search change
      38 134: all of the rise is one undamped configuration (4 contacts, 1 mg, 48 kHz, 20 N)
      that now locks into the freeze's period-2 orbit at its third step, a step both line
      searches fail (361 failed steps before). It is chaotic, not systematic: 400 random
      chains in that corner (1-3 mg, 5-20 N, undamped) lock 2 under either rule, failed steps
      80 883 before and 81 480 after, and 400 over 1 mg-0.1 g and 0.2-20 N fail 6 254 and
      6 213;
    - the default T4: no Newton failure (3 of 19.1 M float contact steps and 1 of 1.2 M double
      before).

    What remains is precision, not passivity: the failed-step leaks above come from the
    predicted motion's own rounding, a held contact doing $(F_\text{el} - F)$ times it (in 497
    a 2.5 µg body tied to a 0.8 kg one carries $1.6\cdot10^{10}$ N, and the banks round its
    motion by $3\cdot10^{-7}$ m). Converged steps have the same floor through the joint
    tolerance's rounding term, and the new fallback leads some scenes onto trajectories the
    old one did not reach: converged steps below $-10^{-9}$ of the scale went 129 $\to$ 247
    and 153 $\to$ 323 in the passivity fuzz, and in fuzz scene 285 ($k = 3.5\cdot10^{20}$ at
    192 kHz, $10^8$ N cancelling on a 20 µg body) the worst from $-2.1\cdot10^{-9}$ to
    $-6.1\cdot10^{-7}$. And where the joint Newton cannot converge and no contact is damped,
    failures still recur, passive within the check: lossless chains of 1 mg bodies
    (3 contacts at 96 kHz, 20 N: 13 675 failed steps in 1 s), a 1 µg body on 20 kN walls
    (47 999 of 48 000, as before); question 23.

    What escapes the check (amended after its verification; measured at the third review's
    code, per contact, by the verification's instrumented passivity fuzz):
    - **The prediction's rounding.** The check judges the work at
      $\Delta d = \Delta d_\text{free} - \tfrac{T}{2}BF$; the banks move by the actual flows. Where junctions cancel most of a
      row's admittance the two differ by about $\varepsilon$ times that amplification, and a held
      stiff contact multiplies the difference by $|F - F_\text{el}|$: checked candidates did
      down to $-4.5\cdot10^{-3}$ of the step scale (freezes; sweeps $-2.5\cdot10^{-3}$, the glue
      $-2.2\cdot10^{-3}$) in a junction scene with $\omega_c T$ of 0.01-$10^4$, and 4, 21 and 809
      checked steps fell below $-10^{-9}$ in three 1 000-scene runs. One such step decides a
      scene's T4 ratio by its sign: in scene 1148 (a rigid junction, a contact holding
      $10^9$ N and $10^5$ J) the sweeps' candidate of step 0 did $+277$ J after the third review
      and does $-331$ J ($-3.1\cdot10^{-3}$ of the scale; T4 ratio $2.9\cdot10^6$) after the
      joint Newton change above, which changed only the point the sweeps start from.
    - **Float banks.** The prediction is double, the banks' motion float32: checked
      candidates did down to $-0.11$ of the step scale per contact (a freeze at predicted
      margin 0, on a contact with $F = 0$ against $F_\text{el} = 4.4\cdot10^{15}$ N, whose actual
      $\Delta d$ was $+1.2\cdot10^{-5}$ m against a predicted $-1.2\cdot10^{-14}$ m); that scene
      ends at 206 times T4's float bound (the worst before the third review was 43.8), and
      three float junction scenes go non-finite (one new). A checked candidate is not passive
      there. T4's float scenes (question 19) do not reach this regime: fuzz-full float passes.
    - **Steps whose gross work dwarfs the stored energy.** The scale $S$ is then the gross
      term, and $-10^{-12}S$ per contact is up to 45 times T4's whole per-step allowance of
      $100\varepsilon G$: a checked sweep did $-2.0\cdot10^{-7}$ J against an allowance of
      $1.4\cdot10^{-8}$ J (scene 4768, ending at 14.4 times T4's double bound). Bounding the
      gross part by T4's own allowance
      ($S = \max(V_\text{start}, V_\text{end}, 0.022\,G_\text{lb})$, so that
      $10^{-12}S \ge 100\varepsilon G_\text{lb}$) removes 3 of the 7
      T4 failures over the 5 000 scenes above (239, 3603 and 4768; the 4 left come from converged
      steps and the glue), 1 of 8 with junctions, and none of 1 over $\omega_c T$ of
      1-$10^4$, but raises the unverified steps 2.2, 1.9 and 1.5 times (6 956 $\to$ 15 314,
      6 163 $\to$ 11 665, 4 096 $\to$ 5 956); a $10^3$ times smaller gross term, 5.4 times
      (37 392); summing the negative work against $10^{-12}\max V + \varepsilon G_\text{lb}$
      (the verification's proposal), 8 times. The tolerance is kept; question 20 asks.
    - **Converged steps.** The joint tolerance admits about $10^{-9}F$ plus $8\varepsilon\Phi'$
      times the rounding scale of $x$; where $10^8$ N cancel on a 20 µg body that is about
      $6\cdot10^{-7}$ relative, and converged steps did down to $-8.2\cdot10^{-7}$ of the scale
      per contact in scene 285, a floor already there before the third review
      ($-6.8\cdot10^{-7}$). Per contact, converged steps below $-10^{-9}$ of the scale went 136
      $\to$ 792 without a junction and 978 $\to$ 1 115 with one in the 1 000-scene fuzz (the
      totals above: 129 $\to$ 247 and 153 $\to$ 323). Residuals at $10^{-9}F$ can add up past
      T4's $\tau = 10^{-9}$: scene 1530's converged steps end at 3.46 times T4's double bound
      (0.92 before), and since the joint Newton change above scene 88's (over $\omega_c T$ of
      1-$10^4$) at 10.9 times. Neither T4 double nor fuzz-full double reaches this regime.

  Storage is allocated from the arena in `init`, bounded by the contact capacity. Each
  contact's state is written from the final forces, including its scalar problem given the
  others' final forces, which the scalar solve reproduces. Regression scenes (double, 1 s,
  `tests/cpp/test_contact.cpp`): the two wall scenes of the review and a 0.1 g hammer at
  3 m/s on two bodies, with zero failures, per-step balance below $6\cdot10^{-16}$, and an
  energy excess of at most $7\cdot10^{-4}$ of T4's double bound (before: 2 237 and 47 997
  failed steps, $1.7\cdot10^{2}$ and $2.8\cdot10^{2}\,E_0$ created by one contact, and the impact
  ending at $E_0(1 + 1.8\cdot10^{-8})$). Three walls on one 10 mg port (the second review's
  cycling scene) must converge as well, and so must two walls on a 16 mg body at 22.05 kHz
  (218 failed steps under the freeze; the fallback's sweeps now converge where the Newton
  fails). Scenes that must fail some steps (a stiff three-contact chain of 1 mg bodies at
  200 N, with the freeze and with every freeze glued; a 10 mg body pushed into a stiff wall
  with the scalar iterations capped at 3, a testing aid, for the scalar fallback) are checked
  on every step: finite, within T4's double bound, every contact's $F\Delta d - \Delta V$,
  computed from the law's potential, above $-10^{-12}$ of the step scale with the audit's own
  measure agreeing, and `newton_failures` counting exactly the steps whose joint residual,
  rebuilt from `ContactState`, misses the tolerance; the chain's failed steps must all pass
  the check. Six milligram bodies on meganewton walls reach the scalar fallback without the
  cap (33 failed steps in all here) and are checked the same way, except that a step counted
  converged may miss the joint tolerance (above); fast releases on damped felt must count no
  failure, alone and beside an open contact, including an 82 g body whose one-live branch
  meets a missed scalar solve inside the joint tolerance (amended after its verification).
  Damped chains of 10 mg and 1 mg bodies must settle within 0.1 s, and six fuzz scenes (the
  three amplified ones above, and three where a mistuned freeze fails the check: a
  regularization of $10^{-9}$, rigid rows put into the LCP) must stay finite and within T4's
  bound, with the work of every failed step that took a checked candidate above $-10^{-9}$
  of the scale once each contact's rounding floor is added (amended after its verification:
  the raw bound of $-10^{-7}$ held on arm64 clang only; steps where no candidate passed are
  bounded by T4's bound alone), checked candidates on nearly every failed step, and rigid
  rows on their law. Five more fuzz scenes, 6 steps each, must decide on gross-dominated
  steps as the check does: within T4's bound, and failed-step work above $-10^{-10}$ of the
  scale (amended after its verification: a tolerance of $10^{-9}$, a scale counting the gross
  work 1 000 times, or a freeze taken unchecked each fail them). The law evaluations per
  sample are held to their bound (above). On the M2 key the T3 tests take restrikes during
  and just after contact, 20 strikes 15 and 22 samples apart, bursts of three and five
  strikes inside 1 ms, single throws at 50 and 100 m/s, unison-3 throws at 11.025 kHz,
  unison-3 throws at the 100 m/s cap on $\lambda = 1$ s/m felt and restrikes there (the
  clamp-boundary step), and four specs the verification found failing (amended after it: a
  re-contact that needs 7 continuation iterations; felt of $\lambda = 7.4$ s/m whose release
  met the clamp-boundary step; the note-98 burst at 11.025 kHz and a note-27 burst at
  22.05 kHz that ran out of joint evaluations); each must converge on every step with a
  per-step balance below $10^{-9}$, on Apple clang, g++-16, clang 23 Debug and x86_64 without
  FMA alike (at most $4.3\cdot10^{-15}$). On the M2 key the coupling is weak (the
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

**Amended 2026-12-23 by ADR-0016 (not built yet).** Between steps 2 and 3 every component
solves its own contacts and dampers that lie far from its boundary. Step 3 is then linear,
with a matrix that belongs to the plan.

**Amended 2026-12-23 by ADR-0017 (not built yet).** A string that nothing touches, and the
simplified board, do steps 2 and 4 for 16 samples at once: the free flows of the whole block at
its start, the block's pushes at its end. Step 3 stays in every sample.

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

**Amended 2026-12-23 by ADR-0017 (not built yet).** In blocks the balance is summed over each
block in every run, and taken sample by sample in the blocks for which an audit asks. The limits
stay.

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
contiguous-mode layout of PROGRESS.md open question 10.

**Decided on 2026-12-01 (section 10):** approved, with each string and each host owning its
own sleep state, so that they can also be tested as separate items. ADR-0002 gives the design.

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
   **Decided on 2026-12-01:** the separate horizontal degree of freedom (section 10).
6. **Board loading above the modal range (affects M3).** DESIGN.md drives the high-band
   FDN with the segment forces but does not say whether the FDN loads the bridge. If it
   does not, treble strings (whose partials sit above about 1.5 kHz) lose almost no energy
   to the board and ring too long. Proposal: a passive per-segment resistance at the
   infinite-plate impedance $8\sqrt{D\rho h}$ (about 400 kg/s for 9 mm spruce), whose
   absorbed power drives the FDN. **Decided on 2026-12-01:** the proposal, kept as a
   parameter (section 10).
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
   **Amended 2026-12-24 (ADR-0011).** The force at 1 mm is the whole hammer's and follows its curve;
   each string of a key gets its share.
10. **Mapped energy.** Audits use $m\Omega^2$ (section 2.3) (a static-anchored mode: $m'$
    and the physical $k$; ADR-0005). Fine for T2/T3. Physical-energy readouts (such as
    tension modulation's $E(t)$ at M7) should use the same quantity so the modulation stays
    consistent with the discrete energy.
11. **T4 runtime.** 10k scenes of 1 s is several CPU-minutes. Proposal: 1k scenes in the
    default `ctest`, the full 10k in a labeled job (`ctest -L fuzz`) run by CI and
    recorded in PROGRESS.md.
12. **Where each test lives.** T1 to T5 are Catch2 tests on the core. T6 to T8 are pytest
    tests through `bdsmcore` and `tools/analysis`, because they need the feature extractors.
    T3 also has a pytest check on the M2 assembly.
13. **Sleep threshold for banks without an output tap.** Strings radiate only through the
    board, so "-110 dBFS equivalent" is defined through an energy threshold the assembly
    derives from its output gain. Please confirm.
14. **Scene JSON in C++.** The plan compiler is M4. Until then scenes are parsed in Python
    (`tools/render`) and mapped onto C++ spec structs through the bindings; the core has
    no JSON parser yet.
15. **Tooling choices that DESIGN.md implies but does not name** (asking before
    keeping them): numpy, scipy (both already pulled in by pyloudnorm and scikit-fem),
    matplotlib (spectrogram PNGs), jsonschema (scene validation); clang-format as a pinned
    PyPI wheel (23.1.5, in the dev group). cmake (3.25 or newer) and ninja come from the
    system, and CI installs ninja per OS (amended after the third review's verification: this
    question had listed cmake and ninja wheels, which the repository never pinned).
    RealtimeSanitizer needs upstream clang 20 or newer: local runs use Homebrew LLVM, CI uses
    apt.llvm.org clang.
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
    solve takes a fallback force whose passivity is checked (5.4, question 20): passive within
    $10^{-12}$ of the step's energy scale per contact at the predicted motion, in double, when
    a candidate passes the check, and otherwise the candidate closest to passive (in the
    review's passivity fuzz, $\omega_c T$ of 1-$10^4$, no failed step's total contact work is
    below $-10^{-6}$ of its scale; the worst, $-2.2\cdot10^{-7}$, with a junction). Amended after
    the third review's verification: that is arm64 clang's code generation. Per contact, and on
    other builds, the prediction's rounding shows: in fuzz scene 497 checked steps reach
    $-6.3\cdot10^{-7}$ of the scale (Apple clang), $-4.6\cdot10^{-7}$ (g++-16, clang 23 Debug)
    and $-2.9\cdot10^{-6}$ (x86_64 without FMA), real energy within T4's bound; with a junction
    over $\omega_c T$ of 0.01-$10^4$ checked candidates reached $-4.5\cdot10^{-3}$ per contact,
    and with float banks $-0.11$ (5.4). Non-convergences are counted; T3 requires zero.
19. **T4 and Newton counts.** The random contacts span regimes far stiffer and faster than
    any instrument; a few of their contact steps still miss $10^{-9}$. Since the third
    review's changes none of 19.1 M active contact steps in the default 1000 float scenes on
    arm64 does (3 before them, 48 before the second review's), none of 1.2 M in the 100 double
    scenes (1 before), and in fuzz-full 19 of 183 M float and none of 185 M double (71 and 92
    before them, and 1 660 double before the second review's); fuzz-full's worst energy
    excess is 0.023 of the bound in float and 0.012 in double. After its verification's
    changes (5.4) fuzz-full is unchanged: 19 of 182 504 682 float steps and none of 184 977 763
    double fail, worst excess 0.0233 and 0.0120, worst per-step balance $6.9\cdot10^{-13}$ and
    worst contact passivity $-6.0\cdot10^{-16}$ in double (release, arm64). T4 therefore reports Newton
    non-convergences instead of failing on them (its pass conditions in DESIGN.md are
    finiteness and the energy bound). The double run checks every contact's actual work
    $F\Delta d - \Delta V$ on every step, unconverged ones included. With unconverged steps this
    rare that check alone would not catch a fallback that creates energy (the second review
    kept the last iterate and T4 still passed), so the fallbacks are tested on scenes that
    fail on purpose (5.4: the scalar fallback on a stiff wall with its iterations capped and
    on milligram bodies on meganewton walls; the multi-contact fallback on a stiff chain, with
    the freeze and with the glue forced, on damped chains and on six fuzz scenes). T3, on the
    hammer, requires zero.
20. **Joint solve of several contacts (found in the M2 review, amended after the second and
    third).** DESIGN.md asks for "Newton on the reduced system"; M1 implemented block
    Gauss-Seidel, which the review showed can stop with forces that create energy. Section
    5.4 solves the live contacts jointly. A failed joint solve's forces are not passive. The
    second review showed that its last fallback, one Gauss-Seidel sweep, grew without bound on
    stiff light bodies (two walls on 16 mg: $1.4\cdot10^{9}$ J from 0.12 J in 1 322 steps), and
    replaced it with the freeze: the solution of a small linear complementarity problem that
    holds every closed contact and stops every open one at $x = 0$, passive in exact
    arithmetic. The third review showed that it was not passive as built (a regularization
    raised for every row and a refinement dropped whole left held stiff contacts compressing:
    $-0.17$ of the step scale in a junction-amplified fuzz scene, whose energy grew $10^{22}$-fold
    in 2000 steps), that its LCP solver cycled in floating point (to $2^{20}$ pivots, 150 ms in
    one step), and that, being lossless, it locked damped stiff chains into a period-2 orbit
    (23 999 of 48 000 steps failed and a fifth of the energy stayed kinetic). The fallback now
    checks each candidate force, in order: up to 8 Gauss-Seidel sweeps, which keep the laws'
    damping; the freeze, regularized per row and refined; the glue. A candidate is taken only
    if every contact's predicted work is above $-10^{-12}$ of the step's energy scale (a lower
    bound of T4's), and if none is, the one closest to passive. The LCP stops at a repeated
    basis and within $2n^2 + 8$ pivots. The step is still counted. Measured (5.4): in the
    review's passivity fuzz ($\omega_c T$ of 1-$10^4$, arm64 clang) no failed step's total
    contact work is below $-10^{-6}$ of its scale (70 before), T4's ratio is 0.71 without
    junctions (27.8), every damped chain settles, and no step runs more than $139C + 16R + 448$
    law evaluations (now counted and tested). Amended after the third review's verification:
    the check judges each contact's work at the predicted motion in double, so the
    prediction's rounding (amplified by junctions), float banks, and steps whose gross work
    dwarfs the stored energy escape it (5.4, with numbers). Over $\omega_c T$ of 0.01-$10^4$,
    5 000 scenes without a junction fail T4's double bound in 7 (10 before the third review);
    one checked sweep alone can exceed the bound where the gross work is $10^6$ times the
    stored energy. Bounding the check's gross part by T4's own per-step allowance removes 3 of
    those 7 but more than doubles the steps where no candidate passes (6 956 to 15 314). Proposal:
    keep this fallback and its tolerance, counted, with zero required in T3. Confirm, name
    another fallback, or choose the tighter tolerance and its unverified steps.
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
    the warm start is cold; a cluster with one contact retries a missed solve (unison-1
    restrikes: 101 failing runs of 3 696 at 22.05 kHz before). None changes a converged result
    of the 120 000 random problems. After the third review: the retry continues the missed
    solve for up to 12 more iterations and then restarts it from its passive end, and a moved
    contact starts cold (dense restrikes and 6-100 m/s throws: 4 027 failing runs of 19 536 at
    unison 1 before, none of 117 216 at unison 1-3 in float and double now; bursts of 3-5
    strikes inside 1 ms: 467 of 10 560, none); the clamped region
    bisects the bracket as shrunk (93 more of the random problems converge, and no converged
    force moves by more than an ulp); a lone contact is judged by the joint residual, like
    several, so a passive end within its rounding term converges; and the joint Newton steps
    from the damping clamp's boundary (5.4). The restrike fixes leave the key's output at MIDI
    velocities bit-identical for single strikes and for restrikes after the hammer has left
    (88 notes, unison 1-3, 22.05-96 kHz, float and double); a restrike during contact starts
    cold now, and in rare samples differs by at most an ulp (amended after the third review's
    verification, which found 1 sample in 25 344 two-strike runs and 3 runs of 12 672 with
    dense restrikes, each 1 ulp, $-224$ dB). After the verification the joint Newton's
    clamp-boundary step is kept to contacts whose extension has a positive root, and its line
    search quarters the step after a large rise of the merit (5.4); with them the key's output
    at MIDI velocities is bit-identical to the third review's (single strikes, and restrikes
    0.25-50 ms after the first strike: 38 016 runs). Please confirm.
22. **T4 generator and bound.** Banks draw 1-16 ports (the generic kernels for more than 4
    ports, the 16-segment board's path, had no check) and scenes up to 3 contacts (the joint
    solve with three). The default `ctest` T4 takes 42 s instead of 26 s in release on the
    development machine (the 16-port banks cost most of it; 3 contacts add 5-10%), and
    fuzz-full, which now runs 10 000 double scenes as well, about 13 minutes. The double count
    is `BDSM_FUZZ_DOUBLE_SCENES`, or all scenes from 10 000 up. The review's bound with
    $100\,$DBL_EPSILON alone failed one double scene in about 10 000 on rounding (section 7).
    Instead of raising that constant (to about $10^4$, which would still not bound a worse
    conditioned scene), each impulse step's audit residual, up to $\tau$ times the step's
    scale in double and $100$ FLT_EPSILON times it in float, is subtracted from the excess
    (float used $\tau$ too until the second review: that forgave errors of 1% of the step's
    scale, and external work booked at 98% of the truth passed). Please confirm.
23. **Joint evaluation budget, the cost of a failed step, and recurring failures (second and
    third M2 reviews).** The joint Newton gets 16 evaluations (8 before; DESIGN.md says "at
    most 6 iterations", for one contact). A Newton cut off one evaluation short of
    convergence costs more than a counted failure: the fallback replaced a nearly exact force
    split with a very different one, 4 799 times a second on three walls on a 10 mg port,
    and in 3 000 random multi-contact scenes 8 evaluations failed 122 075 steps against
    7 384 with 16 (6 after the third review, none since its verification). Only failing steps
    pay for the budget and for the fallback, and the worst case per sample is now bounded
    (5.4): at most 29 law evaluations for one
    contact and $139C + 16R + 448$ for $C \ge 2$ (865 for unison 3, 1 560 for 8 contacts; the
    passivity fuzz measured 891 at most), and at most $2n^2 + 8$ LCP pivots (17 measured),
    where the third review found the LCP cycling to $2^{20}$ pivots (150 ms in one step) and a
    Gauss-Seidel path of 780 law evaluations. A scene that fails every step costs more per
    step than under the freeze, since each such step runs the fallback's sweeps: 8 walls on a
    0.14 mg body at 96 kHz take 20.8 µs per step on average (8.0 µs before), twice the 10.4 µs
    period. With more contacts the cost grows quickly (amended after the third review's
    verification, which measured walls on a light body at 96 kHz at the third review's code,
    the minimum of 5 copies run in lockstep, against the 10.4 µs period):

    | Contacts | Worst step | Mean step | One full-block LCP pivot | $2n^2 + 8$ pivots at most |
    |---|---|---|---|---|
    | 8 | 35.8 µs | 32 µs | 0.21 µs | 0.03 ms |
    | 16 | 67 µs | 49 µs | 0.75 µs | 0.39 ms |
    | 32 | 254 µs | 141 µs | 3.2 µs | 6.5 ms |
    | 64 | 441 µs | 360 µs | 20 µs | 165 ms |

    The bound holds (64 walls took 5 623 law evaluations, 0.6 of $139C + 448$), but the worst
    steps measured there are 24 and 42 periods long at 32 and 64 contacts, and the pivot budget
    alone allows milliseconds in one step from 32 contacts on. The default key does not enter the fallback in
    the key sweeps of 5.4, and that statement is scoped to them: default treble keys restruck
    at 50-100 m/s at 11.025 kHz, and random unison-3 hammers on felt of $\lambda$ above 2.3 s/m
    at 22.05 kHz, did before the joint Newton changes of 5.4, and 3 of the 1.64 M runs
    of the verifiers' spec fuzz still do (unison 3, $\lambda$ of 0.81-9 s/m, each failing before
    the third review too; arm64 clang). Where the F-space joint Newton cannot
    converge at all and no contact is damped, the failing step still recurs as long as the
    push lasts, passive within the check every time: the 72 stiff chains of 1 mg-0.1 g bodies
    fail 14 496 steps in 1 s, all but 19 of them in undamped chains (3 contacts on 1 mg at
    96 kHz, 20 N: 13 675), and a 1 µg body on 20 kN walls 47 999 of 48 000 (3 under the
    first fallback, a sweep that was not passive). Since the joint Newton changes of 5.4 the
    chains fail 38 134 steps: one undamped chain (4 contacts on 1 mg at 48 kHz, 20 N) now
    locks into the freeze's period-2 orbit from its third step, as 2 of 400 random chains in
    that corner do under either line search. The third review found that the freeze
    also locked damped chains into a period-2 orbit of the trapezoidal rule; the sweeps now
    keep the laws' damping, and every damped chain of the scan settles. No instrument in
    DESIGN.md is near the undamped regime: the M2 hammer is 8 g, and T4's bodies are 0.1 g or
    heavier (no failure in 19.1 M contact steps). A
    $\log x$ joint Newton, or a semismooth one on the complementarity form, would converge
    there; neither is in this change. Are 16 evaluations, this bound per sample and the cost
    of always-failing scenes acceptable (tens of periods per failing step from about 32
    contacts), and recurring, passive failures in the undamped regime until an instrument needs
    it?

## 10. Decisions (2026-12-01)

The ADR was accepted when PR #1 merged. The answers to its open questions:

- **Accepted as written:** every proposal in sections 1-9 not listed below. That includes the
  contact solver of 5.4 with questions 18-21 and 23 (the checked fallback, 16 joint
  evaluations, the two joint-Newton rules of round 4, counting a lone contact by the joint
  residual, the scalar-solve refinements and their testing aids), the T4 bound and
  impulse-step rule of question 22, heavily damped modes as in 2.3 (accepted for the board;
  later tables are checked by mobility) (amended by ADR-0005 Q6: heavily damped physical
  elements with two real poles built from M6 on take the bilinear design, still checked by
  mobility; the board keeps 2.3's design), and the tooling of question 15.
- **Section 8, sleep for Craig-Bampton strings:** the proposal is approved. Each string and
  each host owns its own sleep state. The group rule of item 4 (a host sleeps only with its
  strings) is the default policy. An independent policy, where host and strings each sleep by
  their own tests, stays available so that the two can be tested as separate items.
- **Question 5, horizontal bridge admittance:** the alternative. Each bridge segment gets a
  separate horizontal degree of freedom, so the segment system grows from 16 to 32 rows. It
  was chosen for physical accuracy over cost. ADR-0002 gives the model and the new default
  of `polarization_detune_cents`, which the $\sqrt{0.1}$ weighting needed to break the dark
  mode.
- **Question 6, board loading above the modal range:** the proposal. Each bridge segment gets
  a passive resistance, by default the infinite-plate impedance $8\sqrt{D\rho h}$ (about
  400 kg/s for 9 mm spruce), whose absorbed power drives the high-band FDN. It stays a
  parameter per segment, with the plate values behind the default, for later tuning.
- **Beyond this ADR** (PROGRESS.md questions 10, 12 and 18; ADR-0002 designs them):
  - The piano's cost: the contiguous-mode layout, benchmarked before the keyboard is built
    on it.
  - The top octave at 48 kHz: the user asked for the most accurate picture of reality, so
    keys whose contact is under-resolved at the host rate run internally at a higher rate.
    That couples a sub-stepped subsystem to a host-rate cluster, a change to the port
    contract of section 1, so it is built only after ADR-0002 is approved.
  - The benchmark gate: the baseline comes from the M2 Pro and `scripts/ci_local.sh`
    enforces it. GitHub Actions only reports until a stable runner exists.
