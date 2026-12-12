cmake_minimum_required(VERSION 3.20)
project(spindlr VERSION 0.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "spindlr is a Windows-only application.")
endif()

# Static-link the CRT so the .exe runs without the VC++ redistributable.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus)
    add_compile_definitions(
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
        SPINDLR_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        SPINDLR_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        SPINDLR_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        SPINDLR_VERSION_STR="${PROJECT_VERSION}"
        SPINDLR_VERSION_WSTR=L"${PROJECT_VERSION}"
    )
endif()

set(SPINDLR_SOURCES
    src/main.cpp
    src/TrayIcon.cpp
    src/DiskCounters.cpp
    src/IconFactory.cpp
    src/PopupWindow.cpp
    src/SettingsDialog.cpp
    src/Config.cpp
    src/Notifier.cpp
    src/DarkMode.cpp
)

set(SPINDLR_HEADERS
    src/TrayIcon.h
    src/DiskCounters.h
    src/IconFactory.h
    src/PopupWindow.h
    src/SettingsDialog.h
    src/Config.h
    src/Notifier.h
    src/DarkMode.h
    src/Format.h
    src/ResourceIds.h
)

set(SPINDLR_RESOURCES
    res/spindlr.rc
)

add_executable(spindlr WIN32
    ${SPINDLR_SOURCES}
    ${SPINDLR_HEADERS}
    ${SPINDLR_RESOURCES}
)

target_include_directories(spindlr PRIVATE src)

target_link_libraries(spindlr PRIVATE
    pdh
    comctl32
    shell32
    advapi32
    user32
    gdi32
    ole32
    shlwapi
    dwmapi
    uxtheme
)

if(MSVC)
    target_compile_options(spindlr PRIVATE $<$<CONFIG:Release>:/GL>)
    target_link_options(spindlr PRIVATE
        /ENTRY:wWinMainCRTStartup
        /MANIFEST:NO
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()

# ---- Optional test executables ----
option(SPINDLR_BUILD_TESTS "Build standalone test executables" ON)

if(SPINDLR_BUILD_TESTS)
    enable_testing()
    add_executable(spindlr_pdhtest
        tests/pdh_smoke.cpp
        src/DiskCounters.cpp
        src/DiskCounters.h
        src/Format.h
    )
    target_include_directories(spindlr_pdhtest PRIVATE src)
    target_link_libraries(spindlr_pdhtest PRIVATE pdh)

    add_executable(spindlr_unittests
        tests/unit_tests.cpp
        src/Config.cpp
        src/Config.h
        src/DiskCounters.cpp
        src/DiskCounters.h
        src/Notifier.cpp
        src/Notifier.h
        src/TrayIcon.cpp
        src/TrayIcon.h
        src/Format.h
    )
    target_include_directories(spindlr_unittests PRIVATE src)
    target_link_libraries(spindlr_unittests PRIVATE pdh shell32 advapi32 ole32 user32)

    add_test(NAME unit COMMAND spindlr_unittests)
    add_test(NAME disk_sampling COMMAND spindlr_pdhtest --verify-process)
endif()
