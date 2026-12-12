cmake_minimum_required(VERSION 3.21)
project(messages LANGUAGES CXX)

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
file(GLOB messages_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM messages_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(messages_core STATIC ${messages_sources})
target_include_directories(messages_core PUBLIC src)
target_link_libraries(messages_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Sql)
target_compile_options(messages_core PUBLIC -Wall -Wextra)

add_executable(messages src/main.cpp src/resources.qrc)
target_link_libraries(messages PRIVATE messages_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(messages_tests tests/messages_tests.cpp src/resources.qrc)
target_link_libraries(messages_tests PRIVATE messages_core Qt6::Test)
add_test(NAME messages_tests COMMAND messages_tests)
set_tests_properties(messages_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PHONE_COUNTRY_CODE=90")

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS messages RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# A launcher runs Exec with the session's PATH, which has /usr/bin but not
# ~/.local/bin: anywhere but /usr the entry names the binary by its full path.
file(READ share/messages.desktop messages_desktop)
if(NOT CMAKE_INSTALL_PREFIX STREQUAL "/usr")
  string(REGEX REPLACE "\nExec=messages" "\nExec=${CMAKE_INSTALL_FULL_BINDIR}/messages" messages_desktop "${messages_desktop}")
endif()
file(WRITE ${CMAKE_BINARY_DIR}/messages.desktop "${messages_desktop}")
install(FILES ${CMAKE_BINARY_DIR}/messages.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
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
install(FILES share/messages.svg.tpl share/messages.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/messages/icons)
option(OMARCHY_ICON_SETS "Include the Omarchy A system icon templates" OFF)
if(OMARCHY_ICON_SETS)
  foreach(icon_set IN ITEMS papercraft arcade)
    install(FILES share/${PROJECT_NAME}.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/${icon_set})
  endforeach()
endif()
# The bus starts the window when the contacts app asks for a conversation.
configure_file(share/org.omarchy.MessagesApp.service ${CMAKE_BINARY_DIR}/org.omarchy.MessagesApp.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/org.omarchy.MessagesApp.service DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/messages)
