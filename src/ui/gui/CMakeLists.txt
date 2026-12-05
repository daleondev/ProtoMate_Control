include(${PROJECT_SOURCE_DIR}/cmake/touchgfx.cmake)
add_subdirectory(scene3d)
add_library(
    proto_ui_gui STATIC
    Controller.hpp
    Controller.cpp
    util/FrameTimer.hpp
    util/DirtyRegions.hpp
    util/WheelQueue.hpp
    hmi/Actions.hpp
    hmi/Text.hpp
    hmi/Backend.hpp
    hmi/Model.hpp
    hmi/Presenter.hpp
    hmi/Presenter.cpp
    hmi/NumericField.hpp
    hmi/NumericField.cpp
    hmi/MotionForm.hpp
    hmi/MotionForm.cpp
    hmi/MotionSettingsPage.cpp
    hmi/MotionSettingsPresenter.cpp
    hmi/Network.hpp
    hmi/NetworkPage.cpp
    hmi/NetworkPresenter.cpp
    hmi/Keyboard.hpp
    hmi/Keyboard.cpp
    hmi/Layout.hpp
    hmi/Gestures.hpp
    hmi/Annotations.hpp
    hmi/Table.hpp
    hmi/Table.cpp
    hmi/HomePage.cpp
    hmi/MovePage.cpp
    hmi/MaintenancePage.cpp
    hmi/View.hpp
    hmi/View.cpp
    hmi/Viewport.hpp
    hmi/Viewport.cpp
    hmi/Widgets.hpp
    hmi/Widgets.cpp
    frontend/Frontend.hpp
    frontend/Frontend.cpp
    frontend/Components.hpp
    frontend/Components.cpp
    scene3d/Robot.hpp
    scene3d/Robot.cpp
    scene3d/DetailPolicy.hpp
    integration/OS.hpp
    integration/OS.cpp
    integration/GraphicsDMA.hpp
    integration/GraphicsDMA.cpp
    scene3d/RenderService.hpp
    scene3d/RenderService.cpp
)
add_library(proto::ui::gui ALIAS proto_ui_gui)
target_include_directories(proto_ui_gui PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(
    proto_ui_gui
    PUBLIC runtime::runtime platform::hal
    PRIVATE touchgfx::support pneumo::logging
)
target_link_libraries(
    proto_ui_gui
    PUBLIC proto::ui::gui::scene3d
    PRIVATE proto::ui::gui::robot_assets
)
add_dependencies(proto_ui_gui gui-assets)
# Rendering must be optimized even in Debug; preserve symbols.
target_compile_options(proto_ui_gui PRIVATE -O2)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(gui_automation_native OBJECT tests/automation_host.cpp)
    target_include_directories(gui_automation_native PRIVATE ${PROJECT_SOURCE_DIR}/platform ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(gui_automation_native PRIVATE PkgConfig::SDL2 project_compiler_settings)
    target_sources(
        protomate_m7 PRIVATE $<TARGET_OBJECTS:gui_automation_native>
                                               ${CMAKE_CURRENT_SOURCE_DIR}/integration/Host.cpp
    )
endif()

if(STM32_CORE STREQUAL "CM7")
    target_compile_options(proto_ui_gui PRIVATE -fno-rtti)
endif()
if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(hmi_tests tests/hmi_test.cpp)
    # The widget tests also exercise the engine, which calls back into our OS port.
    target_link_libraries(
        hmi_tests PRIVATE "$<LINK_GROUP:RESCAN,proto_ui_gui,touchgfx_support,touchgfx_engine>" GTest::gtest_main
    )
    runtime_attach(hmi_tests)
    add_test(NAME gui.hmi COMMAND hmi_tests)
    add_executable(gui_port_tests tests/graphics_test.cpp)
    target_link_libraries(gui_port_tests PRIVATE proto::ui::gui GTest::gtest_main touchgfx::engine)
    runtime_attach(gui_port_tests)
    add_test(NAME gui.graphics COMMAND gui_port_tests)
    add_executable(scene_service_tests tests/scene_service_test.cpp)
    target_link_libraries(scene_service_tests PRIVATE proto::ui::gui GTest::gtest_main)
    runtime_attach(scene_service_tests)
    add_test(NAME gui.scene3d.service COMMAND scene_service_tests)
    set_tests_properties(gui.scene3d.service PROPERTIES TIMEOUT 10)
    set_tests_properties(gui.graphics PROPERTIES TIMEOUT 10)
    add_library(gui_test_native OBJECT tests/native_host.cpp)
    target_include_directories(gui_test_native PRIVATE ${PROJECT_SOURCE_DIR}/platform)
    target_link_libraries(gui_test_native PRIVATE PkgConfig::SDL2)
    if(PROTOMATE_TEST_INSTRUMENTED)
        target_compile_definitions(gui_test_native PRIVATE GUI_TEST_INSTRUMENTED=1)
    endif()
    add_executable(gui_integration_tests tests/controller_test.cpp integration/Host.cpp $<TARGET_OBJECTS:gui_test_native>)
    target_link_libraries(gui_integration_tests PRIVATE proto::ui::gui touchgfx::engine)
    target_compile_definitions(gui_integration_tests PRIVATE RUNTIME_APPLICATION_THREAD_STACK_SIZE=32768U)
    runtime_attach(gui_integration_tests)
    add_test(NAME gui.integration COMMAND gui_integration_tests)
    add_test(NAME gui.presentation_timeout COMMAND gui_integration_tests)
    add_test(NAME gui.detail COMMAND gui_integration_tests)
    add_test(NAME gui.pages COMMAND gui_integration_tests)
    add_test(NAME gui.wheel COMMAND gui_integration_tests)
    add_test(NAME gui.messages COMMAND gui_integration_tests)
    set_tests_properties(gui.messages PROPERTIES TIMEOUT 20 ENVIRONMENT "SDL_VIDEODRIVER=dummy;GUI_TEST_MESSAGES=1")
    add_test(NAME gui.keyboard COMMAND gui_integration_tests)
    set_tests_properties(gui.keyboard PROPERTIES TIMEOUT 20 ENVIRONMENT "SDL_VIDEODRIVER=dummy;GUI_TEST_KEYBOARD=1")
    # Wheel events expire after 100 ms of wall time. Competing instrumented
    # processes can otherwise delay dispatch beyond that production limit.
    set_tests_properties(
        gui.wheel PROPERTIES RUN_SERIAL TRUE TIMEOUT 40 ENVIRONMENT "SDL_VIDEODRIVER=dummy;GUI_TEST_WHEEL=1"
    )
    set_tests_properties(gui.pages PROPERTIES TIMEOUT 65 ENVIRONMENT "SDL_VIDEODRIVER=dummy;GUI_TEST_PAGES=1")
    set_tests_properties(gui.detail PROPERTIES TIMEOUT 15 ENVIRONMENT "SDL_VIDEODRIVER=dummy;GUI_TEST_DETAIL=1")
    set_tests_properties(
        gui.presentation_timeout PROPERTIES TIMEOUT 10 ENVIRONMENT "SDL_VIDEODRIVER=dummy;GUI_TEST_STALL=1"
    )
    # Press feedback is a wall-clock performance qualification. Give these runs an idle test host.
    set_tests_properties(gui.integration PROPERTIES RUN_SERIAL TRUE TIMEOUT 35 ENVIRONMENT "SDL_VIDEODRIVER=dummy")
    set_tests_properties(gui.integration gui.pages gui.messages gui.keyboard PROPERTIES FIXTURES_SETUP hmi_frames)
    add_test(NAME gui.screenshots
             COMMAND ${Python3_EXECUTABLE} -m pytest -q -ra ${PROJECT_SOURCE_DIR}/scripts/tests/gui/test_screenshots.py
                     -o cache_dir=${PROJECT_BINARY_DIR}/pytest-cache/hmi
    )
    set_tests_properties(
        gui.screenshots PROPERTIES FIXTURES_REQUIRED hmi_frames TIMEOUT 20 ENVIRONMENT
                                   "HMI_CAPTURE_DIR=${CMAKE_CURRENT_BINARY_DIR}"
    )
    find_program(XVFB_RUN xvfb-run)
    if(XVFB_RUN)
        add_test(NAME gui.x11 COMMAND ${XVFB_RUN} -a -s "-screen 0 1600x900x24 -noreset" ${CMAKE_COMMAND} -E env
                                      SDL_VIDEODRIVER=x11 $<TARGET_FILE:gui_integration_tests>
        )
        # Exercise the real SDL/Mesa shared-library ABI, independently of the
        # dummy renderer. Keep its captures separate from the screenshot fixtures.
        file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/x11)
        set_tests_properties(
            gui.x11 PROPERTIES RUN_SERIAL TRUE TIMEOUT 30 WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/x11
        )
    endif()
endif()
