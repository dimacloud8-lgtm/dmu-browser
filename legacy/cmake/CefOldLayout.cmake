# Підтримка дистрибутива CEF 3.2623 (Chromium 49, Windows XP): у ньому немає cmake/FindCEF.cmake, а кореневий
# CMakeLists.txt збирає лише приклади. Тут відтворено потрібну частину його налаштувань (без /WX) і підключено
# libcef_dll/CMakeLists.txt (ціль libcef_dll_wrapper).
set(OS_WINDOWS 1)
if(CMAKE_SIZEOF_VOID_P MATCHES 8)
  set(PROJECT_ARCH "x86_64")
else()
  set(PROJECT_ARCH "x86")
endif()

list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}")
include(macros)  # ADD_LOGICAL_TARGET тощо з дистрибутива

include_directories("${CEF_ROOT}")
add_definitions(-D__STDC_CONSTANT_MACROS -D__STDC_FORMAT_MACROS)
add_definitions(-DWIN32 -D_WIN32 -D_WINDOWS -DUNICODE -D_UNICODE -DWINVER=0x0601 -D_WIN32_WINNT=0x0601
                -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_HAS_EXCEPTIONS=0)

set(CEF_COMPILER_FLAGS "/MP /Gy /GR- /W3 /wd4100 /wd4127 /wd4244 /wd4481 /wd4512 /wd4701 /wd4702 /wd4996")
set(CEF_COMPILER_FLAGS_RELEASE "/MT /O2 /Ob2 /GF /D NDEBUG /D _NDEBUG")
set(CEF_COMPILER_FLAGS_DEBUG "/MTd /RTC1 /Od")
set(CMAKE_C_FLAGS "${CEF_COMPILER_FLAGS}")
set(CMAKE_CXX_FLAGS "${CEF_COMPILER_FLAGS}")
set(CMAKE_C_FLAGS_RELEASE "${CEF_COMPILER_FLAGS_RELEASE}")
set(CMAKE_CXX_FLAGS_RELEASE "${CEF_COMPILER_FLAGS_RELEASE}")
set(CMAKE_C_FLAGS_DEBUG "${CEF_COMPILER_FLAGS_DEBUG}")
set(CMAKE_CXX_FLAGS_DEBUG "${CEF_COMPILER_FLAGS_DEBUG}")

set(CEF_LIBTYPE STATIC)  # потрібен макросу ADD_LOGICAL_TARGET
set(CEF_STANDARD_LIBS "comctl32.lib" "rpcrt4.lib" "shlwapi.lib" "ws2_32.lib")
set(CEF_LIB_DEBUG "${CEF_ROOT}/Debug/libcef.lib")
set(CEF_LIB_RELEASE "${CEF_ROOT}/Release/libcef.lib")

ADD_LOGICAL_TARGET("libcef_lib" "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
add_subdirectory("${CEF_ROOT}/libcef_dll" libcef_dll_wrapper)
