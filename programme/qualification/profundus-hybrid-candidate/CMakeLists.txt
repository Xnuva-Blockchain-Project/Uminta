# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.22)
project(ProfundusHybridCandidate LANGUAGES C CXX)
include(CTest)
include(FetchContent)
if(NOT BUILD_TESTING)
  message(FATAL_ERROR "Candidate is a test-only build")
endif()
find_package(OpenSSL 3.5 REQUIRED COMPONENTS Crypto)
set(SECP256K1_ENABLE_MODULE_EXTRAKEYS ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_SCHNORRSIG ON CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXHAUSTIVE_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_BENCHMARK OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../core/src/secp256k1" secp-lab)
FetchContent_Declare(qs_candidate
  GIT_REPOSITORY https://github.com/Xnuva-Blockchain-Project/Xnuva-QuantumShield.git
  GIT_TAG 343daac8f3507248311e9344bd7e8ca9e828a794
  GIT_SHALLOW FALSE
  SOURCE_SUBDIR lab)
FetchContent_MakeAvailable(qs_candidate)
add_executable(profundus_hybrid_candidate_tests candidate_tests.cpp)
target_compile_features(profundus_hybrid_candidate_tests PRIVATE cxx_std_20)
target_link_libraries(profundus_hybrid_candidate_tests PRIVATE secp256k1 quantumshield_openssl OpenSSL::Crypto)
add_test(NAME profundus.hybrid_candidate COMMAND profundus_hybrid_candidate_tests)
