#pragma once
#include "../Annotations.hpp"
#include "../Call.hpp"
#include "../Quantity.hpp"
#include "../Requests.hpp"

namespace ui::opcua::catalog
{
    struct Robot
    {
        [[= Method{ "Existing Cartesian velocity jog; timed or supervised held motion" }]] static Receipt jog(
          CommandCall& c,
          [[= Field{ "Validated command parameters" }]] CartesianJog motion)
        {
            return c.submit(motion.command());
        }
        [[= Method{ "Reference all axes in the configured sequence" }]] static Receipt home(CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::RobotHome });
        }
        [[= Method{ "Stop the owning robot job" }]] static Receipt stop(CommandCall& c)
        {
            return c.submit({ .kind = services::Kind::Stop });
        }

        [[= Method{ "Existing application JointRelative operation; no automatic preemption" }]] static Receipt
          moveJointsRelative(CommandCall& c,
                             [[= Field{ "Validated command parameters" }]] RobotMove<false> motion)
        {
            return c.submit(motion.command(services::Kind::JointRelative));
        }
        [[= Method{ "Existing application JointAbsolute operation; no automatic preemption" }]] static Receipt
          moveJointsAbsolute(CommandCall& c,
                             [[= Field{ "Validated command parameters" }]] RobotMove<false> motion)
        {
            return c.submit(motion.command(services::Kind::JointAbsolute));
        }
        [[= Method{ "Existing application PointRelative operation; no automatic preemption" }]] static Receipt
          movePointRelative(CommandCall& c,
                            [[= Field{ "Validated command parameters" }]] RobotMove<true> motion)
        {
            return c.submit(motion.command(services::Kind::PointRelative));
        }
        [[= Method{ "Existing application PointAbsolute operation; no automatic preemption" }]] static Receipt
          movePointAbsolute(CommandCall& c,
                            [[= Field{ "Validated command parameters" }]] RobotMove<true> motion)
        {
            return c.submit(motion.command(services::Kind::PointAbsolute));
        }

        [[= Variable{ "Referenced commanded joints", Quality::RobotPose }]] JointPosition commanded_joints{};
        [[= Variable{ "CommandedTCP",
                      "Commanded work-frame TCP from forward kinematics",
                      Units::mm,
                      Quality::CartesianPose }]] std::array<pnm::units::Distance, 3>
          commanded_tcp{};
        [[= Variable{ "Commanded work-frame yaw from forward kinematics",
                      Units::deg,
                      Quality::CartesianPose }]] pnm::units::Angle commanded_yaw{};
        [[= Variable{ "A referenced commanded joint pose is available" }]] bool pose_valid{};
        [[= Variable{
          "A referenced commanded Cartesian solution is available" }]] bool cartesian_pose_valid{};
        [[= Variable{
          "A valid estimated Cartesian feedback solution is available" }]] bool cartesian_feedback_valid{};
        [[= Variable{ "Estimated feedback joints: degrees, degrees, millimetres",
                      Quality::RobotFeedback }]] JointPosition joints{};
        [[= Variable{ "EstimatedTCP",
                      "Mixed encoder/driver-phase estimate; not fully measured TCP",
                      Units::mm,
                      Quality::CartesianFeedback }]] std::array<pnm::units::Distance, 3>
          tcp{};
        [[= Variable{ "DerivedYaw",
                      "Derived yaw, not an independent axis",
                      Units::deg,
                      Quality::CartesianFeedback }]] pnm::units::Angle yaw{};
        [[= Variable{ "FeedbackValid", "Configuration, reference and feedback are valid" }]] bool valid{};
        [[= Variable{ "Geometry/workspace configuration is present" }]] bool configured{};

        void updatePose(const services::Snapshot& state)
        {
            pose_valid = state.pose_valid;
            cartesian_pose_valid = state.cartesian_pose_valid;
            cartesian_feedback_valid = state.cartesian_feedback_valid;
            if (pose_valid) {
                commanded_joints = JointPosition::fromSI(state.commanded);
            }
            if (cartesian_pose_valid) {
                commanded_tcp = from_wire<Units::mm>(state.tcp);
                commanded_yaw = from_wire<Units::deg>(state.yaw);
            }
            valid = state.feedback_valid;
            configured = state.robot_configured;
            if (state.feedback_valid) {
                joints = JointPosition::fromSI(state.feedback);
            }
            if (state.cartesian_feedback_valid) {
                tcp = from_wire<Units::mm>(state.feedback_tcp);
                yaw = from_wire<Units::deg>(state.feedback_yaw);
            }
        }
    };
}
