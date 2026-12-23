cmake_minimum_required(VERSION 3.20)
project(WorkspaceCheck LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
add_compile_definitions(UNICODE _UNICODE _WIN32_WINNT=0x0A00)
add_compile_options(/utf-8 /permissive-)
enable_testing()

# The connector must leave the app usable even on a machine without CDS.
add_executable(ConnectorCheck connector-check.cpp ../src-tauri/dock/Connector.cpp)
add_test(NAME StandaloneFallback COMMAND ConnectorCheck)

# Explicit opt-in for the hidden two-window tests. Never download a DLL.
if(CEC_DOCK_SDK)
  add_executable(LayoutCheck dock-windows.cpp "${CEC_DOCK_SDK}/fonts/workspace.rc")
  target_compile_definitions(LayoutCheck PRIVATE CEC_FRAME_FONTS)
  target_include_directories(LayoutCheck PRIVATE "${CEC_DOCK_SDK}" "${CEC_DOCK_SDK}/fonts")
  configure_file(../src-tauri/icons/icon.ico icon.ico COPYONLY)
  add_test(NAME HiddenLayouts COMMAND LayoutCheck)
endif()
