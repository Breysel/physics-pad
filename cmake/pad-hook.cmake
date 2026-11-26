# Included at the end of Surge's top-level project() call: scripts/build.sh and CI configure Surge's
# own tree with -DCMAKE_PROJECT_Surge_INCLUDE=<this file>. The pad (cmake/pad.cmake) is included once
# Surge's whole tree is defined, so it builds as one more target on Surge's build setup and JUCE
# fork, the way Surge XT Effects does, without forking Surge's build files.
get_filename_component(PAD_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(PAD_ROOT "${PAD_ROOT}" CACHE INTERNAL "physics-pad root")
cmake_language(EVAL CODE "cmake_language(DEFER CALL include [[${PAD_ROOT}/cmake/pad.cmake]])")
