add_library(proto_common_motion INTERFACE)
add_library(proto::common::motion ALIAS proto_common_motion)

target_sources(
    proto_common_motion
    INTERFACE Motor.hpp
              OperatingEnvelope.hpp
              Profile.hpp
              Profile.cpp
              Polynomial.cpp
              ProgressPath.hpp
              ProgressPath.cpp
              Trajectory.cpp
              PulseCursor.cpp
)
