add_library(mitool_lib STATIC)

target_sources(mitool_lib
  PUBLIC FILE_SET mitool_public_modules TYPE CXX_MODULES
  FILES
    mitool/core/error.ixx
    mitool/core/types.ixx

    mitool/services/events.ixx
    mitool/services/tools.ixx
    mitool/services/process.ixx
    mitool/services/xiaomi.ixx
    mitool/services/adb.ixx
    mitool/services/firmware_service.ixx
    mitool/services/install_service.ixx

    mitool/utils/hash_verifier.ixx
    mitool/utils/version_parser.ixx

  PRIVATE
    mitool/services/tools.cc
    mitool/services/process.cc
    mitool/services/xiaomi.cc
    mitool/services/adb.cc
    mitool/services/firmware_service.cc
    mitool/services/install_service.cc

    mitool/utils/hash_verifier.cc
    mitool/utils/version_parser.cc
)

target_link_libraries(mitool_lib
  PRIVATE OpenSSL::Crypto
  PRIVATE CURL::libcurl
  PRIVATE nlohmann_json::nlohmann_json
  PRIVATE LibArchive::LibArchive
  PRIVATE ${MITOOL_UV})

target_compile_features(mitool_lib PUBLIC cxx_std_23)

if(WIN32)
  target_compile_definitions(mitool_lib PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  # ConanCenter does not propagate WinIDN's IdnToAscii/IdnToUnicode library.
  target_link_libraries(mitool_lib PRIVATE ws2_32 normaliz)
endif()
