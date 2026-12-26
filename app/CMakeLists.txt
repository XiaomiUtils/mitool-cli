add_executable(mitool)

target_sources(mitool
  PRIVATE
    main.cc
    commands/fastboot_command.cc
    commands/find_command.cc
    commands/install_command.cc
    commands/utils_command.cc
)

target_link_libraries(mitool
  PRIVATE CLI11::CLI11
  PRIVATE mitool_lib
)

target_compile_features(mitool PUBLIC cxx_std_23)

target_compile_definitions(mitool PRIVATE MITOOL_VERSION="${PROJECT_VERSION}")
target_link_libraries(mitool PRIVATE nlohmann_json::nlohmann_json)
install(TARGETS mitool RUNTIME DESTINATION bin)
