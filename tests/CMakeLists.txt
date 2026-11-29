add_executable(dmu_tests
    test_main.cpp
    ../src/ui/start_page.cpp
)
target_link_libraries(dmu_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_tests PRIVATE ../src)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test-results)
# Report files (-o) so failures stay readable where CTest swallows QTest's stdout (Windows CI).
add_test(NAME dmu_tests COMMAND dmu_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_tests.txt,txt -o -,txt)
set_tests_properties(dmu_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Browser-engine integration tests (need a Chromium-capable environment;
# not registered with ctest by default: run ./dmu_integration manually/CI).
find_package(Qt6 REQUIRED COMPONENTS WebEngineWidgets Widgets)
add_executable(dmu_integration integration/test_page.cpp ../src/ui/page_capture.cpp
    ../src/ui/browser_page.cpp ../src/ui/start_page.cpp ../src/ui/browser_tab.cpp ../src/ui/split_pane.cpp
    ../src/ui/web_view.cpp ../src/ui/permission_prompter.cpp ../src/ui/cookies_dialog.cpp)
target_link_libraries(dmu_integration PRIVATE dmu_core Qt6::Test Qt6::WebEngineWidgets Qt6::Widgets)
target_include_directories(dmu_integration PRIVATE ../src)

# Widget tests (offscreen): dialogs and panels without the browser engine.
add_executable(dmu_ui_tests ui/test_ui.cpp ../resources/resources.qrc ../src/ui/library_dialog.cpp ../src/ui/theme.cpp ../src/ui/appearance_dialog.cpp ../src/ui/window_geometry.cpp ../src/ui/reading_center.cpp ../src/ui/tab_preview.cpp ../src/ui/tab_widget.h ../src/ui/subscriptions_dialog.cpp ../src/ui/background_editor_dialog.cpp ../src/ui/region_selector.cpp ../src/ui/screenshot_dialog.cpp ../src/ui/tab_search_dialog.cpp ../src/ui/permissions_dialog.cpp ../src/ui/privacy_dashboard_dialog.cpp ../src/ui/qr_codec.cpp ../src/net/download_manager.cpp)
target_link_libraries(dmu_ui_tests PRIVATE dmu_core Qt6::Test Qt6::Widgets ZXing::ZXing)
target_include_directories(dmu_ui_tests PRIVATE ../src)
add_test(NAME dmu_ui_tests COMMAND dmu_ui_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_ui_tests.txt,txt -o -,txt)
set_tests_properties(dmu_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Privacy core (statistics, score, ledger, audit, QR payloads, encrypted vault export).
add_executable(dmu_privacy_tests test_privacy.cpp)
target_link_libraries(dmu_privacy_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_privacy_tests PRIVATE ../src)
add_test(NAME dmu_privacy_tests COMMAND dmu_privacy_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_privacy_tests.txt,txt -o -,txt)
set_tests_properties(dmu_privacy_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_tabs_tests test_tabs.cpp)
target_link_libraries(dmu_tabs_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_tabs_tests PRIVATE ../src)
add_test(NAME dmu_tabs_tests COMMAND dmu_tabs_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_tabs_tests.txt,txt -o -,txt)
set_tests_properties(dmu_tabs_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_downloads_tests test_downloads.cpp)
target_link_libraries(dmu_downloads_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_downloads_tests PRIVATE ../src)
add_test(NAME dmu_downloads_tests COMMAND dmu_downloads_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_downloads_tests.txt,txt -o -,txt)
set_tests_properties(dmu_downloads_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_download_engine_tests test_download_engine.cpp)
target_link_libraries(dmu_download_engine_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_download_engine_tests PRIVATE ../src)
add_test(NAME dmu_download_engine_tests COMMAND dmu_download_engine_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_download_engine_tests.txt,txt -o -,txt)
set_tests_properties(dmu_download_engine_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_sync_tests test_sync.cpp)
target_link_libraries(dmu_sync_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_sync_tests PRIVATE ../src)
add_test(NAME dmu_sync_tests COMMAND dmu_sync_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_sync_tests.txt,txt -o -,txt)
set_tests_properties(dmu_sync_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_assistant_tests test_assistant.cpp)
target_link_libraries(dmu_assistant_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_assistant_tests PRIVATE ../src)
add_test(NAME dmu_assistant_tests COMMAND dmu_assistant_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_assistant_tests.txt,txt -o -,txt)
set_tests_properties(dmu_assistant_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_ai_client_tests test_ai_client.cpp)
target_link_libraries(dmu_ai_client_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_ai_client_tests PRIVATE ../src)
add_test(NAME dmu_ai_client_tests COMMAND dmu_ai_client_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_ai_client_tests.txt,txt -o -,txt)
set_tests_properties(dmu_ai_client_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_speech_tests test_speech.cpp)
target_link_libraries(dmu_speech_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_speech_tests PRIVATE ../src)
add_test(NAME dmu_speech_tests COMMAND dmu_speech_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_speech_tests.txt,txt -o -,txt)
set_tests_properties(dmu_speech_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(dmu_video_tests test_video.cpp)
target_link_libraries(dmu_video_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_video_tests PRIVATE ../src)
target_compile_definitions(dmu_video_tests PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME dmu_video_tests COMMAND dmu_video_tests -o ${CMAKE_BINARY_DIR}/test-results/dmu_video_tests.txt,txt -o -,txt)
set_tests_properties(dmu_video_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
