# This target must be independent of the host so matching builds share one image.
if(NOT TARGET CECWorkspace)
  add_library(CECWorkspace SHARED CECDock.cpp)
  set_target_properties(CECWorkspace PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES)
  # The frame must keep its typefaces when a different host takes over.
  function(cec_frame_fonts target)
    set(dir "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/fonts")
    target_sources(${target} PRIVATE "${dir}/workspace.rc")
    target_include_directories(${target} PRIVATE "${dir}")
    target_compile_definitions(${target} PRIVATE CEC_FRAME_FONTS)
  endfunction()
  cec_frame_fonts(CECWorkspace)
  set_property(TARGET CECWorkspace PROPERTY COMPILE_OPTIONS /utf-8 /W4 /permissive- /Zc:__cplusplus /Brepro)
  target_compile_definitions(CECWorkspace PRIVATE CEC_SHARED_WORKSPACE)
  target_link_options(CECWorkspace PRIVATE /Brepro "$<$<CONFIG:Release>:/DEBUG:NONE>")
  set(pin "${CMAKE_CURRENT_BINARY_DIR}/pin/$<CONFIG>/WorkspacePin.h")
  add_custom_command(OUTPUT "${pin}"
      COMMAND "${CMAKE_COMMAND}" "-DIMAGE=$<TARGET_FILE:CECWorkspace>" "-DPIN=${pin}" -P "${CMAKE_CURRENT_LIST_DIR}/WorkspacePin.cmake"
      DEPENDS CECWorkspace "${CMAKE_CURRENT_LIST_DIR}/WorkspacePin.cmake" VERBATIM)
  add_library(CECConnector OBJECT Connector.cpp "${pin}")
  target_include_directories(CECConnector PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/pin/$<CONFIG>")
endif()
