cmake_minimum_required(VERSION 3.21)
project(phone LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Sql Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB phone_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
add_library(phone_modem STATIC src/modem/modem.h src/modem/cellularlink.cpp src/modem/endpoints.cpp)
target_include_directories(phone_modem PUBLIC src)
target_link_libraries(phone_modem PUBLIC Qt6::Core Qt6::Network)
target_compile_options(phone_modem PRIVATE -Wall -Wextra)
list(REMOVE_ITEM phone_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(phone_core STATIC ${phone_sources})
target_include_directories(phone_core PUBLIC src)
target_link_libraries(phone_core PUBLIC phone_modem
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Sql)
target_compile_options(phone_core PUBLIC -Wall -Wextra)

# Link the numbering data into the phone only. A single release serves both
# stable and Edge, even when their system protobuf versions differ.
find_program(CARGO_EXECUTABLE cargo REQUIRED)
set(numbering_dir "${CMAKE_CURRENT_SOURCE_DIR}/numbering")
set(cargo_dir "${CMAKE_CURRENT_BINARY_DIR}/numbering")
set(numbering_target "")
if(CMAKE_CROSSCOMPILING)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^armv7")
    set(default_rust_target armv7-unknown-linux-gnueabihf)
  elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    set(default_rust_target aarch64-unknown-linux-gnu)
  endif()
  set(PHONE_RUST_TARGET "${default_rust_target}" CACHE STRING "Target triple for the numbering library")
  if(NOT PHONE_RUST_TARGET)
    message(FATAL_ERROR "Set PHONE_RUST_TARGET for this cross build")
  endif()
  set(numbering_target --target "${PHONE_RUST_TARGET}")
  set(numbering_subdir "${PHONE_RUST_TARGET}/")
endif()
set(numbering_lib "${cargo_dir}/${numbering_subdir}release/libphone_numbering.a")
add_custom_command(OUTPUT "${numbering_lib}"
  COMMAND "${CARGO_EXECUTABLE}" build --locked --release --target-dir "${cargo_dir}" ${numbering_target}
  WORKING_DIRECTORY "${numbering_dir}"
  DEPENDS "${numbering_dir}/Cargo.toml" "${numbering_dir}/Cargo.lock" "${numbering_dir}/src/lib.rs"
  VERBATIM)
add_custom_target(phone_numbering DEPENDS "${numbering_lib}")
add_dependencies(phone_core phone_numbering)
target_link_libraries(phone_core PRIVATE "${numbering_lib}" ${CMAKE_DL_LIBS})

add_executable(phone src/main.cpp src/resources.qrc)
target_link_libraries(phone PRIVATE phone_core)

option(PHONE_BUILD_SMS_AGENT "Build a separate messaging service for tablets" OFF)
if(PHONE_BUILD_SMS_AGENT)
  add_executable(messages-agent tablet/main.cpp tablet/translations.qrc
    src/agent.cpp src/contactbook.cpp src/vcard.cpp src/notifier.cpp src/phonenumber.cpp
    src/radiostatus.cpp src/settingsfile.cpp src/store.cpp src/translator.cpp)
  target_compile_definitions(messages-agent PRIVATE SMS_AGENT_ONLY)
  target_compile_options(messages-agent PRIVATE -Wall -Wextra)
  target_link_libraries(messages-agent PRIVATE phone_modem Qt6::Core Qt6::Network Qt6::Gui Qt6::Sql Qt6::DBus)
  install(TARGETS messages-agent RUNTIME DESTINATION lib/phone-suite COMPONENT tablet EXCLUDE_FROM_ALL)
  install(FILES share/messages-agent.service DESTINATION lib/systemd/user COMPONENT tablet EXCLUDE_FROM_ALL)
endif()

# The D211 has a separate duplex PCM for the modem. Keep builds for other
# machines independent of the board's audio libraries.
option(PHONE_BUILD_VOICE "Build the optional D211 PCM audio adapter when dependencies are present" ON)
find_package(PkgConfig QUIET)
if(PHONE_BUILD_VOICE AND PkgConfig_FOUND)
  pkg_check_modules(VOICE QUIET IMPORTED_TARGET alsa libpulse libsystemd webrtc-audio-processing-1)
endif()
if(TARGET PkgConfig::VOICE)
  add_library(call_audio STATIC voice/callpath.cpp voice/controls.cpp voice/streams.cpp)
  target_include_directories(call_audio PUBLIC voice)
  target_link_libraries(call_audio PUBLIC PkgConfig::VOICE)
  target_compile_options(call_audio PRIVATE -Wall -Wextra)
  add_executable(phone-voice voice/main.cpp voice/audio.cpp)
  target_include_directories(phone-voice PRIVATE src)
  target_link_libraries(phone-voice PRIVATE phone_modem Qt6::DBus call_audio)
  target_compile_options(phone-voice PRIVATE -Wall -Wextra)
endif()

# Records calls and plays the recordings, in a process of its own.
if(TARGET call_audio)
  pkg_check_modules(SNDFILE QUIET IMPORTED_TARGET sndfile>=1.0.29)
endif()
if(TARGET PkgConfig::SNDFILE)
  add_library(call_recording STATIC recording/capture.cpp recording/soundfile.cpp recording/stretch.cpp recording/player.cpp)
  target_include_directories(call_recording PUBLIC recording)
  target_link_libraries(call_recording PUBLIC call_audio PkgConfig::SNDFILE)
  target_compile_options(call_recording PRIVATE -Wall -Wextra)
  add_executable(phone-recording recording/main.cpp)
  target_link_libraries(phone-recording PRIVATE call_recording)
  target_compile_options(phone-recording PRIVATE -Wall -Wextra)
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(phone_tests tests/phone_tests.cpp src/resources.qrc)
target_link_libraries(phone_tests PRIVATE phone_core Qt6::Test)
add_test(NAME phone_tests COMMAND phone_tests)
# Exercise Turkish contact and SMS fixtures while calls keep the dialled digits.
set_tests_properties(phone_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;LC_ALL=;LANG=tr_TR.UTF-8")

add_executable(agent_tests tests/agent_tests.cpp)
target_link_libraries(agent_tests PRIVATE phone_core Qt6::Test)
add_test(NAME agent_tests COMMAND agent_tests)
set_tests_properties(agent_tests PROPERTIES ENVIRONMENT "LC_ALL=;LANG=tr_TR.UTF-8")

add_executable(voice_tests tests/voice_tests.cpp)
target_include_directories(voice_tests PRIVATE voice)
target_link_libraries(voice_tests PRIVATE Qt6::Core Qt6::Test)
if(TARGET call_audio)
  target_compile_definitions(voice_tests PRIVATE PHONE_CALL_AUDIO)
  target_link_libraries(voice_tests PRIVATE call_audio)
  add_executable(control_tests tests/control_tests.cpp)
  target_link_libraries(control_tests PRIVATE call_audio phone_core Qt6::Test)
  # A test starts the app a second time.
  add_dependencies(control_tests phone)
  add_test(NAME control_tests COMMAND dbus-run-session
    --config-file=${CMAKE_SOURCE_DIR}/tools/demo-bus.conf -- ${CMAKE_CROSSCOMPILING_EMULATOR} $<TARGET_FILE:control_tests>)
  # Deliberately not installed. Requires the isolated PipeWire lab.
  add_executable(modem_fixture EXCLUDE_FROM_ALL tests/modem_fixture.cpp voice/audio.cpp)
  target_compile_options(modem_fixture PRIVATE -UNDEBUG -Wall -Wextra)
  target_link_libraries(modem_fixture PRIVATE call_audio phone_core)
endif()
if(TARGET phone-recording)
  add_executable(recording_tests tests/recording_tests.cpp)
  target_link_libraries(recording_tests PRIVATE call_recording Qt6::Core Qt6::DBus Qt6::Network Qt6::Test)
  target_compile_definitions(recording_tests PRIVATE PHONE_RECORDING="$<TARGET_FILE:phone-recording>"
    PHONE_PROGRAM="$<TARGET_FILE:phone>")
  add_dependencies(recording_tests phone-recording phone)
endif()
add_test(NAME voice_tests COMMAND voice_tests)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS phone RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES numbering/LICENSE.numbering DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/phone)
install(FILES profiles/d211.json profiles/external.json DESTINATION ${CMAKE_INSTALL_DATADIR}/phone/profiles)
# The prefix can still change with cmake --install --prefix. Generate
# the launcher and service paths together, without the staging DESTDIR.
option(PHONE_DBUS_SOFTWARE "Use the software Qt Quick backend for the D-Bus window" OFF)
set(PHONE_USER_UNIT_DIR "" CACHE STRING "Override the systemd user unit directory relative to the prefix")
set(PHONE_UNITS phone-agent)
if(TARGET phone-voice)
  install(TARGETS phone-voice RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  list(APPEND PHONE_UNITS phone-voice)
endif()
if(TARGET phone-recording)
  install(TARGETS phone-recording RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
# Adwaita and Breeze have an icon called "phone", a device, that would show up
# in place of this one.
set(PHONE_ICON org.omarchy.Phone)
configure_file(cmake/install-launchers.cmake.in install-launchers.cmake @ONLY)
install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/install-launchers.cmake")
install(FILES share/phone.svg.tpl share/phone.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/phone/icons)
option(OMARCHY_ICON_SETS "Include the Omarchy A system icon templates" OFF)
if(OMARCHY_ICON_SETS)
  foreach(icon_set IN ITEMS papercraft arcade)
    install(FILES share/phone.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/${icon_set}
      RENAME ${PHONE_ICON}.svg.tpl)
  endforeach()
endif()
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/phone)
