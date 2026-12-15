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
# The prefix can still change with cmake --install --prefix. Generate
# the launcher and service paths together, without the staging DESTDIR.
option(CONTACTS_DBUS_SOFTWARE "Use the software Qt Quick backend for the D-Bus window" OFF)
configure_file(cmake/install-launchers.cmake.in install-launchers.cmake @ONLY)
install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/install-launchers.cmake")
install(FILES share/contacts.svg.tpl share/contacts.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/contacts/icons)
option(OMARCHY_ICON_SETS "Include the Omarchy A system icon templates" OFF)
if(OMARCHY_ICON_SETS)
  foreach(icon_set IN ITEMS papercraft arcade)
    install(FILES share/${PROJECT_NAME}.svg.tpl DESTINATION ${CMAKE_INSTALL_DATADIR}/omarchy/icons/${icon_set})
  endforeach()
endif()
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/contacts)
