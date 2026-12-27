# The folder of the user's disc, checked before anything is built from it.
if("${NGB_DISC_ROOT}" MATCHES "^~")
    message(FATAL_ERROR "The shell leaves the ~ in ${NGB_DISC_ROOT} as it is. "
        "Give NGB_DISC_ROOT the full path of the extracted disc.")
endif()
set(NGB_DISC_ROOT "" CACHE PATH "Root of the user's extracted disc for local checks")
if(NGB_DISC_ROOT AND NOT EXISTS "${NGB_DISC_ROOT}/default.xbe")
    message(FATAL_ERROR "There is no default.xbe in ${NGB_DISC_ROOT}. "
        "Give NGB_DISC_ROOT the full path of the extracted disc.")
endif()
