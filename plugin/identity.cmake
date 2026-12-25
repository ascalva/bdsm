# Plugin identity: PLACEHOLDERS, all in this one file (spec map B30).
#
# Hosts store these values in saved projects, presets and automation, and use them to find a
# plugin again: the names, the AU manufacturer and subtype codes (auval: aumu <subtype>
# <manufacturer>), the VST3 class IDs JUCE derives from the two four-character codes, and the
# bundle IDs. Once a build that uses them is released they can never change. They stay
# placeholders until they are chosen, before the first release; tests/plugin/test_plugin.cpp
# pins them, so a change is always deliberate.
#
# No personal names or user identifiers: the bundle IDs sit under example.org, a domain
# reserved for examples (RFC 2606).

# --- Shared by every BDSM plugin ----------------------------------------------------------
set(BDSM_PLUGIN_COMPANY_NAME "Bounded Dissipative Solver and Modeler")  # PLACEHOLDER manufacturer name
set(BDSM_PLUGIN_MANUFACTURER_CODE "Bdsm")               # PLACEHOLDER: first letter upper-case, rest lower-case (AU, GarageBand)
set(BDSM_PLUGIN_BUNDLE_ID_PREFIX "org.example.bdsm")    # PLACEHOLDER reverse-DNS prefix

# --- BDSM Piano -----------------------------------------------------------------------------
set(BDSM_PIANO_PRODUCT_NAME "BDSM Piano")               # PLACEHOLDER plugin and file name
set(BDSM_PIANO_PLUGIN_CODE "Bdpn")                      # PLACEHOLDER AU subtype: exactly one upper-case letter
set(BDSM_PIANO_BUNDLE_ID "${BDSM_PLUGIN_BUNDLE_ID_PREFIX}.piano")
