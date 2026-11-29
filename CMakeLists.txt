cmake_minimum_required(VERSION 3.21)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DMU_VERSION_STRING LIMIT_COUNT 1)
project(DMU_Browser VERSION ${DMU_VERSION_STRING} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(DMU_BUILD_TESTS "Build unit tests" ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets WebEngineWidgets Network)
# Озвучення сторінок: модуль необов'язковий. Без нього застосунок збирається, а озвучення повідомляє про недоступність.
find_package(Qt6 6.4 QUIET OPTIONAL_COMPONENTS TextToSpeech)

set(DMU_CORE_SOURCES
    src/core/assistant.cpp
    src/core/downloads.cpp
    src/core/file_utils.cpp
    src/core/instance_channel.cpp
    src/core/json_io.cpp
    src/core/launch_options.cpp
    src/core/policy.cpp
    src/core/reader.cpp
    src/core/speech.cpp
    src/core/video.cpp
    src/core/translate.cpp
    src/extensions/extension.cpp
    src/extensions/extension_store.cpp
    src/core/settings.cpp
    src/core/url_utils.cpp
    src/data/permission_store.cpp
    src/data/time_range.cpp
    src/data/url_record_store.cpp
    src/data/zoom_store.cpp
    src/net/ai_client.cpp
    src/net/cookie_header.cpp
    src/net/download_engine.cpp
    src/net/filter_interceptor.cpp
    src/net/list_updater.cpp
    src/net/text_translator.cpp
    src/net/tor_manager.cpp
    src/privacy/site_utils.cpp
    src/core/webapp.cpp
    src/core/containers.cpp
    src/core/video_library.cpp
    src/core/subtitles.cpp
    src/core/mouse_gestures.cpp
    src/core/reading_stats.cpp
    src/privacy/cosmetic_filters.cpp
    src/privacy/list_subscriptions.cpp
    src/privacy/forget_sites.cpp
    src/privacy/safe_browsing.cpp
    src/privacy/privacy_stats.cpp
    src/privacy/privacy_score.cpp
    src/privacy/permission_ledger.cpp
    src/privacy/password_audit.cpp
    src/privacy/qr_content.cpp
    src/privacy/vault_crypto.cpp
    src/privacy/stats_store.cpp
    src/tabs/tab_groups.cpp
    src/tabs/auto_group.cpp
    src/tabs/tab_archive.cpp
    src/tabs/offline_catalog.cpp
    src/security/ai_key_store.cpp
    src/security/dpapi.cpp
    src/sync/cloud_sync.cpp
    src/sync/sync_service.cpp
)

# QR codes: zxing-cpp (Apache-2.0), built from source as a static library.
include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_BLACKBOX_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_PYTHON_MODULE OFF CACHE BOOL "" FORCE)
set(BUILD_C_API OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(ZXing GIT_REPOSITORY https://github.com/zxing-cpp/zxing-cpp.git GIT_TAG v2.2.1 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(ZXing)

add_library(dmu_core STATIC ${DMU_CORE_SOURCES})
target_include_directories(dmu_core PUBLIC src)
target_compile_definitions(dmu_core PUBLIC DMU_VERSION="${PROJECT_VERSION}")
target_link_libraries(dmu_core PUBLIC Qt6::Core Qt6::Network Qt6::WebEngineCore)

# AES-256-GCM for the portable password export: CNG on Windows, OpenSSL elsewhere (CI / tests).
if(WIN32)
    target_sources(dmu_core PRIVATE src/privacy/aes_gcm_cng.cpp)
    target_link_libraries(dmu_core PUBLIC bcrypt Crypt32)
else()
    find_package(OpenSSL REQUIRED)
    target_sources(dmu_core PRIVATE src/privacy/aes_gcm_openssl.cpp)
    target_link_libraries(dmu_core PUBLIC OpenSSL::Crypto)
endif()

set(DMU_PLATFORM_SOURCES resources/resources.qrc)
if(WIN32)
    set(DMU_RC_VERSION "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0")
    set(DMU_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/dmu.ico")
    configure_file(resources/dmu.rc.in ${CMAKE_CURRENT_BINARY_DIR}/dmu.rc @ONLY)
    list(APPEND DMU_PLATFORM_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/dmu.rc)
endif()

qt_add_executable(DMU
    ${DMU_PLATFORM_SOURCES}
    src/main.cpp
    src/net/download_manager.cpp
    src/security/password_vault.cpp
    src/ui/browser_page.cpp
    src/ui/appearance_dialog.cpp
    src/ui/tab_preview.cpp
    src/ui/subscriptions_dialog.cpp
    src/ui/reading_center.cpp
    src/ui/window_geometry.cpp
    src/ui/background_editor_dialog.cpp
    src/ui/browser_tab.cpp
    src/ui/permissions_dialog.cpp
    src/ui/privacy_dashboard_dialog.cpp
    src/ui/browser_window_assistant.cpp
    src/ui/browser_window_workspaces.cpp
    src/ui/qr_codec.cpp
    src/ui/qr_dialog.cpp
    src/ui/cloud_sync_dialog.cpp
    src/ui/browser_window_sync.cpp
    src/ui/browser_window_video.cpp
    src/ui/tab_search_dialog.cpp
    src/ui/cookies_dialog.cpp
    src/ui/page_capture.cpp
    src/ui/split_pane.cpp
    src/ui/region_selector.cpp
    src/ui/screenshot_dialog.cpp
    src/ui/theme.cpp
    src/ui/extensions_dialog.cpp
    src/ui/web_view.cpp
    src/ui/web_view.h
    src/ui/browser_window.cpp
    src/ui/downloads_dialog.cpp
    src/ui/library_dialog.cpp
    src/ui/permission_prompter.cpp
    src/ui/settings_dialog.cpp
    src/ui/tab_widget.h
    src/ui/start_page.cpp
    src/ui/assistant_dialog.cpp
    src/ui/speech_panel.cpp
    src/ui/qt_speech_backend.cpp
)
target_link_libraries(DMU PRIVATE dmu_core Qt6::Widgets Qt6::WebEngineWidgets Qt6::Network ZXing::ZXing)

if(TARGET Qt6::TextToSpeech)
    target_link_libraries(DMU PRIVATE Qt6::TextToSpeech)
    target_compile_definitions(DMU PRIVATE DMU_HAS_TTS=1)
    message(STATUS "Озвучення: Qt TextToSpeech знайдено")
else()
    message(STATUS "Озвучення: Qt TextToSpeech не знайдено — функція буде вимкнена")
endif()

if(WIN32)
    target_link_libraries(DMU PRIVATE Crypt32 Shell32)
    set_target_properties(DMU PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(MSVC)
    target_compile_options(dmu_core PRIVATE /W4 /permissive-)
    target_compile_options(DMU PRIVATE /W4 /permissive-)
else()
    target_compile_options(dmu_core PRIVATE -Wall -Wextra)
    target_compile_options(DMU PRIVATE -Wall -Wextra)
endif()

if(DMU_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
