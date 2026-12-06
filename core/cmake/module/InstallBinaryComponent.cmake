# Copyright (c) 2025-present The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

include_guard(GLOBAL)
include(GNUInstallDirs)

function(install_binary_component component)
  cmake_parse_arguments(PARSE_ARGV 1
    IC                          # prefix
    "HAS_MANPAGE;INTERNAL"      # options
    "TARGET"                    # one_value_keywords
    ""                          # multi_value_keywords
  )
  if(IC_TARGET)
    set(target_name "${IC_TARGET}")
  else()
    set(target_name "${component}")
  endif()

  # Manifest-backed executable identity; historical component names unchanged.
  xnuva_binary_name("${component}" output_name)

  if(NOT output_name STREQUAL target_name)
    set_target_properties(${target_name} PROPERTIES OUTPUT_NAME "${output_name}")
  endif()
  # A compatibility build target, not an executable alias. Existing
  # --target invocations continue to work; generator expressions must
  # use the real canonical executable target.
  if(IC_TARGET)
    add_custom_target(${component})
    add_dependencies(${component} ${target_name})
  endif()
  if(IC_INTERNAL)
    set(runtime_dest ${CMAKE_INSTALL_LIBEXECDIR})
  else()
    set(runtime_dest ${CMAKE_INSTALL_BINDIR})
  endif()
  install(TARGETS ${target_name}
    RUNTIME DESTINATION ${runtime_dest}
    COMPONENT ${component}
  )
  if(INSTALL_MAN AND IC_HAS_MANPAGE)
    set(manpage "${XNUVA_MANPAGE_DIR}/${output_name}.1")
    if(NOT EXISTS "${manpage}")
      message(FATAL_ERROR "Missing canonical manual ${manpage}; prepare and review manuals for this build or disable INSTALL_MAN. Inherited manuals are not a fallback.")
    endif()
    install(FILES "${manpage}"
      DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
      COMPONENT ${component}
    )
  endif()
endfunction()
