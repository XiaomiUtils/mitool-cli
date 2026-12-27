find_package(Python3 REQUIRED COMPONENTS Interpreter)
option(MITOOL_TEST_WINDOWS_CURL "Require the Windows release TLS and IDN backends" OFF)
if(MITOOL_TEST_WINDOWS_CURL)
  add_executable(windows_curl windows_curl.cc)
  target_link_libraries(windows_curl PRIVATE CURL::libcurl normaliz)
  add_test(NAME schannel_winidn COMMAND windows_curl)
endif()

add_executable(fake_adb fake_adb.cc)
set_target_properties(fake_adb PROPERTIES
  OUTPUT_NAME adb
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixtures")

add_executable(library_client library_client.cc)
target_link_libraries(library_client PRIVATE mitool_lib)
add_test(NAME library_io COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_library.py
  $<TARGET_FILE:library_client> $<TARGET_FILE_DIR:fake_adb>)

add_test(NAME cli COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_cli.py
  $<TARGET_FILE:mitool> $<TARGET_FILE_DIR:fake_adb>)
find_program(OPENSSL_CLI openssl)
if(OPENSSL_CLI)
  add_test(NAME ota COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_ota.py
    $<TARGET_FILE:mitool> $<TARGET_FILE_DIR:fake_adb> ${OPENSSL_CLI})
else()
  message(STATUS "Install the openssl CLI to run the local HTTPS fixture")
endif()
