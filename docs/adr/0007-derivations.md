# ADR-0007, derivations: from the soundboard to the listener

The formulas behind [ADR-0007](0007-microphones-lid-and-radiation.md). They are not needed to decide its questions.
The scripts named here are in `artifacts/adr0007/`.

Time runs as $e^{+i\omega t}$; $k = \omega/c$; $G(R) = e^{-ikR}/(4\pi R)$; $\rho = 1.2$ kg/m³ and $c = 343$ m/s. Mode
$n$ of the board has the mass-normalized shape $\phi_n$, the angular frequency $\omega_n$ and the decay rate
$\sigma_n$.

## 1. Reciprocity

Put a source of unit strength at the microphone, with every surface at rest, so that its free field is $G$. Let
$j(\mathbf y)$ be the jump of the total pressure across the board, top minus bottom. If the board then moves with the
velocity $v(\mathbf y)$, upwards positive, the pressure at the microphone is $p = i\omega\rho\int j\,v\,\mathrm dA$.
With $v = \sum_n v_n\phi_n$,

$$ p = \sum_n G_n(\omega)\,a_n , \qquad G_n = \rho\int j\,\phi_n\,\mathrm dA , \qquad a_n = i\omega v_n . $$

The gradient needs three more solutions, with the source differentiated along $x$, $y$ and $z$; then
$\mathbf U = \rho c\,\mathbf v = (i/k)\,\nabla p$.

## 2. The transfer from a force

A force $F$ at string $r$'s landing place, where mode $n$ has the weight $g_{nr}$, gives

$$ T_r(\omega) = \sum_n G_n(\omega)\,\frac{-\omega^2\,g_{nr}}{\omega_n^2 - \omega^2 + 2i\sigma_n\omega} . $$

Below 1 kHz the air pushes back on the board. Let $Z_{mn}(\omega)$ be the force on mode $m$ of the pressure that mode
$n$ makes when it moves with unit velocity. Then

