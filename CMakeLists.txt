cmake_minimum_required(VERSION 4.2)
project(DesktopExtension VERSION 0.1.0 LANGUAGES CXX RC)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
add_executable(DesktopExtension WIN32
  src/main.cpp src/recovery.cpp src/desktop.cpp src/services.cpp src/weather.cpp src/widget.cpp src/app.rc src/app.manifest)
target_compile_features(DesktopExtension PRIVATE cxx_std_20)
target_compile_definitions(DesktopExtension PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(DesktopExtension PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET DesktopExtension PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(DesktopExtension PRIVATE
  user32 shell32 shlwapi dwmapi ole32 oleaut32 uuid gdi32 gdiplus comctl32
  comdlg32 imm32 advapi32 propsys windowsapp runtimeobject d3d11 dxgi mf mfplat mfuuid
  urlmon wtsapi32 winhttp iphlpapi psapi d2d1 dwrite)


include(CTest)
if(BUILD_TESTING)
  add_executable(WindowScenario WIN32 tests/WindowScenario.cpp)
  target_compile_definitions(WindowScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WindowScenario PRIVATE /W4 /utf-8)
  set_property(TARGET WindowScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WindowScenario PRIVATE user32 shell32 gdi32)
endif()


