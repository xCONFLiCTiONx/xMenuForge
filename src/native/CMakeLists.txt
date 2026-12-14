cmake_minimum_required(VERSION 3.24)
project(xMenuForgeNative LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "xMenuForge native targets require Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(xMenuForgeCommon STATIC
  common/FileTypes.cpp
  common/Config.cpp
)
target_include_directories(xMenuForgeCommon PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_compile_definitions(xMenuForgeCommon PUBLIC UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
  target_compile_options(xMenuForgeCommon PUBLIC /utf-8 $<$<CONFIG:Release>:/O2 /Oi /Ot /GL>)
  target_link_options(xMenuForgeCommon INTERFACE $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>)
endif()
target_link_libraries(xMenuForgeCommon PUBLIC shell32 shlwapi dwmapi uxtheme)

add_library(xMenuForgeShell SHARED
  shell/ShellExtension.cpp
  shell/ShellExtension.def
)
target_link_libraries(xMenuForgeShell PRIVATE xMenuForgeCommon ole32 user32 gdi32)
set_target_properties(xMenuForgeShell PROPERTIES OUTPUT_NAME "xMenuForge.Shell")

add_executable(xMenuForgeHost WIN32
  host/HostMain.cpp
  host/CommandRunner.cpp
  host/BuiltInTools.cpp
  host/Dialogs.cpp
  host/Registration.cpp
  host/host.manifest
  host/host.rc
)
target_link_libraries(xMenuForgeHost PRIVATE xMenuForgeCommon ole32 oleaut32 uuid user32 gdi32 gdiplus comctl32 advapi32 bcrypt iphlpapi ws2_32 wlanapi virtdisk)
set_target_properties(xMenuForgeHost PROPERTIES OUTPUT_NAME "xMenuForge.Host")

add_executable(xMenuForgeUnlockFiles WIN32
  tools/unlock_files/unlock_file.cpp
  tools/unlock_files/unlock_file.manifest
  tools/unlock_files/unlock_file.rc
)
target_compile_definitions(xMenuForgeUnlockFiles PRIVATE UNICODE _UNICODE)
if(MSVC)
  target_compile_options(xMenuForgeUnlockFiles PRIVATE /utf-8 $<$<CONFIG:Release>:/O2 /Oi /Ot /GL>)
  target_link_options(xMenuForgeUnlockFiles PRIVATE /MANIFESTUAC:NO $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>)
endif()
target_link_libraries(xMenuForgeUnlockFiles PRIVATE ntdll psapi advapi32 user32 comctl32 ole32 shell32 dwmapi uxtheme rstrtmgr version shlwapi)
set_target_properties(xMenuForgeUnlockFiles PROPERTIES OUTPUT_NAME "UnlockFiles")
