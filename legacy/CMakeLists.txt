# DMU Legacy — окремий застосунок на CEF для Windows XP / 7 / 8.1 (x86 і x64).
# Збірка: scripts/Build-Legacy.ps1 (завантажує CEF, конфігурує, збирає, пакує).
cmake_minimum_required(VERSION 3.19)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION" DMU_VERSION_STRING LIMIT_COUNT 1)
project(DMU_Legacy VERSION ${DMU_VERSION_STRING} LANGUAGES CXX)

set(CEF_ROOT "" CACHE PATH "Каталог розпакованого CEF binary distribution (109.1.18 для Win7/8.1, 3.2623.1401 для XP)")
option(DMU_TARGET_XP "Збірка для Windows XP (CEF 49, toolset v141_xp)" OFF)
option(DMU_BUILD_TESTS "Збирати тести ядра" ON)

if(EXISTS "${CEF_ROOT}/cmake/FindCEF.cmake")
  set(DMU_CEF_OLD_LAYOUT OFF)
elseif(EXISTS "${CEF_ROOT}/macros.cmake" AND EXISTS "${CEF_ROOT}/libcef_dll/CMakeLists.txt")
  set(DMU_CEF_OLD_LAYOUT ON)  # CEF 3.2623 (XP): старий склад дистрибутива без FindCEF.cmake
else()
  message(FATAL_ERROR "Вкажіть -DCEF_ROOT=<папка CEF binary distribution> (cmake/FindCEF.cmake або macros.cmake)")
endif()

# Без пісочниці CEF (потребує cef_sandbox.lib), статична CRT — не потрібні Visual C++ Redistributable.
set(USE_SANDBOX OFF CACHE BOOL "" FORCE)
set(CEF_RUNTIME_LIBRARY_FLAG "/MT" CACHE STRING "" FORCE)
set_property(GLOBAL PROPERTY OS_FOLDERS ON)

if(DMU_CEF_OLD_LAYOUT)
  include(cmake/CefOldLayout.cmake)
else()
  list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
  find_package(CEF REQUIRED)

  # Новіші компілятори дають додаткові попередження; /WX у змінних CEF зламав би збірку сторонніх заголовків.
  foreach(_v CEF_COMPILER_FLAGS CEF_COMPILER_FLAGS_DEBUG CEF_COMPILER_FLAGS_RELEASE
             CEF_CXX_COMPILER_FLAGS CEF_CXX_COMPILER_FLAGS_DEBUG CEF_CXX_COMPILER_FLAGS_RELEASE)
    if(DEFINED ${_v})
      string(REPLACE "/WX" "" ${_v} "${${_v}}")
    endif()
  endforeach()

  # Логічна ціль libcef_lib (у дистрибутиві CEF її створює кореневий CMakeLists, а не FindCEF).
  ADD_LOGICAL_TARGET("libcef_lib" "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")

  add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} libcef_dll_wrapper)
endif()

set(DMU_CORE_SRCS
  src/core/blocklist.cpp
  src/core/config.cpp
  src/core/entry_list.cpp
  src/core/start_page.cpp
  src/core/text_utils.cpp
  src/core/url_utils.cpp)

set(DMU_WIN_SRCS
  src/win/app_state.cpp
  src/win/dmu_client.cpp
  src/win/main.cpp
  src/win/main_window.cpp
  src/win/util.cpp)

if(DMU_TARGET_XP)
  set(CMAKE_CXX_STANDARD 14)
  set(DMU_GPU_OFF 1)
else()
  set(CMAKE_CXX_STANDARD 17)
  set(DMU_GPU_OFF 0)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(DMU_TARGET DMU-Legacy)
add_executable(${DMU_TARGET} WIN32 ${DMU_CORE_SRCS} ${DMU_WIN_SRCS} res/legacy.rc)
if(NOT DMU_CEF_OLD_LAYOUT)
  SET_EXECUTABLE_TARGET_PROPERTIES(${DMU_TARGET})
endif()
add_dependencies(${DMU_TARGET} libcef_dll_wrapper)
target_include_directories(${DMU_TARGET} PRIVATE src ${CEF_ROOT})
target_compile_definitions(${DMU_TARGET} PRIVATE
  USING_CEF_SHARED DMU_VERSION_STR="${PROJECT_VERSION}" DMU_DEFAULT_GPU_OFF=${DMU_GPU_OFF})
target_link_libraries(${DMU_TARGET} libcef_lib libcef_dll_wrapper ${CEF_STANDARD_LIBS} shell32 comctl32)
# Вихідні файли — UTF-8 (українські рядки); без /utf-8 MSVC читає їх як ANSI.
target_compile_options(${DMU_TARGET} PRIVATE /utf-8)
# Маніфест вбудовано через legacy.rc.
set_property(TARGET ${DMU_TARGET} APPEND_STRING PROPERTY LINK_FLAGS " /MANIFEST:NO")

set(TARGET_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIGURATION>")
if(DMU_CEF_OLD_LAYOUT)
  # Склад дистрибутива 3.2623 відомий лише за папками: копіюємо Release і Resources повністю.
  add_custom_command(TARGET ${DMU_TARGET} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CEF_ROOT}/Release" "$<TARGET_FILE_DIR:${DMU_TARGET}>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CEF_ROOT}/Resources" "$<TARGET_FILE_DIR:${DMU_TARGET}>")
else()
  COPY_FILES(${DMU_TARGET} "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "${TARGET_OUTPUT_DIRECTORY}")
  COPY_FILES(${DMU_TARGET} "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "${TARGET_OUTPUT_DIRECTORY}")
endif()

if(DMU_BUILD_TESTS)
  enable_testing()
  add_executable(dmu_core_tests tests/test_core.cpp ${DMU_CORE_SRCS})
  target_include_directories(dmu_core_tests PRIVATE src)
  set_target_properties(dmu_core_tests PROPERTIES CXX_STANDARD 14)
  target_compile_options(dmu_core_tests PRIVATE /utf-8)
  add_test(NAME dmu_core_tests COMMAND dmu_core_tests)
endif()
