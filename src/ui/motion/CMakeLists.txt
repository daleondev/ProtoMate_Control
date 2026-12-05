add_library(proto_ui_motion INTERFACE)
add_library(proto::ui::motion ALIAS proto_ui_motion)

target_sources(
    proto_ui_motion
    INTERFACE Client.hpp
              Client.cpp
              ClientPrograms.cpp
              ClientHistory.cpp
              ClientControls.cpp
              ClientSupervision.cpp
              Axis.hpp
              AxisConversion.hpp
              AxisConversion.cpp
              ScaraKinematics.cpp
              RobotConfiguration.cpp
              Planner.cpp
              PlannerJog.cpp
              Robot.cpp
              RobotExecution.cpp
              RobotPresentation.cpp
              RobotSettings.cpp
              ../config/MotionProfile.cpp
              ../config/MotionSettingsStore.cpp
)

target_link_libraries(proto_ui_motion INTERFACE runtime::runtime pneumo::coroutines glaze::glaze)
# The electrical fixture has its own synthetic mechanics and never reads or writes the board's motion files.
if(RUNTIME_FILESYSTEM AND NOT GIGA_MOTION_API_TEST)
    target_compile_definitions(proto_ui_motion INTERFACE PROTOMATE_MOTION_FILEX=1)
else()
    target_compile_definitions(proto_ui_motion INTERFACE PROTOMATE_MOTION_FILEX=0)
endif()

if(TARGET runtime::filex_filesystem)
    target_link_libraries(proto_ui_motion INTERFACE runtime::filex_filesystem)
endif()
