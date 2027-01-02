cmake_minimum_required(VERSION 3.24)

project(Span VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Sql Test)
qt_standard_project_setup(REQUIRES 6.8)

add_library(span_core STATIC
    src/boardtypes.h
    src/document.h
    src/document.cpp
    src/projectstore.h
    src/projectstore.cpp
    src/boardcontroller.h
    src/boardcontroller.cpp
    src/autosaveworker.h
    src/autosaveworker.cpp
    src/inksmoothing.h
    src/inksmoothing.cpp
)
target_include_directories(span_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(span_core PUBLIC Qt6::Core Qt6::Gui Qt6::Sql)

qt_add_executable(span
    src/main.cpp
    src/canvasitem.h
    src/canvasitem.cpp
    src/penfeedback.h
    src/penfeedback.cpp
)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(span
    URI Span
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/components/ToolButton.qml
        qml/components/WindowGlyph.qml
        qml/components/PenGlyph.qml
        qml/components/ToolDock.qml
        qml/components/EraserGlyph.qml
        qml/components/Sidebar.qml
        qml/components/ImageToolbar.qml
    RESOURCES
        assets/branding/span-logo-128.png
        assets/branding/span-icon.png
)

target_link_libraries(span PRIVATE
    span_core
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Qml
    Qt6::Test
)

set_target_properties(span PROPERTIES
    OUTPUT_NAME "span"
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "span"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.benggee.span"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE "span.icns"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
)

if(WIN32)
    set_target_properties(span PROPERTIES WIN32_EXECUTABLE TRUE)
    set(SPAN_ICO_WINDOWS_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/span.ico")
    configure_file(
        packaging/windows/span.rc.in
        "${CMAKE_CURRENT_BINARY_DIR}/span.rc"
        @ONLY
    )
    target_sources(span PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/span.rc")

    get_target_property(_qt_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qt_qmake}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}" REQUIRED)
    add_custom_command(TARGET span POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml"
            --no-translations
            --no-system-d3d-compiler
            --no-opengl-sw
            "$<TARGET_FILE:span>"
        COMMENT "Deploying Qt runtime beside span.exe"
        VERBATIM
    )
endif()

if(APPLE)
    set_source_files_properties(assets/branding/span.icns PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    target_sources(span PRIVATE assets/branding/span.icns)
endif()

include(CTest)
if(BUILD_TESTING)
    qt_add_executable(span_tests
        tests/tst_core.cpp
    )
    target_link_libraries(span_tests PRIVATE
        span_core
        Qt6::Test
    )
    add_test(NAME span_core_tests COMMAND span_tests)

    add_test(NAME span_launch_smoke
        COMMAND span --screenshot ${CMAKE_BINARY_DIR}/span-smoke.png
    )
    set_tests_properties(span_launch_smoke PROPERTIES
        TIMEOUT 20
        PASS_REGULAR_EXPRESSION "SPAN_SCREENSHOT_OK"
    )
    add_test(NAME span_ui_probe
        COMMAND span --exercise-demo ${CMAKE_BINARY_DIR}/span-ui-probe.png --ephemeral-data
    )
    set_tests_properties(span_ui_probe PROPERTIES
        TIMEOUT 25
        PASS_REGULAR_EXPRESSION "SPAN_UI_PROBE_OK"
    )
    add_test(NAME span_zoom_draw_probe
        COMMAND span --probe-zoom-draw ${CMAKE_BINARY_DIR}/span-zoom-probe --ephemeral-data
    )
    set_tests_properties(span_zoom_draw_probe PROPERTIES
        TIMEOUT 20
        PASS_REGULAR_EXPRESSION "SPAN_ZOOM_PROBE_OK"
    )
    add_test(NAME span_drawing_benchmark
        COMMAND span --benchmark-drawing --ephemeral-data
    )
    set_tests_properties(span_drawing_benchmark PROPERTIES
        TIMEOUT 30
        PASS_REGULAR_EXPRESSION "SPAN_BENCH_OK"
    )
endif()

include(GNUInstallDirs)
install(TARGETS span
    BUNDLE DESTINATION .
    RUNTIME DESTINATION .
)

if(WIN32)
    # windeployqt places runtime DLLs, QML modules and plugins beside the binary
    # during the build. Copy that deployed runtime into the installer payload.
    install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/" DESTINATION .
        FILES_MATCHING PATTERN "*.dll"
    )
    foreach(_runtime_dir qml platforms imageformats iconengines networkinformation sqldrivers tls generic)
        install(DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${_runtime_dir}" DESTINATION . OPTIONAL)
    endforeach()

    set(CPACK_GENERATOR "NSIS")
    set(CPACK_PACKAGE_NAME "span")
    set(CPACK_PACKAGE_VENDOR "benggee")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_FILE_NAME "span-${PROJECT_VERSION}-windows-x64-setup")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "span")
    set(CPACK_NSIS_DISPLAY_NAME "span")
    set(CPACK_NSIS_PACKAGE_NAME "span")
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
    set(CPACK_PACKAGE_EXECUTABLES "span;span")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "span.exe")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/span.ico")
    set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/branding/span.ico")
    set(CPACK_NSIS_ENABLE_UNINSTALLBEFOREINSTALL ON)
endif()

include(CPack)
