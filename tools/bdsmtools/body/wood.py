# -- Body / Wood: how stiff wood is in its three directions, and what it loses --------------------
# OBJECT:    a kind of wood: its density, how stiff it is in each of its three directions, and how
#            much of its energy it loses; and the matrix that turns strains into stresses, for a
#            board whose grain points anywhere in its plane.
# INVARIANT: a wood whose constants no material can have is refused; turning a wood changes
#            directions only, never the energy of a strain that turns with it; the shares of the six
#            constants add up to the whole stiffness.
# ENFORCED:  runtime check: Wood(); test: tests/python/test_body_layers.py.
# SEE:       layers.py (who uses the matrices); ADR-0010 3.3 (the losses and where they come from)
#            and appendix A.
"""Wood as an elastic material.

A tree grows in rings around its middle and upward. So its wood has three directions at right
angles, and it is a different material in each:

    L   along the grain, up the trunk: by far the stiffest, spruce 10 to 15 GPa
    R   along the rings' radius: spruce 0.7 to 1 GPa
    T   along the rings: about half of R

A soundboard's panel is cut so that L and R lie in its plane and T points through it.

Strain and stress
-----------------
What a material is stretched by at a point are six numbers, three of them lengthening along the axes
and three of them shearing between them, always in this order here:

    e = (e_xx, e_yy, e_zz, g_yz, g_xz, g_xy)

(the shears as the change of a right angle). Hooke's law says how much stress s of the same six
kinds that takes, s = D e. For wood in its own directions the inverse is simple. Pulled along L it
gets longer by 1 / E_L and thinner by nu_LR / E_L and nu_LT / E_L, and each shear stands alone:

    D^-1 = |  1/E_L      -nu_LR/E_L  -nu_LT/E_L                            |
           | -nu_LR/E_L   1/E_R      -nu_RT/E_R                            |
           | -nu_LT/E_L  -nu_RT/E_R   1/E_T                                |
           |                                     1/G_RT                    |
           |                                              1/G_LT           |
           |                                                       1/G_LR  |

    E    how hard it is to stretch along a direction [Pa]
    G    how hard it is to shear between two [Pa]
    nu   Poisson's ratios: how much thinner across for how much longer along

A thin board is not squeezed through its thickness: nothing presses on its faces, so s_zz = 0, and
it takes whatever e_zz that needs. Then e_zz need not be known: striking its row and column out of
D^-1 and inverting what is left gives the matrix D for the other five.

What wood loses
---------------
Wood that is bent to and fro warms a little. For each of the six stiffnesses, E_L to G_RT, a *loss
factor* says how much of the energy in it is lost in each radian of the vibration. Along the grain
spruce loses little, across it four times as much. What a motion loses is then a mean over the six
factors, each weighted with the share of the motion's energy that hangs on it.

These shares follow from D^-1. Every entry of it is something divided by one of the six, so it is
the sum of six matrices, D^-1 = sum of S_c, and S_c gets smaller by 1% if the stiffness c grows by
1%. For D itself that means a change of

    dD / d ln c = D S_c D ,

and these six add up to D, as D (sum of S_c) D = D. So they split the energy of any strain into six
shares.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

XX, YY, ZZ, YZ, XZ, XY = range(6)  # the order of strains and stresses
STIFFNESSES = ("e_l_pa", "e_r_pa", "e_t_pa", "g_lr_pa", "g_lt_pa", "g_rt_pa")  # those that lose


@dataclass(frozen=True)
class Wood:
    """A kind of wood. Two are the same if all their numbers are."""

    name: str
    density_kg_m3: float
    e_l_pa: float  # E_L, and so on: the overview's names
    e_r_pa: float
    e_t_pa: float
    g_lr_pa: float
    g_lt_pa: float
    g_rt_pa: float
    nu_lr: float = 0.37  # thinner along R when stretched along L; usual numbers for softwood
    nu_lt: float = 0.42
    nu_rt: float = 0.47
    # The loss factor of each of the six stiffnesses, by its name. Empty: not known.
    loss: dict[str, float] = field(default_factory=dict, compare=False)

    def __post_init__(self) -> None:
        if not self.density_kg_m3 > 0.0:
            raise ValueError(f"{self.name}: a density of {self.density_kg_m3} kg/m^3")
        if not all(getattr(self, n) > 0.0 for n in STIFFNESSES):
            raise ValueError(f"{self.name}: a stiffness that is not above zero")
        # Every strain must cost energy.
        if not np.linalg.eigvalsh(self._compliance()).min() > 0.0:
            raise ValueError(f"{self.name}: no stable material has these Poisson's ratios")
        if set(self.loss) - set(STIFFNESSES):
            raise ValueError(f"{self.name}: a loss factor for {set(self.loss) - set(STIFFNESSES)}")

    def _part(self, stiffness: str) -> np.ndarray:
        """S_c of the overview [1/Pa]: all of D^-1 that is divided by one of the STIFFNESSES."""
        s = np.zeros((6, 6))
        if stiffness == "e_l_pa":
            s[XX, XX] = 1.0
            s[XX, YY] = s[YY, XX] = -self.nu_lr
            s[XX, ZZ] = s[ZZ, XX] = -self.nu_lt
        elif stiffness == "e_r_pa":
            s[YY, YY] = 1.0
            s[YY, ZZ] = s[ZZ, YY] = -self.nu_rt
        else:
            place = {"e_t_pa": ZZ, "g_lr_pa": XY, "g_lt_pa": XZ, "g_rt_pa": YZ}[stiffness]
            s[place, place] = 1.0
        return s / getattr(self, stiffness)

    def _compliance(self) -> np.ndarray:
        """D^-1 of the overview [1/Pa]."""
        return sum(self._part(c) for c in STIFFNESSES)

    def stiffness(self, thin: bool = False) -> np.ndarray:
        """D of the overview [Pa], (6, 6), with L along x, R along y and T along z. For a thin board
        nothing presses on its faces, and row and column zz are zero."""
        known = np.ix_(*[[i for i in range(6) if not (thin and i == ZZ)]] * 2)
        d = np.zeros((6, 6))
        d[known] = np.linalg.inv(self._compliance()[known])
        return d

    def share(self, stiffness: str, thin: bool = False) -> np.ndarray:
        """How much of D hangs on one of the STIFFNESSES: dD / d ln c of the overview [Pa]."""
        d = self.stiffness(thin)
        return d @ self._part(stiffness) @ d


def turned(stiffness: np.ndarray, angle_rad: float) -> np.ndarray:
    """The stiffness (6, 6) of a material that is turned in the x-y plane, so that what pointed
    along x points along (cos, sin) of the angle.

    A strain in the board's axes is first written in the wood's, e' = Q e. The energy e'^T D e' is
    the same in both, so the turned matrix is Q^T D Q."""
    c, s = math.cos(angle_rad), math.sin(angle_rad)
    q = np.zeros((6, 6))
    q[XX, XX], q[XX, YY], q[XX, XY] = c * c, s * s, c * s
    q[YY, XX], q[YY, YY], q[YY, XY] = s * s, c * c, -c * s
    q[ZZ, ZZ] = 1.0
    q[YZ, YZ], q[YZ, XZ] = c, -s
    q[XZ, YZ], q[XZ, XZ] = s, c
    q[XY, XX], q[XY, YY], q[XY, XY] = -2.0 * c * s, 2.0 * c * s, c * c - s * s
    return q.T @ stiffness @ q
