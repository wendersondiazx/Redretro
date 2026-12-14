cmake_minimum_required(VERSION 3.24)
project(Redretro VERSION 26.12.0 LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Concurrent Svg)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/redretro.ico" REDRETRO_ICON_FILE)
configure_file(assets/redretro.rc.in "${CMAKE_CURRENT_BINARY_DIR}/redretro.rc" @ONLY)
add_executable(Redretro WIN32 src/main.cpp src/main_window.cpp src/main_window.h src/controller_art.cpp src/game_toast.cpp src/game_detector.cpp src/profile_store.cpp src/controller_backend.cpp src/virtual_pad.cpp src/virtual_pad.h assets/redretro.qrc "${CMAKE_CURRENT_BINARY_DIR}/redretro.rc")
target_compile_definitions(Redretro PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(Redretro PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Svg user32 shell32 ole32 Xinput9_1_0 setupapi hid dwmapi newdev crypt32)
add_custom_command(TARGET Redretro POST_BUILD
  COMMAND "$<TARGET_FILE:Qt6::windeployqt>" --no-translations "$<TARGET_FILE:Redretro>"
  COMMENT "Deploying Qt runtime beside Redretro.exe")
if(MSVC)
  target_compile_options(Redretro PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/redretro.rc" PROPERTIES LANGUAGE RC)
# Developer-only photo cutout tool (not deployed): cmake --build build-qt --target redretro_assets
add_executable(redretro_assets EXCLUDE_FROM_ALL tools/asset_tool.cpp)
target_link_libraries(redretro_assets PRIVATE Qt6::Gui)
# Ship the signed driver package (built by driver/build-driver.ps1) next to the exe.
set(REDRETRO_DRIVER_PACKAGE "${CMAKE_CURRENT_SOURCE_DIR}/driver/package")
if(EXISTS "${REDRETRO_DRIVER_PACKAGE}/RedretroVhid.sys")
  add_custom_command(TARGET Redretro POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:Redretro>/driver"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${REDRETRO_DRIVER_PACKAGE}/RedretroVhid.inf" "${REDRETRO_DRIVER_PACKAGE}/RedretroVhid.sys"
            "${REDRETRO_DRIVER_PACKAGE}/redretrovhid.cat" "${REDRETRO_DRIVER_PACKAGE}/RedretroTest.cer"
            "$<TARGET_FILE_DIR:Redretro>/driver"
    COMMENT "Copying the Redretro driver package")
endif()
