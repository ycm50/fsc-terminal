# Fills in the installer .rc template: substitutes icon and payload paths.
if(NOT FSC_ICON)
  message(FATAL_ERROR "make_rc.cmake needs FSC_ICON")
endif()
file(READ "${INPUT}" template)
string(REPLACE "@FSC_ICON@" "${FSC_ICON}" template "${template}")
string(REPLACE "@FSC_PAYLOAD@" "${FSC_PAYLOAD}" template "${template}")
file(WRITE "${OUTPUT}" "${template}")
