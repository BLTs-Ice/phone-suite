# The helper alone links whisper.cpp. Neither the window nor the agent loads
# the recognizer or a model. Use a portable CPU build even on a newer ARM host.
include(FetchContent)
set(PHONE_WHISPER_ARCHIVE "$ENV{PHONE_WHISPER_ARCHIVE}" CACHE FILEPATH
    "Optional local copy of the pinned whisper.cpp source archive")
# Arch packages use the same pin for makepkg's download and verification.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS whisper.json)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/whisper.json" pin)
string(JSON source GET "${pin}" url)
string(JSON sha256 GET "${pin}" sha256)
if(PHONE_WHISPER_ARCHIVE)
  set(source "${PHONE_WHISPER_ARCHIVE}")
endif()
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(whisper_cpp
  URL "${source}"
  URL_HASH SHA256=${sha256}
  TLS_VERIFY ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(GGML_NATIVE OFF)
set(GGML_OPENMP OFF)
set(GGML_CCACHE OFF)
set(WHISPER_BUILD_EXAMPLES OFF)
set(WHISPER_BUILD_TESTS OFF)
set(WHISPER_BUILD_SERVER OFF)
set(WHISPER_CURL OFF)
FetchContent_MakeAvailable(whisper_cpp)
# One CPU backend, no tensors copied between devices. At the upstream
# default of 30 each of the five graphs reserves ~79 MiB of address space
# for cross-device input metadata, even though we never split across devices.
target_compile_definitions(ggml-base PRIVATE GGML_SCHED_MAX_SPLIT_INPUTS=4)
# Keep upstream tools, headers and install rules out of Phone packages.
set_property(DIRECTORY "${whisper_cpp_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)

add_executable(phone-transcribe main.cpp)
set_target_properties(phone-transcribe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_libraries(phone-transcribe PRIVATE whisper PkgConfig::SNDFILE Qt6::Core)
target_compile_options(phone-transcribe PRIVATE -Wall -Wextra)
# The upstream tarball includes the full Silero VAD 6.2.0 model. Use it to
# skip silence independently on each channel, without another download.
set(vad "${whisper_cpp_SOURCE_DIR}/models/for-tests-silero-v6.2.0-ggml.bin")
file(SHA256 "${vad}" vad_hash)
if(NOT vad_hash STREQUAL "2aa269b785eeb53a82983a20501ddf7c1d9c48e33ab63a41391ac6c9f7fb6987")
  message(FATAL_ERROR "Unexpected Silero VAD model")
endif()
set_source_files_properties("${vad}" PROPERTIES QT_RESOURCE_ALIAS "silero.bin")
qt_add_resources(phone-transcribe vad PREFIX "/" FILES "${vad}")
install(TARGETS phone-transcribe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
configure_file(phone-transcribe-agent "${CMAKE_BINARY_DIR}/phone-transcribe-agent" COPYONLY)
install(PROGRAMS phone-transcribe-agent DESTINATION ${CMAKE_INSTALL_BINDIR})
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME transcript_agent_tests COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_SOURCE_DIR}/tests/test_transcript_agent.py" "${CMAKE_BINARY_DIR}/phone-transcribe-agent")
install(FILES "${whisper_cpp_SOURCE_DIR}/LICENSE" DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/phone RENAME whisper.cpp)
install(FILES LICENSE.models DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/phone)
