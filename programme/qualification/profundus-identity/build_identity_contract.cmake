# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.22)
if(NOT DEFINED CORE_SOURCE)
  message(FATAL_ERROR "Supply CORE_SOURCE")
endif()
include("${CORE_SOURCE}/cmake/XnuvaIdentity.cmake")
xnuva_read_identity("${CORE_SOURCE}/localisation/identity/uminta.json")
function(expect actual expected)
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "Expected '${expected}', got '${actual}'")
  endif()
endfunction()
expect("${XNUVA_ID_application_name}" "Uminta Core")
expect("${XNUVA_ID_ticker}" "UMTA")
expect("${XNUVA_ID_base_unit_singular}" "Prince")
expect("${XNUVA_ID_base_unit_plural}" "Princes")
expect("${XNUVA_ID_payment_uri_label}" "uminta:")
foreach(pair IN ITEMS "bitcoin|uminta" "bitcoind|umintad" "bitcoin-cli|uminta-cli" "bitcoin-qt|uminta-qt" "bitcoin-wallet|uminta-wallet" "bitcoin-tx|uminta-tx" "bitcoin-util|uminta-util" "bitcoin-node|uminta-node" "bitcoin-gui|uminta-gui" "bitcoin-chainstate|uminta-chainstate" "test_bitcoin|test_bitcoin")
  string(REPLACE "|" ";" pair "${pair}")
  list(GET pair 0 target)
  list(GET pair 1 expected)
  xnuva_binary_name("${target}" actual)
  expect("${actual}" "${expected}")
endforeach()
message(STATUS "Uminta build identity compatibility contract passed")

# Values used by generated native identity macros must match existing output.
if(NOT XNUVA_ID_project_name STREQUAL "Uminta" OR
   NOT XNUVA_ID_ticker STREQUAL "UMTA" OR
   NOT XNUVA_ID_base_unit_singular STREQUAL "Prince" OR
   NOT XNUVA_ID_base_unit_plural STREQUAL "Princes" OR
   NOT XNUVA_ID_payment_uri_label STREQUAL "uminta:")
  message(FATAL_ERROR "Uminta native identity compatibility mismatch")
endif()
