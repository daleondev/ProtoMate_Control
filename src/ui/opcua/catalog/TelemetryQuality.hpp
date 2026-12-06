#pragma once

#include "Annotations.hpp"
#include "ui/app/services/Types.hpp"
#include <open62541/types.h>

namespace ui::opcua::catalog
{
    class TelemetryQuality
    {
      public:
        void update(const services::Snapshot& state)
        {
            m_transport = transportStatus(state);
            m_configured = state.configured;
            m_robotConfigured = state.robot_configured;
            m_pose = state.pose_valid;
            m_cartesianPose = state.cartesian_pose_valid;
            m_feedback = state.feedback_valid;
            m_cartesianFeedback = state.cartesian_feedback_valid;
            for (unsigned i{}; i < m_axes.size(); ++i) {
                const auto& axis{ state.axes[i] };
                const auto& motor{ state.motor(i) };
                m_axes[i] = { .feedback = axis.valid && axis.referenced && state.configured,
                              .velocity = axis.velocity_valid };
                m_motors[i] = { .feedback = motor.valid, .velocity = motor.velocity_valid };
            }
        }

        [[nodiscard]] UA_StatusCode status(Quality policy, std::uint8_t channel) const
        {
            if (policy == Quality::Local) {
                return UA_STATUSCODE_GOOD;
            }
            if (m_transport != UA_STATUSCODE_GOOD) {
                return m_transport;
            }
            const auto sample{ [](bool valid) {
                return valid ? UA_STATUSCODE_GOOD : UA_STATUSCODE_BADNODATA;
            } };
            switch (policy) {
                case Quality::Telemetry:
                    return UA_STATUSCODE_GOOD;
                case Quality::Configured:
                    return m_configured ? UA_STATUSCODE_GOOD : UA_STATUSCODE_BADCONFIGURATIONERROR;
                case Quality::RobotConfigured:
                    return m_robotConfigured ? UA_STATUSCODE_GOOD : UA_STATUSCODE_BADCONFIGURATIONERROR;
                case Quality::AxisFeedback:
                    return sample(m_axes[channel].feedback);
                case Quality::AxisVelocity:
                    return m_configured ? sample(m_axes[channel].velocity)
                                        : UA_STATUSCODE_BADCONFIGURATIONERROR;
                case Quality::MotorFeedback:
                    return sample(m_motors[channel].feedback);
                case Quality::MotorVelocity:
                    return sample(m_motors[channel].velocity);
                case Quality::RobotPose:
                    return sample(m_pose);
                case Quality::CartesianPose:
                    return sample(m_cartesianPose);
                case Quality::RobotFeedback:
                    return sample(m_feedback);
                case Quality::CartesianFeedback:
                    return sample(m_cartesianFeedback);
                default:
                    return UA_STATUSCODE_BADINTERNALERROR;
            }
        }

      private:
        static UA_StatusCode transportStatus(const services::Snapshot& state)
        {
            if (!state.sequence) {
                return UA_STATUSCODE_BADWAITINGFORINITIALDATA;
            }
            if (!state.connected || state.failed) {
                return UA_STATUSCODE_BADNOCOMMUNICATION;
            }
            return state.fresh ? UA_STATUSCODE_GOOD : UA_STATUSCODE_UNCERTAINLASTUSABLEVALUE;
        }

        struct Channel
        {
            bool feedback{}, velocity{};
        };
        std::array<Channel, 3> m_axes{}, m_motors{};
        UA_StatusCode m_transport{ UA_STATUSCODE_BADWAITINGFORINITIALDATA };
        bool m_configured{}, m_robotConfigured{}, m_pose{}, m_cartesianPose{}, m_feedback{},
          m_cartesianFeedback{};
    };
}
