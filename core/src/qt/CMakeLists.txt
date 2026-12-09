# Copyright (c) 2023-present The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or https://opensource.org/license/mit/.

if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
  set(CMAKE_OBJCXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
  set(CMAKE_OBJCXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
  set(CMAKE_OBJCXX_FLAGS_MINSIZEREL "${CMAKE_CXX_FLAGS_MINSIZEREL}")
  string(APPEND CMAKE_OBJCXX_COMPILE_OBJECT " ${APPEND_CPPFLAGS} ${APPEND_CXXFLAGS}")
endif()

get_target_property(qt_lib_type Qt6::Core TYPE)

function(import_plugins target)
  if(qt_lib_type STREQUAL "STATIC_LIBRARY")
    set(plugins Qt6::QMinimalIntegrationPlugin)
    if(CMAKE_SYSTEM_NAME MATCHES "^(Linux|FreeBSD)$")
      list(APPEND plugins Qt6::QXcbIntegrationPlugin)
    elseif(WIN32)
      list(APPEND plugins Qt6::QWindowsIntegrationPlugin Qt6::QModernWindowsStylePlugin)
    elseif(APPLE)
      list(APPEND plugins Qt6::QCocoaIntegrationPlugin Qt6::QMacStylePlugin)
    endif()
    qt6_import_plugins(${target}
      INCLUDE ${plugins}
      EXCLUDE_BY_TYPE
        accessiblebridge
        platforms
        platforms_darwin
        xcbglintegrations
        platformthemes
        platforminputcontexts
        generic
        iconengines
        imageformats
        egldeviceintegrations
        styles
        networkaccess
        networkinformation
        tls
    )
  endif()
endfunction()

# For Qt-specific commands and variables, please consult:
#  - https://cmake.org/cmake/help/latest/manual/cmake-qt.7.html
#  - https://doc.qt.io/qt-5/cmake-manual.html

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOMOC_MOC_OPTIONS "-p${CMAKE_CURRENT_SOURCE_DIR}")
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOUIC_SEARCH_PATHS forms)

set(CMAKE_AUTORCC OFF)
option(
  XNUVA_SHARED_LOCALISATION
  "Use the pinned independent XNUVA localisation module"
  ON
)

qt6_add_resources(BITCOIN_QRC bitcoin.qrc)

set(BITCOIN_LOCALE_QRC)

if(NOT XNUVA_SHARED_LOCALISATION)
  configure_file(bitcoin_locale.qrc bitcoin_locale.qrc USE_SOURCE_PERMISSIONS COPYONLY)
  qt6_add_resources(BITCOIN_LOCALE_QRC ${CMAKE_CURRENT_BINARY_DIR}/bitcoin_locale.qrc)
endif()
# See: https://bugreports.qt.io/browse/QTBUG-141858.
get_target_property(warn_flags warn_interface INTERFACE_COMPILE_OPTIONS)
if("-Wtrailing-whitespace=any" IN_LIST warn_flags)
  set_source_files_properties(${BITCOIN_QRC} ${BITCOIN_LOCALE_QRC} PROPERTIES COMPILE_OPTIONS -Wno-trailing-whitespace)
endif()
unset(warn_flags)

# The xnuva_core_gui sources have to include headers in
# order to parse them to collect translatable strings.
add_library(xnuva_core_gui STATIC EXCLUDE_FROM_ALL
  bantablemodel.cpp
  bantablemodel.h
  wallet_application.cpp
  wallet_application.h
  address_validator.cpp
  address_validator.h
  amount_field.cpp
  amount_field.h
  wallet_window.cpp
  wallet_window.h
  currency_units.cpp
  currency_units.h
  clientmodel.cpp
  clientmodel.h
  csvmodelwriter.cpp
  csvmodelwriter.h
  freespacechecker.cpp
  freespacechecker.h
  guiutil.cpp
  guiutil.h
  initexecutor.cpp
  initexecutor.h
  intro.cpp
  intro.h
  $<$<PLATFORM_ID:Darwin>:macdockiconhandler.h>
  $<$<PLATFORM_ID:Darwin>:macdockiconhandler.mm>
  $<$<PLATFORM_ID:Darwin>:macnotificationhandler.h>
  $<$<PLATFORM_ID:Darwin>:macnotificationhandler.mm>
  $<$<PLATFORM_ID:Darwin>:macos_appnap.h>
  $<$<PLATFORM_ID:Darwin>:macos_appnap.mm>
  modaloverlay.cpp
  modaloverlay.h
  networkstyle.cpp
  networkstyle.h
  notificator.cpp
  notificator.h
  optionsdialog.cpp
  optionsdialog.h
  optionsmodel.cpp
  optionsmodel.h
  peertablemodel.cpp
  peertablemodel.h
  peertablesortproxy.cpp
  peertablesortproxy.h
  platformstyle.cpp
  platformstyle.h
  qvalidatedlineedit.cpp
  qvalidatedlineedit.h
  qvaluecombobox.cpp
  qvaluecombobox.h
  rpcconsole.cpp
  rpcconsole.h
  splashscreen.cpp
  splashscreen.h
  trafficgraphwidget.cpp
  trafficgraphwidget.h
  utilitydialog.cpp
  utilitydialog.h
  $<$<PLATFORM_ID:Windows>:winshutdownmonitor.cpp>
  $<$<PLATFORM_ID:Windows>:winshutdownmonitor.h>
  ${BITCOIN_QRC}
  ${BITCOIN_LOCALE_QRC}
)
add_library(xnuva::core_gui ALIAS xnuva_core_gui)
add_library(bitcoinqt ALIAS xnuva_core_gui)
if(XNUVA_LEGACY_ARCHIVE_NAMES)
  set_target_properties(xnuva_core_gui PROPERTIES OUTPUT_NAME bitcoinqt)
