# The pad's plugin, defined inside Surge's own build (cmake/pad-hook.cmake includes this file once
# Surge's tree is defined). It compiles Surge XT's processor and editor into its own target, so the
# pad holds a whole Surge inside and can open Surge's own editor, with one JUCE (Surge's fork) for both.

set(PAD_SRC ${PAD_ROOT}/src)
set(PAD_BUILD_ID "local" CACHE STRING "Build label shown in the window")
set(PAD_NAME "physics pad test" CACHE STRING "Product name (working title)")

set(PAD_FORMATS VST3)
if(APPLE AND NOT CMAKE_CROSSCOMPILING)
  list(APPEND PAD_FORMATS AU)
endif()

# Live loads third-party plugins that send MIDI only as instruments: the pad is an instrument with
# MIDI in and out (pad/PRODUCT.md in Breysel/unsquare).
juce_add_plugin(physics-pad
  PRODUCT_NAME "${PAD_NAME}"
  COMPANY_NAME "Breysel"
  BUNDLE_ID "club.brumm.physics-pad-test"
  PLUGIN_MANUFACTURER_CODE Brsl
  PLUGIN_CODE PpT1
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  VST3_CATEGORIES Instrument Synth
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  COPY_PLUGIN_AFTER_BUILD FALSE
  FORMATS ${PAD_FORMATS})

# Surge XT's own processor and editor, exactly the files the Surge XT plugin compiles.
get_target_property(SXT_SOURCES surge-xt SOURCES)
set(SXT_DIR ${CMAKE_SOURCE_DIR}/src/surge-xt)
set(PAD_SXT_SOURCES "")
foreach(f ${SXT_SOURCES})
  if(NOT IS_ABSOLUTE "${f}")
    set(f "${SXT_DIR}/${f}")
  endif()
  if(f MATCHES "\\.(cpp|h)$" AND EXISTS "${f}")
    list(APPEND PAD_SXT_SOURCES "${f}")
  endif()
endforeach()
# Surge XT's processor defines the plugin's entry point; inside the pad that one is renamed away.
set_source_files_properties(${SXT_DIR}/SurgeSynthProcessor.cpp PROPERTIES
  COMPILE_DEFINITIONS "createPluginFilter=surgeXTCreatePluginFilterUnusedInPad")

# The window's web page and JUCE's own JavaScript bridge, served from memory to the web view.
set(JUCE_JS ${SURGE_JUCE_PATH}/modules/juce_gui_extra/native/javascript)
juce_add_binary_data(physics-pad-web
  NAMESPACE PadWeb
  HEADER_NAME PadWeb.h
  SOURCES ${PAD_SRC}/web/index.html ${JUCE_JS}/index.js ${JUCE_JS}/check_native_interop.js)

target_sources(physics-pad PRIVATE
  ${PAD_SXT_SOURCES}
  ${PAD_SRC}/PadProcessor.cpp
  ${PAD_SRC}/PadEditor.cpp
  ${PAD_SRC}/Chain.cpp
  ${PAD_SRC}/Bank.cpp
  ${PAD_ROOT}/shared/sampler/json.cpp
  ${PAD_ROOT}/shared/sampler/sound.cpp
  ${PAD_ROOT}/shared/sampler/sampler.cpp)

target_include_directories(physics-pad PUBLIC
  ${PAD_SRC}
  ${PAD_ROOT}/shared/sampler
  ${SXT_DIR}
  ${SXT_DIR}/gui
  ${SXT_DIR}/osc)

# surge-juce's settings, except that the pad's own window is a web view.
get_target_property(SURGE_JUCE_DEFS surge-juce INTERFACE_COMPILE_DEFINITIONS)
list(FILTER SURGE_JUCE_DEFS EXCLUDE REGEX "^JUCE_WEB_BROWSER=")
if(APPLE OR WIN32)
  set(PAD_WEB 1)
else()
  set(PAD_WEB 0) # Linux builds are for the tests; WebKitGTK is not needed there
endif()
target_compile_definitions(physics-pad PUBLIC
  ${SURGE_JUCE_DEFS}
  JUCE_WEB_BROWSER=${PAD_WEB}
  PAD_WEB=${PAD_WEB}
  PAD_BUILD_ID="${PAD_BUILD_ID}"
  $<IF:$<CONFIG:DEBUG>,BUILD_IS_DEBUG,BUILD_IS_RELEASE>=1)

target_link_libraries(physics-pad PRIVATE
  surge-common
  surge-platform
  surge-xt-binary
  physics-pad-web
  sst-filters-extras
  juce::juce_graphics
  juce::juce_gui_extra
  juce::juce_audio_utils
  juce::juce_audio_processors
  juce::juce_audio_plugin_client
  juce::juce_audio_formats
  juce::juce_osc
  juce::juce_gui_basics
  juce::juce_dsp)

# The sounds ship inside the plugin: Surge's patches (a trimmed Surge data folder) and the sampled
# sounds. scripts/stage-sounds.py fills sounds/ from the repo; each format's bundle gets a copy.
set(PAD_RESOURCES ${PAD_ROOT}/sounds)
foreach(fmt ${PAD_FORMATS})
  if(TARGET physics-pad_${fmt})
    if(fmt STREQUAL "AU")
      set(ext component)
    else()
      string(TOLOWER ${fmt} ext)
    endif()
    set(res "${CMAKE_BINARY_DIR}/physics-pad_artefacts/$<CONFIG>/${fmt}/${PAD_NAME}.${ext}/Contents/Resources")
    add_custom_command(TARGET physics-pad_${fmt} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "${res}"
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${PAD_RESOURCES}" "${res}/sounds"
      VERBATIM)
  endif()
endforeach()

# Tests: no host, no sound card. They run the real plugin code against the repo's sounds folder.
add_executable(pad-tests ${PAD_ROOT}/tests/PadTests.cpp)
target_link_libraries(pad-tests PRIVATE physics-pad surge-common surge-xt-binary juce::juce_audio_utils juce::juce_gui_extra)
target_compile_definitions(pad-tests PRIVATE PAD_SOUNDS_DIR="${PAD_RESOURCES}")
if(NOT MSVC)
  target_compile_options(pad-tests PRIVATE -g)
endif()
enable_testing()
add_test(NAME pad-tests COMMAND pad-tests)
