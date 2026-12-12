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

add_executable(phone src/main.cpp src/resources.qrc)
target_link_libraries(phone PRIVATE phone_core)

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

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(phone_tests tests/phone_tests.cpp src/resources.qrc)
target_link_libraries(phone_tests PRIVATE phone_core Qt6::Test)
add_test(NAME phone_tests COMMAND phone_tests)
set_tests_properties(phone_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PHONE_COUNTRY_CODE=90")

add_executable(agent_tests tests/agent_tests.cpp)
target_link_libraries(agent_tests PRIVATE phone_core Qt6::Test)
add_test(NAME agent_tests COMMAND agent_tests)
set_tests_properties(agent_tests PROPERTIES ENVIRONMENT PHONE_COUNTRY_CODE=90)

add_executable(voice_tests tests/voice_tests.cpp)
target_include_directories(voice_tests PRIVATE voice)
target_link_libraries(voice_tests PRIVATE Qt6::Core Qt6::Test)
if(TARGET call_audio)
  target_compile_definitions(voice_tests PRIVATE PHONE_CALL_AUDIO)
  target_link_libraries(voice_tests PRIVATE call_audio)
  add_executable(control_tests tests/control_tests.cpp)
  target_link_libraries(control_tests PRIVATE call_audio phone_core Qt6::Test)
  add_test(NAME control_tests COMMAND dbus-run-session
    --config-file=${CMAKE_SOURCE_DIR}/tools/demo-bus.conf -- $<TARGET_FILE:control_tests>)
  # Deliberately not installed. Requires the isolated PipeWire lab.
  add_executable(modem_fixture EXCLUDE_FROM_ALL tests/modem_fixture.cpp voice/audio.cpp)
  target_compile_options(modem_fixture PRIVATE -UNDEBUG -Wall -Wextra)
  target_link_libraries(modem_fixture PRIVATE call_audio phone_core)
endif()
add_test(NAME voice_tests COMMAND voice_tests)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS phone RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES profiles/d211.json profiles/external.json DESTINATION ${CMAKE_INSTALL_DATADIR}/phone/profiles)
# A launcher runs Exec with the session's PATH, which has /usr/bin but not
# ~/.local/bin: anywhere but /usr the entry names the binary by its full path.
file(READ share/phone.desktop phone_desktop)
if(NOT CMAKE_INSTALL_PREFIX STREQUAL "/usr")
  string(REGEX REPLACE "\nExec=phone" "\nExec=${CMAKE_INSTALL_FULL_BINDIR}/phone" phone_desktop "${phone_desktop}")
endif()
file(WRITE ${CMAKE_BINARY_DIR}/phone.desktop "${phone_desktop}")
install(FILES ${CMAKE_BINARY_DIR}/phone.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# A local Omarchy install may already have a live icon link. Check at
# install time because --prefix and DESTDIR can change after configuration.
string(CONFIGURE [=[
  set(icon_dir "@CMAKE_INSTALL_DATADIR@/icons/hicolor/scalable/apps")
  cmake_path(ABSOLUTE_PATH icon_dir BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}")
  if(NOT IS_SYMLINK "$ENV{DESTDIR}${icon_dir}/@PROJECT_NAME@.svg")
    file(INSTALL DESTINATION "${icon_dir}" TYPE FILE FILES "@CMAKE_CURRENT_SOURCE_DIR@/share/@PROJECT_NAME@.svg")
  endif()
]=] install_icon @ONLY)
install(CODE "${install_icon}")
install(FILES share/phone.svg.tpl share/phone.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/phone/icons)
option(OMARCHY_ICON_SETS "Include the Omarchy A system icon templates" OFF)
if(OMARCHY_ICON_SETS)
  foreach(icon_set IN ITEMS papercraft arcade)
    install(FILES share/${PROJECT_NAME}.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/${icon_set})
  endforeach()
endif()
configure_file(share/phone-agent.service ${CMAKE_BINARY_DIR}/phone-agent.service @ONLY)
# A package puts user units in /usr/lib/systemd/user; a `--prefix ~/.local`
# install needs -DPHONE_USER_UNIT_DIR=share/systemd/user, where systemd looks.
set(PHONE_USER_UNIT_DIR "lib/systemd/user" CACHE STRING "Where the phone-agent user unit goes, under the prefix")
install(FILES ${CMAKE_BINARY_DIR}/phone-agent.service DESTINATION ${PHONE_USER_UNIT_DIR})
if(TARGET phone-voice)
  install(TARGETS phone-voice RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  configure_file(share/phone-voice.service ${CMAKE_BINARY_DIR}/phone-voice.service @ONLY)
  install(FILES ${CMAKE_BINARY_DIR}/phone-voice.service DESTINATION ${PHONE_USER_UNIT_DIR})
endif()
# The bus starts the window when the agent asks it to show an incoming call.
# On the D211, labwc uses Qt Quick's software scene graph. D-Bus activation
# does not inherit that setting and otherwise starts Mesa's software GL stack.
option(PHONE_DBUS_SOFTWARE "Use the software Qt Quick backend for the D-Bus window" OFF)
set(PHONE_DBUS_EXEC "${CMAKE_INSTALL_FULL_BINDIR}/phone")
if(PHONE_DBUS_SOFTWARE)
  set(PHONE_DBUS_EXEC "/usr/bin/env QT_QUICK_BACKEND=software ${PHONE_DBUS_EXEC}")
endif()
configure_file(share/org.omarchy.PhoneApp.service ${CMAKE_BINARY_DIR}/org.omarchy.PhoneApp.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/org.omarchy.PhoneApp.service DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/phone)