endif()
target_compile_definitions(xnuva_core_gui
  PUBLIC
    QT_NO_KEYWORDS
    QT_USE_QSTRINGBUILDER
)
target_include_directories(xnuva_core_gui
  PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/src>
)
set_property(SOURCE macnotificationhandler.mm
  # Ignore warnings "'NSUserNotificationCenter' is deprecated: first deprecated in macOS 11.0".
  APPEND PROPERTY COMPILE_OPTIONS -Wno-deprecated-declarations
)
target_link_libraries(xnuva_core_gui
  PUBLIC
    Qt6::Widgets
  PRIVATE
    core_interface
    xnuva_core_cli
    leveldb
    Boost::headers
    $<TARGET_NAME_IF_EXISTS:QRencode::QRencode>
    $<$<PLATFORM_ID:Darwin>:-framework\ AppKit>
    $<$<CXX_COMPILER_ID:MSVC>:shlwapi>
)

if(ENABLE_WALLET)
  target_sources(xnuva_core_gui
    PRIVATE
      addressbookpage.cpp
      addressbookpage.h
      addresstablemodel.cpp
      addresstablemodel.h
      askpassphrasedialog.cpp
      askpassphrasedialog.h
      coincontroldialog.cpp
      coincontroldialog.h
      coincontroltreewidget.cpp
      coincontroltreewidget.h
      createwalletdialog.cpp
      createwalletdialog.h
      editaddressdialog.cpp
      editaddressdialog.h
      openuridialog.cpp
      openuridialog.h
      overviewpage.cpp
      overviewpage.h
      paymentserver.cpp
      paymentserver.h
      psbtoperationsdialog.cpp
      psbtoperationsdialog.h
      qrimagewidget.cpp
      qrimagewidget.h
      receivecoinsdialog.cpp
      receivecoinsdialog.h
      receiverequestdialog.cpp
      receiverequestdialog.h
      recentrequeststablemodel.cpp
      recentrequeststablemodel.h
      sendcoinsdialog.cpp
      sendcoinsdialog.h
      sendcoinsentry.cpp
      sendcoinsentry.h
      signverifymessagedialog.cpp
      signverifymessagedialog.h
      transactiondesc.cpp
      transactiondesc.h
      transactiondescdialog.cpp
      transactiondescdialog.h
      transactionfilterproxy.cpp
      transactionfilterproxy.h
      transactionoverviewwidget.cpp
      transactionoverviewwidget.h
      transactionrecord.cpp
      transactionrecord.h
      transactiontablemodel.cpp
      transactiontablemodel.h
      transactionview.cpp
      transactionview.h
      walletcontroller.cpp
      walletcontroller.h
      walletframe.cpp
      walletframe.h
      walletmodel.cpp
      walletmodel.h
      walletmodeltransaction.cpp
      walletmodeltransaction.h
      walletview.cpp
      walletview.h
  )
  target_link_libraries(xnuva_core_gui
    PRIVATE
      xnuva_core_wallet
      Qt6::Network
  )
endif()

