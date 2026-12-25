#pragma once
// -- Tests / retune_util: a string's new tuning, designed off the audio path -------------------------------
// OBJECT:    Retuned, what a string becomes when its tension changes between two steps: its modes and its
//            boundary's stiffness. design() forms them where a test asks for the retune, set() puts them into
//            the string, from the commit hook of Cluster::set_string_commit_hook.
// INVARIANT: after design(sp, by, str) and set(str), str is as configure_cb_string would have left it at the
//            same positions with sp's tension times `by`, bit for bit; weights changed by hand stay. A
//            tension whose modes cannot be designed changes neither sp nor the string.
// ENFORCED:  build: set() is nonblocking (the tests make -Wfunction-effects an error), a design is not: that
//            is why there are two calls. test: test_quiet_keys.cpp's "quiet keys: a string that these
//            tests retune is the one its new tension builds".
// SEE:       string_modes.hpp (configure_cb_string); test_live_set.cpp and test_quiet_keys.cpp, whose keys
//            retune their strings beside a double.

#include <cstddef>
#include <utility>
#include <vector>

#include "bdsm/resonators/cb_string.hpp"
#include "bdsm/resonators/mode_design.hpp"
#include "bdsm/resonators/string_modes.hpp"

namespace bdsmtest {

/// One string's new tuning, from design() to the commit that sets it.
class Retuned {
 public:
  /// The next set() gives `str`, built from sp, sp's tension times `by`; sp keeps the new tension. False,
  /// and nothing changed, when a mode of it cannot be designed at the string's rate. Not for the audio path.
  template <class T>
  bool design(bdsm::StringPhysics& sp, double by, const bdsm::CBString<T>& str) {
    bdsm::StringPhysics next = sp;
    next.tension_n *= by;
    const double mass =
        0.5 * bdsm::string_mu(next) * next.length_m;  // of every mode (configure_string_modes)
    std::vector<bdsm::ModeCoeffs> modes(static_cast<std::size_t>(str.bank().modes()));
    int n = 0;
    for (bdsm::ModeCoeffs& c : modes) {
      ++n;
      if (bdsm::design_resonant_mode(bdsm::string_mode_freq(next, n), bdsm::string_mode_decay(next, n), mass,
                                     str.bank().fs(), c) != bdsm::Status::ok)
        return false;
    }
    sp = next;
    modes_ = std::move(modes);
    stiffness_ = sp.tension_n / sp.length_m;  // K_bb = T / L; the boundary's mass and psi know no tension
    pending_ = true;
    return true;
  }
  /// Sets what design() formed, once; nothing when it has been set.
  template <class T>
  void set(bdsm::CBString<T>& str) noexcept BDSM_NONBLOCKING {
    if (!pending_) return;
    pending_ = false;
    const bdsm::ModeCoeffs* c = modes_.data();
    for (int n = 0; n < str.bank().modes(); ++n) str.bank().set_mode(n, c[n]);
    str.set_boundary(str.boundary_mass(), stiffness_);
    (void)str.prepare();
  }

 private:
  std::vector<bdsm::ModeCoeffs> modes_;  ///< the modes at the new tension
  double stiffness_ = 0.0;               ///< T / L [N/m]
  bool pending_ = false;                 ///< formed and not yet set
};

}  // namespace bdsmtest
