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

# --- Shared by every PM plugin ------------------------------------------------------------
set(PM_PLUGIN_COMPANY_NAME "PM Engine")                   # PLACEHOLDER manufacturer name
set(PM_PLUGIN_MANUFACTURER_CODE "Pmen")                   # PLACEHOLDER: first letter upper-case, rest lower-case (AU, GarageBand)
set(PM_PLUGIN_BUNDLE_ID_PREFIX "org.example.pmengine")    # PLACEHOLDER reverse-DNS prefix

# --- PM Piano -------------------------------------------------------------------------------
set(PM_PIANO_PRODUCT_NAME "PM Piano")                     # PLACEHOLDER plugin and file name
set(PM_PIANO_PLUGIN_CODE "Pmpn")                          # PLACEHOLDER AU subtype: exactly one upper-case letter
set(PM_PIANO_BUNDLE_ID "${PM_PLUGIN_BUNDLE_ID_PREFIX}.pmpiano")