if(XNUVA_NATIVE_CPU_MINING AND ENABLE_WALLET)
  set(XNUVA_WALLET_GUI_MODULE "${PROJECT_SOURCE_DIR}/../modules/wallet-gui")
  if(NOT EXISTS "${XNUVA_WALLET_GUI_MODULE}/cmake/XnuvaWalletGui.cmake")
    message(FATAL_ERROR "Pinned Wallet-GUI dependency unavailable. Initialise Git submodules.")
  endif()
  include("${XNUVA_WALLET_GUI_MODULE}/cmake/XnuvaWalletGui.cmake")
  xnuva_add_wallet_gui(xnuva_core_gui)
  target_sources(xnuva_core_gui PRIVATE cpuminingdialog.cpp cpuminingdialog.h stakingpage.cpp stakingpage.h)
  target_compile_definitions(xnuva_core_gui PUBLIC XNUVA_NATIVE_CPU_MINING=1)
endif()

if(WITH_DBUS)
  target_link_libraries(xnuva_core_gui PRIVATE Qt6::DBus)
endif()

if(qt_lib_type STREQUAL "STATIC_LIBRARY")
  # We want to define static plugins to link ourselves, thus preventing
  # automatic linking against a "sane" set of default static plugins.
  qt6_import_plugins(xnuva_core_gui
    EXCLUDE_BY_TYPE
      accessiblebridge
      platforms
      platforms_darwin
      xcbglintegrations
      platformthemes
      platforminputcontexts
      generic
      iconengines
      imageformats
      egldeviceintegrations
      styles
      networkaccess
      networkinformation
      tls
  )
endif()

if(XNUVA_SHARED_LOCALISATION)

  get_filename_component(
    XNUVA_LOCALISATION_MODULE
    "${PROJECT_SOURCE_DIR}/../modules/localisation"
    ABSOLUTE
  )

  if(NOT EXISTS
      "${XNUVA_LOCALISATION_MODULE}/cmake/XnuvaLocalisation.cmake")
    message(FATAL_ERROR
      "Pinned Localisation dependency unavailable. Initialise Git submodules.")
  endif()

  include(
    "${XNUVA_LOCALISATION_MODULE}/cmake/XnuvaLocalisation.cmake"
  )

  xnuva_add_localisation(
    xnuva_core_gui
    IDENTITY
      "${XNUVA_IDENTITY_MANIFEST}"
    SOURCE_INVENTORY
      "${PROJECT_SOURCE_DIR}/localisation/source-inventory.ts"
  )

  target_compile_definitions(
    xnuva_core_gui PRIVATE XNUVA_SHARED_LOCALISATION=1
  )

else()

  add_subdirectory(locale)

endif()

add_executable(xnuva_wallet_gui
  main.cpp
  ../init/gui_monolithic.cpp
)

add_windows_resources(xnuva_wallet_gui res/bitcoin-qt-res.rc)
add_windows_application_manifest(xnuva_wallet_gui)

target_link_libraries(xnuva_wallet_gui
  core_interface
  xnuva_core_gui
  xnuva_core_node
)

import_plugins(xnuva_wallet_gui)
install_binary_component(bitcoin-qt TARGET xnuva_wallet_gui HAS_MANPAGE)
if(WIN32)
  set_target_properties(xnuva_wallet_gui PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(ENABLE_IPC)
  add_executable(xnuva_gui_ipc
    main.cpp
    ../init/gui_ipc.cpp
  )
  target_link_libraries(xnuva_gui_ipc
    core_interface
    xnuva_core_gui
    xnuva_core_node
    bitcoin_ipc
  )
  import_plugins(xnuva_gui_ipc)
  install_binary_component(bitcoin-gui TARGET xnuva_gui_ipc INTERNAL)
  if(WIN32)
    set_target_properties(xnuva_gui_ipc PROPERTIES WIN32_EXECUTABLE TRUE)
  endif()
endif()

if(BUILD_GUI_TESTS)
  add_subdirectory(test)
endif()

find_program(XGETTEXT_EXECUTABLE xgettext)
if(NOT XGETTEXT_EXECUTABLE)
  add_custom_target(translate
    COMMAND ${CMAKE_COMMAND} -E echo "Error: GNU gettext-tools not found"
  )
else()
  add_custom_target(translate COMMAND ${CMAKE_COMMAND}
    -D "PROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
    -D "COPYRIGHT_HOLDERS=${COPYRIGHT_HOLDERS}"
    -D "LCONVERT_EXECUTABLE=$<TARGET_FILE:Qt6::lconvert>"
    -D "LUPDATE_EXECUTABLE=$<TARGET_FILE:Qt6::lupdate>"
    -D "XGETTEXT_EXECUTABLE=${XGETTEXT_EXECUTABLE}"
    -P ${PROJECT_SOURCE_DIR}/share/qt/translate.cmake
  )
endif()
