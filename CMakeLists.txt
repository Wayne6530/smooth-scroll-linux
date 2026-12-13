cmake_minimum_required(VERSION 3.14)

find_package(Git)
if(GIT_FOUND)
  execute_process(
    COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE GIT_DESCRIBE
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
  )
endif()

if("${GIT_DESCRIBE}" STREQUAL "")
  set(GIT_DESCRIBE "0.0.0-unknown")
endif()

string(REGEX REPLACE "^v" "" VERSION_FULL "${GIT_DESCRIBE}")

if(VERSION_FULL MATCHES "-")
  string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" VERSION_PURE "${VERSION_FULL}")
else()
  set(VERSION_PURE ${VERSION_FULL})
endif()

project(smooth_scroll VERSION ${VERSION_PURE})

configure_file(
  "${CMAKE_SOURCE_DIR}/src/version.h.in"
  "${CMAKE_BINARY_DIR}/generated/version.h"
)

set(CMAKE_CXX_STANDARD 17)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic -fstack-protector-strong -fPIE)
  add_link_options(-pie -Wl,-z,relro -Wl,-z,now)
  if(CMAKE_BUILD_TYPE AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_compile_definitions(_FORTIFY_SOURCE=2)
  endif()
endif()

include(FetchContent)
FetchContent_Declare(
  tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(tomlplusplus)

find_package(fmt REQUIRED)
find_package(Threads REQUIRED)
find_path(UDEV_INCLUDE_DIR libudev.h)
find_library(UDEV_LIBRARY udev)
if(NOT UDEV_INCLUDE_DIR OR NOT UDEV_LIBRARY)
  message(FATAL_ERROR "libudev development files were not found")
endif()

file(GLOB SOURCES "src/*.cpp")
add_executable(smooth-scroll ${SOURCES})
target_compile_definitions(smooth-scroll PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)
target_include_directories(smooth-scroll
  PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${tomlplusplus_SOURCE_DIR}/include
    ${CMAKE_BINARY_DIR}/generated
    ${UDEV_INCLUDE_DIR}
)
target_link_libraries(smooth-scroll fmt::fmt evdev ${UDEV_LIBRARY} Threads::Threads)

include(CTest)
if(BUILD_TESTING)
  add_executable(wheel-smoother-test
    tests/wheel_smoother_test.cpp
    src/wheel_smoother.cpp
    src/mouse_movement_buffer.cpp
  )
  target_compile_definitions(wheel-smoother-test PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)
  target_include_directories(wheel-smoother-test PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(wheel-smoother-test fmt::fmt)
  add_test(NAME wheel-smoother-test COMMAND wheel-smoother-test)

  add_executable(profile-test tests/profile_test.cpp src/config.cpp src/input_device.cpp src/wheel_smoother.cpp src/mouse_movement_buffer.cpp)
  target_include_directories(profile-test PRIVATE ${CMAKE_SOURCE_DIR}/src ${tomlplusplus_SOURCE_DIR}/include)
  target_compile_definitions(profile-test PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)
  target_link_libraries(profile-test fmt::fmt evdev)
  add_test(NAME profile-test COMMAND profile-test ${CMAKE_SOURCE_DIR}/config/smooth-scroll.toml)

  add_executable(ipc-server-test
    tests/ipc_server_test.cpp
    src/ipc_server.cpp
  )
  target_include_directories(ipc-server-test
    PRIVATE
      ${CMAKE_SOURCE_DIR}/include
      ${CMAKE_SOURCE_DIR}/src
  )
  target_link_libraries(ipc-server-test fmt::fmt)
  add_test(NAME ipc-server-test COMMAND ipc-server-test)

  add_executable(session-ipc-test
    tests/session_ipc_test.cpp
    src/session.cpp
    src/device_manager.cpp
    src/input_device.cpp
    src/virtual_device.cpp
    src/ipc_server.cpp
    src/wheel_smoother.cpp
    src/mouse_movement_buffer.cpp
  )
  target_compile_definitions(session-ipc-test PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)
  target_include_directories(session-ipc-test PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/include ${UDEV_INCLUDE_DIR})
  target_link_libraries(session-ipc-test fmt::fmt evdev ${UDEV_LIBRARY} Threads::Threads)
  add_test(NAME session-ipc-test COMMAND session-ipc-test)

  add_executable(device-config-test
    tests/device_config_test.cpp
    src/config.cpp
    src/input_device.cpp
  )
  target_compile_definitions(device-config-test PRIVATE SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG)
  target_include_directories(device-config-test
    PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${tomlplusplus_SOURCE_DIR}/include
  )
  target_link_libraries(device-config-test fmt::fmt evdev)
  add_test(
    NAME device-config-test
    COMMAND device-config-test
      ${CMAKE_SOURCE_DIR}/tests/device-filter.toml
      ${CMAKE_SOURCE_DIR}/tests/automatic-discovery.toml
      ${CMAKE_SOURCE_DIR}/tests/invalid-device-filter.toml
  )


endif()

install(TARGETS smooth-scroll DESTINATION /usr/bin)
install(FILES debian/smooth-scroll.service DESTINATION /usr/lib/systemd/system)
install(DIRECTORY config/ DESTINATION /etc/smooth-scroll)

set(CPACK_PACKAGE_NAME "smooth-scroll")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_CONTACT "Wayne <759858299@qq.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A lightweight tool that transforms your mouse wheel scrolling into a fluid, natural experience.")
set(CPACK_PACKAGE_RELOCATABLE "false")

set(CPACK_DEBIAN_PACKAGE_NAME "smooth-scroll")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${CPACK_PACKAGE_CONTACT}")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS "ON")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
  "${CMAKE_SOURCE_DIR}/debian/postinst"
  "${CMAKE_SOURCE_DIR}/debian/prerm"
)

set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_GROUP "Applications/System")
set(CPACK_RPM_PACKAGE_ARCHITECTURE "x86_64")
set(CPACK_RPM_FILE_NAME "RPM-DEFAULT")
set(CPACK_RPM_PACKAGE_AUTOREQ "yes")
set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE "${CMAKE_SOURCE_DIR}/rpm/postinst.sh")
set(CPACK_RPM_PRE_UNINSTALL_SCRIPT_FILE "${CMAKE_SOURCE_DIR}/rpm/prerm.sh")
set(CPACK_RPM_USER_FILELIST "%config(noreplace) /etc/smooth-scroll/smooth-scroll.toml")

include(CPack)
