cmake_minimum_required(VERSION 3.20)
project(MHBOX LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(
        /utf-8
        /W3
        /EHsc
        $<$<CONFIG:Release>:/O2>
        $<$<CONFIG:Release>:/GL>
    )
    add_link_options(
        /MANIFEST:NO
        $<$<CONFIG:Release>:/LTCG>
        $<$<CONFIG:Release>:/OPT:REF>
        $<$<CONFIG:Release>:/OPT:ICF>
    )
endif()

add_definitions(
    -DUNICODE
    -D_UNICODE
    -DNOMINMAX
    -DWIN32_LEAN_AND_MEAN
)

set(COMMON_SYS_LIBS
    comctl32
    dwmapi
    uxtheme
    shell32
    ole32
    uuid
    advapi32
    wininet
    winhttp
    ws2_32
    shlwapi
    gdi32
    gdiplus
    user32
)

add_executable(MHBOX WIN32
    src/main.cpp
    src/uri_parser.cpp
    src/config_builder.cpp
    src/win_sys.cpp
    src/net_tools.cpp
    src/core_manager.cpp
    src/ui_dialogs.cpp
    src/ui_main.cpp
    resources/mhbox.rc
)

target_include_directories(MHBOX PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(MHBOX PRIVATE ${COMMON_SYS_LIBS})

# 自动拷贝内置 sing-box.exe、wintun.dll 与中国大陆规则集到输出目录 core/
set(CORE_SRC_DIR "${CMAKE_SOURCE_DIR}/../core/windows")
add_custom_command(TARGET MHBOX POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:MHBOX>/core/rules"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CORE_SRC_DIR}/sing-box.exe" "$<TARGET_FILE_DIR:MHBOX>/core/sing-box.exe"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CORE_SRC_DIR}/wintun.dll" "$<TARGET_FILE_DIR:MHBOX>/core/wintun.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CORE_SRC_DIR}/rules/geosite-private.srs" "$<TARGET_FILE_DIR:MHBOX>/core/rules/geosite-private.srs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CORE_SRC_DIR}/rules/geosite-cn.srs" "$<TARGET_FILE_DIR:MHBOX>/core/rules/geosite-cn.srs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CORE_SRC_DIR}/rules/geoip-cn.srs" "$<TARGET_FILE_DIR:MHBOX>/core/rules/geoip-cn.srs"
    COMMENT "Copying sing-box core, wintun.dll and rule sets..."
)

# 原生核心逻辑单元测试（真实调用 sing-box.exe check 校验）
add_executable(mhbox_tests
    tests/native_test.cpp
    src/uri_parser.cpp
    src/config_builder.cpp
)
target_include_directories(mhbox_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(mhbox_tests PRIVATE user32)