$$ T_r(\omega) = -\omega^2\sum_{n,m} G_n(\omega)\,\big[D(\omega)^{-1}\big]_{nm}\,g_{mr} , \qquad D_{nm} = (\omega_n^2 - \omega^2 + 2i\sigma'_n\omega)\,\delta_{nm} + i\omega Z_{nm}(\omega) . $$

The real part of $Z$ takes energy, its imaginary part over $\omega$ is mass or, where negative, a spring. $Z$ comes
from the elements with the board as the source, for 294 patterns of motion and every state of the lid (ADR-0008,
`forms/transfers.py`). The board's loss of 2 % per radian was measured in air, so the wood's part $\sigma'_n$ is what
is left of it after the radiation of the mode itself with the lid on its long stick, but at least 1 %.

The push fades out from 700 Hz to 1 kHz. Above that each mode carries the mass of its own air alone, $m_n$ times its
modal mass, and loses 2 % in all, so that $D$ becomes the diagonal
$\omega_n^2 - (1 + m_n)\,\omega^2 + 2i\sigma_n\omega$. For $m_n$ we take waves on an endless plate with air on both
faces (ADR-0008, `coupled/own_air.py`).

The plate of ADR-0012 would radiate too well between 500 Hz and 2 kHz (section 3.2 of the ADR). There the air sees
mode $n$ weakened: $\phi_n$ is multiplied by $s_n \le 1$ wherever it meets the air, once in $G_n$ and in both places
of $Z$, but never in $g_{nr}$, so that the strings feel the same board as before. From 500 Hz on $s_n$ is the largest
value, at most 1, with which the mode gives the air no more than 1 % of its energy per radian. Below 300 Hz it is 1,
and between the two its logarithm is blended. The table shows what it takes from the sound at the microphones, for the
forces of our passage and with the board moving in the same way both times (`forms/seen.py`).

| The passage, with the correction against without | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz | the whole sound |
| --- | --- | --- | --- | --- | --- | --- |
| 20 cm over the strings, long stick | 0 dB | −2.8 | −5.7 | −3.0 | −0.1 | −2.7 |
| 25 cm outside the rim, long stick | 0 dB | −3.3 | −6.7 | −3.4 | −0.2 | −3.1 |
| 2 m from the rim, long stick | 0 dB | −3.4 | −6.2 | −2.8 | −0.1 | −3.6 |
| the same place, short stick | 0 dB | −3.6 | −6.6 | −3.1 | −0.1 | −3.8 |
| the same place, lid off | 0 dB | −2.5 | −6.3 | −3.2 | −0.1 | −4.4 |
| the same place, lid shut | 0 dB | −2.4 | −5.7 | −2.9 | −0.1 | −2.2 |

The engine counts vertical forces and motions downwards, away from the strings, so $\phi_n$ enters $G_n$ with the
opposite sign when it comes from the engine's table. $h_r$ of the ADR's section 4.3 is the inverse transform of $T_r$.
The simple form of the ADR's section 4.1 puts $G_n(\omega_n)$, with a delay taken out, in place of $G_n(\omega)$. In
its section 4.2 all modes have the same delay, the travel time and 3 ms. The best value lies between 1 and 5 ms, by
the place, and changes little; a delay for each mode gains nothing.

## 3. The air

Every surface is a thin rigid screen, whose scattered pressure is that of a layer of dipoles as strong as the jump
across it. On each element the jump is constant, and the strong singularity of the kernel is turned into an integral
round the edge of the element (note 7 of the ADR). The floor is a mirror. The loss inside the instrument enters as
$k - i\mu$ in place of $k$, with $\mu = 0.1$ Np per metre from 300 Hz up and proportional to the frequency below, on
all of the way beyond the straight line; at the 35 cm between two bounces inside the rim this is 7 % of the energy.

## 4. Cutting the late blocks

The layers with FFTs of $N = $ 1,024 and 8,192 samples take one every $H$ samples, with $N = 2H + 2L$ and the guard
$L = N/16$. The shorter layers have no guard and are not cut. Block $p$ of a layer holds the taps from $t_p$ to
$t_p + H$. A board that loses the share $\eta$ of its energy per radian has fallen by 100 dB after the time
$100/(8.686\,\pi\eta f)$, which is $183/f$ for $\eta = 0.02$. So the block is needed only up to
$f_p = 183/(t_p - t_e)$, where $t_e$ allows for what still rings in the air. In the layer of 1,024 samples $t_e = 20$
ms, for the strings' own sound with its reflections, and in the last layer $t_e = 0$. Inside a shut case it would have
to be 0.3 s in both. Let $g_f$ be a low pass that is 1 up to $f$, 100 dB down from $f + 3.2 f_s/L$ on, and exactly
$\pm L$ samples long (a Kaiser window). Then the table of block $p$ is

$$ H_p = \hat g_{f_{p+1}}\,\mathrm{FFT}(h) + (\hat g_{f_p} - \hat g_{f_{p+1}})\,\mathrm{FFT}(h\,w) , $$

with $h$ cut to the block and $w$ a fall from 1 to 0 over it, so that each band fades out in the last block it takes
part in. Bins above the low pass are zero and are not computed. Between two layers the response is cross-faded in
time.

## 5. The strings' own sound

A thin string of outer radius $a$ that moves with the velocity $V(x)$ across its length pushes on the air with the
force $2\rho\pi a^2\,\dot V$ per metre, half of it for its own displaced air and half for the air it drags along. By
reciprocity its pressure at the microphone is

$$ p = \int 2\rho\pi a^2\,\dot V(x)\;\mathbf d\cdot\nabla G_{\text{tot}}(x)\,\mathrm dx , $$

where $G_{\text{tot}}$ is the field that a unit source at the microphone makes at the string with every surface in
place, which section 1 needs anyway, and $\mathbf d$ the direction of the motion. A freely ringing string of length
$L$, tension $T$ and bending stiffness $EI$ that puts the force $F$ on the bridge at $x = L$ has the shape

$$ y(x) = \frac{F}{T k_s + EI\,k_s^3}\,\frac{e^{-ik_s(L + x)} - e^{-ik_s(L - x)}}{2i} , $$

with $k_s(\omega)$ its own wavenumber: the wave that leaves the bridge and the one that comes back from the other end.
At the partials this is the standing wave, and it begins with the force. $T_r$ of section 2 gets the pressure that
belongs to $F = 1$ added.

## 6. How the numbers of the air were tested

| Test | Result | Script |
| --- | --- | --- |
| elements: force of the air on a moving plate, against an independent solution | within 1.1 % with nine elements to a wave, 2.1 % with six | `bem/test_plate.py` |
| elements: source and receiver exchanged in the whole piano | within 3 % | `bem/test_screens.py` |
| elements: a microphone inside the shut case, against the closed form of a box | within 1 % from 60 to 300 Hz, 6 % at 600 Hz | `forms/under_lid.py` |
| elements: power that the board gives to the air against power through a box round the piano; lid open, shut and off | within 3 % up to 500 Hz; for the shut lid between the tones of its case, where two meshes cannot agree | `bem/power_balance.py` |
| elements against finite differences in time, octaves up to 500 Hz | within 1 dB | `review/round1/A/fdtd/` |
| the filters against every mode solved in time, with every point of the board late by its own distance: the first 3 ms of seven notes at four places | within 1 dB (medians) | `listen/first_ms.py` |
| elements for a piano of any outline, its rim in steps of a cell: the rectangular piano that way against its own mesh, 100 Hz to 1 kHz, 20 cm over the strings | the shares of all board functions together within 1 to 5 % (rms), the level within 0.15 dB | `bem/test_grand_fields.py` |
| straight lines against elements, 1.7 to 2.2 kHz, on either stick or without the lid | the band within 1.8 dB; a single partial typically 1 to 4 dB off | `forms/check_solvers.py` |
| the same behind the shut lid | 6.5 dB too soft at the rim, 0.6 dB at 2 m | `forms/check_solvers.py` |

A faster version of the elements reaches 8 kHz. It has no front and no tail wall, because it relies on the other
surfaces looking the same all along their length, and it cannot shut the lid. We let it run at 16 frequencies in each
of the octaves of 4 and 8 kHz, with the straight lines in the same geometry beside it, and added the difference in
level to the tables of the ADR's sections 3.3 and 3.4 (`forms/edges.py`). It is up to 3 dB over the strings and up to
4.5 dB farther out. From 1.7 to 2.2 kHz, where the whole piano can be solved too, a difference found in this way is
right within 0.4 dB at 20 cm, 2 m and 5 m. At the rim it is 1.5 dB too large, so there the tables show the straight
lines alone (`review/round2/P/report.md`).

## 7. Half-way between two places

The change of level half-way through a fade from one place to another, against the true level between them, when the
travel times have been set equal (`forms/moving.py`):

| Step | 1.5 to 2.1 kHz | 2.1 to 3 kHz | 3 to 4.2 kHz | 4.2 to 6 kHz |
| --- | --- | --- | --- | --- |
| 2 m away, moved by 5 cm | −0.1 dB | −0.2 dB | −0.2 dB | −0.6 dB |
| 20 cm over the strings, moved by 1 cm | −0.1 dB | −0.1 dB | −0.5 dB | −0.8 dB |
| 20 cm over the strings, moved by 5 cm | −1.3 dB | −1.1 dB | −0.9 dB | −1.8 dB |
