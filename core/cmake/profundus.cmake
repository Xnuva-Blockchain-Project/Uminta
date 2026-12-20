# SPDX-License-Identifier: MIT
# Included from core/src after xnuva_core_node and xnuva_core_wallet exist.
# Reuse core secp256k1, never add another copy or override its test options.
find_package(OpenSSL 3.5 REQUIRED COMPONENTS Crypto)
set(profundus_modules "${PROJECT_SOURCE_DIR}/../programme/modules")

function(profundus_library target directory source)
  add_library(${target} STATIC "${profundus_modules}/${directory}/${source}")
  target_compile_features(${target} PUBLIC cxx_std_20)
  target_include_directories(${target} PUBLIC "${profundus_modules}/${directory}")
  target_link_libraries(${target} PRIVATE core_interface OpenSSL::Crypto)
endfunction()
profundus_library(profundus_pq_provider profundus-pq-provider provider.cpp)
profundus_library(profundus_protected_tx profundus-protected-tx protected_tx.cpp)
profundus_library(profundus_validation profundus-validation validation.cpp)
target_link_libraries(profundus_validation PUBLIC profundus_pq_provider profundus_protected_tx secp256k1)
target_sources(xnuva_core_node PRIVATE node/profundus_adapter.cpp)
target_link_libraries(xnuva_core_node PRIVATE profundus_validation)
target_compile_definitions(xnuva_core_node PRIVATE XNUVA_ENABLE_QUANTUMSHIELD=1)
if(ENABLE_WALLET)
  profundus_library(profundus_wallet_keys profundus-wallet-keys wallet_keys.cpp)
  target_link_libraries(profundus_wallet_keys PUBLIC profundus_validation)
  target_compile_definitions(xnuva_core_node PRIVATE XNUVA_QUANTUMSHIELD_WALLET_CANDIDATE=1)
  target_sources(xnuva_core_wallet PRIVATE wallet/profundus_records.cpp wallet/profundus_record_store.cpp)
  target_compile_definitions(xnuva_core_wallet PRIVATE XNUVA_NATIVE_PROTECTED_CUSTODY=1)
  # Native protected wallet code references concrete chainstate, mempool and
  # founding producer functions in core_node, even when the offline wallet
  # utility uses a null chain. Model the real static-archive dependencies:
  # core_node also contains wallet/init.cpp when wallet support is enabled.
  # Both targets are STATIC, so CMake repeats the strongly connected component
  # on executable link lines. Keep the offline utility's entry point unchanged.
  target_link_libraries(xnuva_core_wallet PRIVATE profundus_wallet_keys xnuva::pos xnuva_core_node)
  target_link_libraries(xnuva_core_node PRIVATE xnuva_core_wallet)
endif()

if(BUILD_TESTS)
  function(profundus_test target directory source lib test_name)
    add_executable(${target} "${profundus_modules}/${directory}/${source}")
    target_link_libraries(${target} PRIVATE core_interface ${lib} OpenSSL::Crypto)
    add_test(NAME ${test_name} COMMAND ${target})
  endfunction()
  profundus_test(profundus_pq_provider_tests profundus-pq-provider provider_tests.cpp profundus_pq_provider profundus.pq_provider_smoke)
  profundus_test(profundus_protected_tx_tests profundus-protected-tx protected_tx_tests.cpp profundus_protected_tx profundus.protected_tx)
  profundus_test(profundus_validation_tests profundus-validation validation_tests.cpp profundus_validation profundus.validation_candidate)
  if(ENABLE_WALLET)
    profundus_test(profundus_wallet_keys_tests profundus-wallet-keys wallet_keys_tests.cpp profundus_wallet_keys profundus.wallet_keys_candidate)
  endif()
endif()
