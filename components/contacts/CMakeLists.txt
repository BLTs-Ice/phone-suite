cmake_minimum_required(VERSION 3.21)
project(contacts LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB contacts_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM contacts_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(contacts_core STATIC ${contacts_sources})
target_include_directories(contacts_core PUBLIC src)
target_link_libraries(contacts_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(contacts_core PUBLIC -Wall -Wextra)

add_executable(contacts src/main.cpp src/resources.qrc)
target_link_libraries(contacts PRIVATE contacts_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(contacts_tests tests/contacts_tests.cpp src/resources.qrc)
target_link_libraries(contacts_tests PRIVATE contacts_core Qt6::Test)
add_test(NAME contacts_tests COMMAND contacts_tests)
set_tests_properties(contacts_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PHONE_COUNTRY_CODE=90")

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS contacts RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# A launcher runs Exec with the session's PATH, which has /usr/bin but not
# ~/.local/bin: anywhere but /usr the entry names the binary by its full path.
file(READ share/contacts.desktop contacts_desktop)
if(NOT CMAKE_INSTALL_PREFIX STREQUAL "/usr")
  string(REGEX REPLACE "\nExec=contacts" "\nExec=${CMAKE_INSTALL_FULL_BINDIR}/contacts" contacts_desktop "${contacts_desktop}")
endif()
file(WRITE ${CMAKE_BINARY_DIR}/contacts.desktop "${contacts_desktop}")
install(FILES ${CMAKE_BINARY_DIR}/contacts.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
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
install(FILES share/contacts.svg.tpl share/contacts.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/contacts/icons)
option(OMARCHY_ICON_SETS "Include the Omarchy A system icon templates" OFF)
if(OMARCHY_ICON_SETS)
  foreach(icon_set IN ITEMS papercraft arcade)
    install(FILES share/${PROJECT_NAME}.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/${icon_set})
  endforeach()
endif()
# Match the D211 compositor when a contact is opened over D-Bus.
option(CONTACTS_DBUS_SOFTWARE "Use the software Qt Quick backend for the D-Bus window" OFF)
set(CONTACTS_DBUS_EXEC "${CMAKE_INSTALL_FULL_BINDIR}/contacts")
if(CONTACTS_DBUS_SOFTWARE)
  set(CONTACTS_DBUS_EXEC "/usr/bin/env QT_QUICK_BACKEND=software ${CONTACTS_DBUS_EXEC}")
endif()
configure_file(share/org.omarchy.ContactsApp.service ${CMAKE_BINARY_DIR}/org.omarchy.ContactsApp.service @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/org.omarchy.ContactsApp.service DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/contacts)
