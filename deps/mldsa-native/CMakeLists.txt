cmake_minimum_required(VERSION 3.28...3.30)

add_library(mldsa-native OBJECT)
add_library(OBS::mldsa-native ALIAS mldsa-native)

target_sources(mldsa-native PRIVATE mldsa/mldsa_native.c PUBLIC mldsa/mldsa_native.h obs_mldsa_config.h)

target_include_directories(mldsa-native PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/mldsa")

target_compile_definitions(mldsa-native PUBLIC "MLD_CONFIG_FILE=\"obs_mldsa_config.h\"")

set_target_properties(mldsa-native PROPERTIES FOLDER deps POSITION_INDEPENDENT_CODE TRUE)
