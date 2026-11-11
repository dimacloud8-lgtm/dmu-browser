add_executable(dmu_tests
    test_main.cpp
    ../src/ui/start_page.cpp
)
target_link_libraries(dmu_tests PRIVATE dmu_core Qt6::Test)
target_include_directories(dmu_tests PRIVATE ../src)
add_test(NAME dmu_tests COMMAND dmu_tests)
set_tests_properties(dmu_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Browser-engine integration tests (need a Chromium-capable environment;
# not registered with ctest by default: run ./dmu_integration manually/CI).
find_package(Qt6 REQUIRED COMPONENTS WebEngineWidgets Widgets)
add_executable(dmu_integration integration/test_page.cpp
    ../src/ui/browser_page.cpp ../src/ui/start_page.cpp)
target_link_libraries(dmu_integration PRIVATE dmu_core Qt6::Test Qt6::WebEngineWidgets Qt6::Widgets)
target_include_directories(dmu_integration PRIVATE ../src)

# Widget tests (offscreen): dialogs and panels without the browser engine.
add_executable(dmu_ui_tests ui/test_ui.cpp ../src/ui/library_dialog.cpp)
target_link_libraries(dmu_ui_tests PRIVATE dmu_core Qt6::Test Qt6::Widgets)
target_include_directories(dmu_ui_tests PRIVATE ../src)
add_test(NAME dmu_ui_tests COMMAND dmu_ui_tests)
set_tests_properties(dmu_ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
