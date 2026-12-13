cmake_minimum_required(VERSION 3.20)

project(kde-setting VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)

# Plasma looks for KCMs under the Qt 6 plugin directory. KDEInstallDirs does not
# always add the qt6 suffix on Debian-style multiarch layouts, so pin it here.
set(KDE_INSTALL_QTPLUGINDIR "${CMAKE_INSTALL_LIBDIR}/qt6/plugins" CACHE PATH
    "Qt 6 plugin install directory" FORCE)
set(KDE_INSTALL_PLUGINDIR "${KDE_INSTALL_QTPLUGINDIR}" CACHE PATH
    "KDE plugin install directory" FORCE)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets DBus Test)
find_package(KF6 REQUIRED COMPONENTS CoreAddons I18n KCMUtils WidgetsAddons)

include(FetchContent)
FetchContent_Declare(
  tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(tomlplusplus)

find_program(MSGFMT_EXECUTABLE msgfmt)
if(NOT MSGFMT_EXECUTABLE)
  message(FATAL_ERROR "msgfmt is required to build the translations.")
endif()

set(SMOOTH_SCROLL_SETTINGS_SOURCES
  src/config_document.cpp
  src/config_writer.cpp
  src/config_page.cpp
  src/key_code.cpp
  src/key_binding_edit.cpp
  src/instant_scroll.cpp
  src/service_page.cpp
  src/secondary_text.cpp
  src/scroll_simulation.cpp
  src/scroll_chart.cpp
  src/scroll_report.cpp
  src/live_scroll.cpp
  resources.qrc
)

add_library(smooth_scroll_settings STATIC ${SMOOTH_SCROLL_SETTINGS_SOURCES})
target_include_directories(smooth_scroll_settings PUBLIC
  src
  ${CMAKE_CURRENT_SOURCE_DIR}/../../include
)
target_link_libraries(smooth_scroll_settings
  PRIVATE tomlplusplus::tomlplusplus
  PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::DBus
    KF6::I18n
)
set(SMOOTH_SCROLL_CONFIG_HELPER_PATH "${KDE_INSTALL_FULL_LIBEXECDIR}/smooth-scroll-config-helper")

target_compile_definitions(smooth_scroll_settings PRIVATE
  SMOOTH_SCROLL_CONFIG_HELPER="${SMOOTH_SCROLL_CONFIG_HELPER_PATH}"
)

add_executable(smooth_scroll_config_helper
  src/config_helper.cpp
  src/config_writer.cpp
)
target_include_directories(smooth_scroll_config_helper PRIVATE src)
target_link_libraries(smooth_scroll_config_helper PRIVATE Qt6::Core tomlplusplus::tomlplusplus)
set_target_properties(smooth_scroll_config_helper PROPERTIES OUTPUT_NAME smooth-scroll-config-helper)
install(TARGETS smooth_scroll_config_helper DESTINATION ${KDE_INSTALL_LIBEXECDIR})

# Scope pkexec to the helper through an application-specific PolicyKit action instead
# of the generic org.freedesktop.policykit.exec default.
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/polkit/com.smooth-scroll.config-helper.policy.in"
  "${CMAKE_CURRENT_BINARY_DIR}/com.smooth-scroll.config-helper.policy"
  @ONLY
)
install(
  FILES "${CMAKE_CURRENT_BINARY_DIR}/com.smooth-scroll.config-helper.policy"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions"
)

add_library(kcm_smooth_scroll MODULE
  src/kcm_smooth_scroll.cpp
  src/kcm_smooth_scroll.json
)
target_link_libraries(kcm_smooth_scroll PRIVATE
  smooth_scroll_settings
  KF6::KCMUtils
  KF6::WidgetsAddons
)
install(TARGETS kcm_smooth_scroll DESTINATION ${KDE_INSTALL_PLUGINDIR}/plasma/kcms/systemsettings)

set(TRANSLATION_DOMAIN smooth-scroll-settings)
set(PO_FILE ${CMAKE_CURRENT_SOURCE_DIR}/po/zh_CN/${TRANSLATION_DOMAIN}.po)
set(MO_FILE ${CMAKE_CURRENT_BINARY_DIR}/locale/zh_CN/LC_MESSAGES/${TRANSLATION_DOMAIN}.mo)
if(EXISTS ${PO_FILE})
  add_custom_command(
    OUTPUT ${MO_FILE}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/locale/zh_CN/LC_MESSAGES
    COMMAND ${MSGFMT_EXECUTABLE} --check -o ${MO_FILE} ${PO_FILE}
    DEPENDS ${PO_FILE}
    VERBATIM
  )
  add_custom_target(smooth_scroll_settings_translations ALL DEPENDS ${MO_FILE})
  add_dependencies(smooth_scroll_settings smooth_scroll_settings_translations)
  install(FILES ${MO_FILE} DESTINATION ${KDE_INSTALL_LOCALEDIR}/zh_CN/LC_MESSAGES)
endif()

option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
  enable_testing()

  add_executable(test_config_document tests/config_document_test.cpp)
  target_link_libraries(test_config_document PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME config_document COMMAND test_config_document)

  add_executable(test_secondary_text tests/secondary_text_test.cpp)
  target_link_libraries(test_secondary_text PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME secondary_text COMMAND test_secondary_text)

  add_executable(test_live_scroll tests/live_scroll_test.cpp)
  target_link_libraries(test_live_scroll PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME live_scroll COMMAND test_live_scroll)
  set_tests_properties(live_scroll PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_instant_scroll tests/instant_scroll_test.cpp)
  target_link_libraries(test_instant_scroll PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME instant_scroll COMMAND test_instant_scroll)

  add_executable(test_config_page tests/config_page_test.cpp)
  target_link_libraries(test_config_page PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME config_page COMMAND test_config_page)
  set_tests_properties(config_page PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;XDG_DATA_DIRS=${CMAKE_CURRENT_BINARY_DIR}:$ENV{XDG_DATA_DIRS}")

  add_executable(test_scroll_simulation tests/scroll_simulation_test.cpp)
  target_link_libraries(test_scroll_simulation PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME scroll_simulation COMMAND test_scroll_simulation)

  add_executable(test_scroll_report tests/scroll_report_test.cpp)
  target_link_libraries(test_scroll_report PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME scroll_report COMMAND test_scroll_report)
  set_tests_properties(scroll_report PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_service_page tests/service_page_test.cpp)
  target_link_libraries(test_service_page PRIVATE smooth_scroll_settings Qt6::Test)
  add_test(NAME service_page COMMAND test_service_page)
  set_tests_properties(service_page PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_executable(test_service_state tests/service_state_test.cpp)
  target_link_libraries(test_service_state PRIVATE Qt6::Core Qt6::Test)
  target_include_directories(test_service_state PRIVATE src)
  add_test(NAME service_state COMMAND test_service_state)

  add_executable(test_config_helper tests/config_helper_test.cpp)
  target_link_libraries(test_config_helper PRIVATE Qt6::Core Qt6::Test)
  add_test(NAME config_helper COMMAND test_config_helper $<TARGET_FILE:smooth_scroll_config_helper>)

  add_executable(test_kcm_metadata tests/kcm_metadata_test.cpp)
  target_link_libraries(test_kcm_metadata PRIVATE Qt6::Core Qt6::Test)
  target_compile_definitions(test_kcm_metadata PRIVATE
    KCM_JSON_PATH="${CMAKE_CURRENT_SOURCE_DIR}/src/kcm_smooth_scroll.json")
  add_test(NAME kcm_metadata COMMAND test_kcm_metadata)
endif()
