# Post-build: links <exe dir>/game to the disc files, so a development build
# finds them the same way a packaged one does (a game folder next to the exe).
# A junction rather than a symlink: it needs no administrator rights.
#   cmake -DLINK=<exe dir>/game -DTARGET=<game files> -P link_game.cmake
if(EXISTS "${LINK}")
    return()
endif()
if(NOT EXISTS "${TARGET}/default.xbe")
    message(WARNING "NARC game files not found at ${TARGET}; set NARC_GAME_FILES")
    return()
endif()
file(TO_NATIVE_PATH "${LINK}" link)
file(TO_NATIVE_PATH "${TARGET}" target)
execute_process(COMMAND cmd /c mklink /J "${link}" "${target}" OUTPUT_QUIET RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(WARNING "could not link ${link} to ${target}")
endif()
