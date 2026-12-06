# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.22)
project(UmintaGenesisProof LANGUAGES C CXX ASM)
include(FetchContent)
include(../../../core/cmake/XnuvaModulePins.cmake)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
# No native wallet, node, GUI, or other donor dependencies in this offline tool.
# Do not change native feature flags to execute this isolated target.
set(BUILD_TESTING OFF CACHE BOOL "No repeated module test campaigns" FORCE)
FetchContent_Declare(xnuva_shared_randomx_foundation
  GIT_REPOSITORY https://github.com/Xnuva-Blockchain-Project/Xnuva-RandomX-Engine.git
  GIT_TAG ${XNUVA_RANDOMX_REVISION}
  GIT_SHALLOW FALSE)
FetchContent_MakeAvailable(xnuva_shared_randomx_foundation)
if(NOT TARGET xnuva::randomx_foundation)
  message(FATAL_ERROR "Pinned RandomX engine missing")
endif()
add_executable(uminta-genesis-proof genesis_proof.cpp)
target_compile_features(uminta-genesis-proof PRIVATE cxx_std_20)
target_link_libraries(uminta-genesis-proof PRIVATE xnuva::randomx_foundation OpenSSL::Crypto)
