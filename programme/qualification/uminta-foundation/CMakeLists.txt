cmake_minimum_required(VERSION 3.16)
project(UmintaFoundingQualification LANGUAGES CXX)
enable_testing()
add_executable(uminta_founding_emission_tests founding_emission_tests.cpp)
target_compile_features(uminta_founding_emission_tests PRIVATE cxx_std_20)
target_include_directories(uminta_founding_emission_tests PRIVATE ../../../core/src)
add_test(NAME uminta.founding_emission COMMAND uminta_founding_emission_tests)

add_test(NAME uminta.build_identity COMMAND ${CMAKE_COMMAND} -DCORE_SOURCE=${CMAKE_CURRENT_SOURCE_DIR}/../../../core -P ${CMAKE_CURRENT_SOURCE_DIR}/../profundus-identity/build_identity_contract.cmake)
