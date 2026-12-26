find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(fake_adb fake_adb.cc)
set_target_properties(fake_adb PROPERTIES
  OUTPUT_NAME adb
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixtures")

add_test(NAME cli COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_cli.py
  $<TARGET_FILE:mitool> $<TARGET_FILE_DIR:fake_adb>)
find_program(OPENSSL_CLI openssl)
if(OPENSSL_CLI)
  add_test(NAME ota COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_ota.py
    $<TARGET_FILE:mitool> $<TARGET_FILE_DIR:fake_adb> ${OPENSSL_CLI})
else()
  message(STATUS "Install the openssl CLI to run the local HTTPS fixture")
endif()
