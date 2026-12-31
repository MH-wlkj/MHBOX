cmake_minimum_required(VERSION 3.14)
project(runner LANGUAGES CXX)

# Define the application target. To change its name, change BINARY_NAME in the
# top-level CMakeLists.txt, not the value here, or `flutter run` will no longer
# work.
#
# Any new source files that you add to the application should be added here.
add_executable(${BINARY_NAME} WIN32
  "flutter_window.cpp"
  "main.cpp"
  "utils.cpp"
  "win32_window.cpp"
  "${FLUTTER_MANAGED_DIR}/generated_plugin_registrant.cc"
  "Runner.rc"
  "runner.exe.manifest"
)

# Apply the standard set of build settings. This can be removed for applications
# that need different build settings.
apply_standard_settings(${BINARY_NAME})

# Add preprocessor definitions for the build version.
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION=\"${FLUTTER_VERSION}\"")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_MAJOR=${FLUTTER_VERSION_MAJOR}")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_MINOR=${FLUTTER_VERSION_MINOR}")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_PATCH=${FLUTTER_VERSION_PATCH}")
target_compile_definitions(${BINARY_NAME} PRIVATE "FLUTTER_VERSION_BUILD=${FLUTTER_VERSION_BUILD}")

# Disable Windows macros that collide with C++ standard library functions.
target_compile_definitions(${BINARY_NAME} PRIVATE "NOMINMAX")

# Add dependency libraries and include directories. Add any application-specific
# dependencies here.
target_link_libraries(${BINARY_NAME} PRIVATE flutter flutter_wrapper_app)
target_link_libraries(${BINARY_NAME} PRIVATE "dwmapi.lib")
target_link_libraries(${BINARY_NAME} PRIVATE "wininet.lib")
target_include_directories(${BINARY_NAME} PRIVATE "${CMAKE_SOURCE_DIR}")

# Run the Flutter tool portions of the build. This must not be removed.
add_dependencies(${BINARY_NAME} flutter_assemble)

# Copy bundled sing-box.exe next to the built executable when present.
set(SINGBOX_SRC "${CMAKE_SOURCE_DIR}/../core/windows/sing-box.exe")
if(EXISTS "${SINGBOX_SRC}")
  add_custom_command(TARGET ${BINARY_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${BINARY_NAME}>/core"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${SINGBOX_SRC}"
      "$<TARGET_FILE_DIR:${BINARY_NAME}>/core/sing-box.exe"
    COMMENT "Copying sing-box.exe to output core directory"
  )
endif()

# Copy bundled wintun.dll next to sing-box.exe for Windows TUN mode.
set(WINTUN_SRC "${CMAKE_SOURCE_DIR}/../core/windows/wintun.dll")
if(EXISTS "${WINTUN_SRC}")
  add_custom_command(TARGET ${BINARY_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${BINARY_NAME}>/core"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${WINTUN_SRC}"
      "$<TARGET_FILE_DIR:${BINARY_NAME}>/core/wintun.dll"
    COMMENT "Copying wintun.dll to output core directory"
  )
endif()

# Copy bundled sing-box binary rule-sets (.srs) for China bypass routing.
set(RULES_SRC "${CMAKE_SOURCE_DIR}/../core/windows/rules")
if(EXISTS "${RULES_SRC}")
  add_custom_command(TARGET ${BINARY_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${BINARY_NAME}>/core/rules"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${RULES_SRC}"
      "$<TARGET_FILE_DIR:${BINARY_NAME}>/core/rules"
    COMMENT "Copying rule-sets (.srs) to output core/rules directory"
  )
endif()
