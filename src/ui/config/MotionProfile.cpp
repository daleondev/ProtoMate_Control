#include "MotionProfile.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <glaze/json/generic.hpp>
#include <glaze/toml.hpp>
#include <limits>
#include <map>
#include <ranges>

namespace ui::config
{
    namespace
    {
        using namespace pnm::units;
        using namespace pnm::units::literals;
        namespace tr = ::motion::trajectory;
        using motion::RobotConfiguration;
        using motion::RobotModel;

        constexpr std::uint32_t SCHEMA_VERSION{ 1 };
        constexpr std::size_t HEX_DIGITS{ 16 }, MAX_ID_BYTES{ 64 };
        constexpr std::array<std::string_view, 3> JOINTS{ "shoulder", "elbow", "z" };
        constexpr glz::opts STRICT_TOML{ .format = glz::TOML, .error_on_missing_keys = true };
        constexpr double MISSING{ std::numeric_limits<double>::quiet_NaN() };
        // Glaze rejects overlong fixed arrays but otherwise accepts omitted trailing elements.
        constexpr std::array<double, 3> EMPTY_TRIPLE{ MISSING, MISSING, MISSING };

    }

    // Named schema types also have external linkage on Glaze's alternate reflection frontend.
    namespace toml
    {
        struct ReferenceFile
        {
            double seek_rpm{}, latch_rpm{}, timeout_s{};
        };
        struct RotaryFile
        {
            unsigned motor{};
            double motor_revs_per_joint_rev{};
            bool reversed{}, reference_forward{};
            double motor_reference_deg{}, joint_reference_deg{}, minimum_deg{}, maximum_deg{},
              velocity_deg_s{}, acceleration_deg_s2{}, deceleration_deg_s2{}, jerk_deg_s3{},
              maximum_seek_rpm{}, return_deg_s{};
            ReferenceFile reference{};
        };
        struct LinearFile
        {
            unsigned motor{};
            double motor_revs_per_output_rev{}, screw_lead_mm_per_rev{};
            bool reversed{}, reference_forward{};
            double motor_reference_deg{}, joint_reference_mm{}, minimum_mm{}, maximum_mm{}, velocity_mm_s{},
              acceleration_mm_s2{}, deceleration_mm_s2{}, jerk_mm_s3{}, maximum_seek_rpm{}, return_mm_s{};
            ReferenceFile reference{};
        };
        struct GeometryFile
        {
            double first_arm_mm{}, second_arm_mm{}, base_yaw_deg{}, tool_yaw_deg{}, minimum_bend_sine{};
            std::array<double, 3> base_origin_mm{ EMPTY_TRIPLE }, tool_offset_mm{ EMPTY_TRIPLE };
        };
        struct WorkspaceFile
        {
            std::array<double, 3> minimum_mm{ EMPTY_TRIPLE }, maximum_mm{ EMPTY_TRIPLE },
              work_origin_mm{ EMPTY_TRIPLE };
            double work_yaw_deg{};
        };
        struct HomingFile
        {
            std::array<std::string, 3> order{};
            double neutral_shoulder_deg{}, neutral_elbow_deg{}, neutral_z_mm{};
        };
        struct PlannerFile
        {
            double feed_mm_s{}, maximum_feed_mm_s{}, path_tolerance_mm{}, blend_tolerance_mm{},
              shoulder_blend_deg{}, elbow_blend_deg{}, z_blend_mm{};
        };
        struct JogFile
        {
            std::array<double, 3> rotary_steps_deg{ EMPTY_TRIPLE }, linear_steps_mm{ EMPTY_TRIPLE };
        };
        struct ProfileFile
        {
            std::uint32_t schema_version{}, revision{};
            std::string profile_id, purpose, expected_hardware;
            bool calibrated{};
            RotaryFile shoulder{}, elbow{};
            LinearFile z{};
            GeometryFile geometry{};
            WorkspaceFile workspace{};
            HomingFile homing{};
            PlannerFile planner{};
            JogFile jog{};
        };

        struct TuningFile
        {
            std::uint32_t schema_version{}, revision{};
            std::string profile_id, profile_fingerprint;
            ReferenceFile shoulder{}, elbow{}, z{};
            double shoulder_return_deg_s{}, elbow_return_deg_s{}, z_return_mm_s{}, feed_mm_s{};
            JogFile jog{};
        };

    }

    namespace
    {
        using namespace toml;
        constexpr double RETURN_FRACTION{ .25 }, ROUNDING_TOLERANCE_STEPS{ 1e-6 };
        constexpr std::array DEFAULT_ROTARY_STEPS{ .1_deg, 1_deg, 10_deg };
        constexpr std::array DEFAULT_LINEAR_STEPS{ .1_mm, 1_mm, 10_mm };

        template<class File>
        std::expected<File, std::string> decode(std::string_view text, std::size_t limit)
        {
            if (text.empty() || text.size() > limit || text.contains('\0')) {
                return std::unexpected("Empty, oversized or non-text TOML document");
            }
            File file{};
            if (const auto error{ glz::read<STRICT_TOML>(file, text) }) {
                return std::unexpected(glz::format_error(error, text));
            }
            // The typed TOML reader permits reassignment. The generic reader enforces unique table
            // and key declarations. Only parse the tree after verifying the bounded typed shape.
            std::map<std::string, glz::generic> tree{};
            if (const auto error{ glz::read_toml(tree, text) }) {
                return std::unexpected(glz::format_error(error, text));
            }
            return file;
        }

        bool positive(double value) { return std::isfinite(value) && value > 0; }

        std::expected<std::uint64_t, std::string> hexadecimal(std::string_view digits)
        {
            std::uint64_t value{};
            const auto result{ std::from_chars(digits.data(), digits.data() + digits.size(), value, 16) };
            if (digits.size() != HEX_DIGITS || result.ec != std::errc{} ||
                result.ptr != digits.data() + digits.size()) {
                return std::unexpected("Expected a 16-digit hexadecimal fingerprint");
            }
            return value;
        }

        std::uint64_t hash_bytes(std::string_view bytes)
        {
            constexpr std::uint64_t offset{ 14695981039346656037ULL };
            constexpr std::uint64_t prime{ 1099511628211ULL };
            std::uint64_t hash{ offset };
            for (char byte : bytes) {
                hash = (hash ^ static_cast<unsigned char>(byte)) * prime;
            }
            return hash;
        }
        ReferenceTuning reference(const ReferenceFile& file)
        {
            return { .seek = file.seek_rpm * 1_rpm,
                     .latch = file.latch_rpm * 1_rpm,
                     .timeout = file.timeout_s * 1_s };
        }
        ReferenceFile reference(const ReferenceTuning& values)
        {
            return { .seek_rpm = values.seek.get<AngularVelocityUnits::rpm>(),
                     .latch_rpm = values.latch.get<AngularVelocityUnits::rpm>(),
                     .timeout_s = values.timeout.get() };
        }
        void set_steps(MotionTuning& tuning, const JogFile& jog)
        {
            for (std::size_t i{}; i < tuning.rotary_steps.size(); ++i) {
                tuning.rotary_steps[i] = jog.rotary_steps_deg[i] * 1_deg;
                tuning.linear_steps[i] = jog.linear_steps_mm[i] * 1_mm;
            }
        }
        motion::CartesianPosition point(const std::array<double, 3>& values)
        {
            return { values[0] * 1_mm, values[1] * 1_mm, values[2] * 1_mm };
        }
        motion::AxisDirection direction(bool reversed)
        {
            return reversed ? motion::AxisDirection::OppositeToMotor : motion::AxisDirection::SameAsMotor;
        }
        bool valid_id(std::string_view id)
        {
            return !id.empty() && id.size() <= MAX_ID_BYTES && std::ranges::all_of(id, [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                       c == '_' || c == '-';
            });
        }

        void set_geometry(RobotConfiguration& c, const ProfileFile& f)
        {
            c.geometry = { .first_arm_length = f.geometry.first_arm_mm * 1_mm,
                           .second_arm_length = f.geometry.second_arm_mm * 1_mm,
                           .base_origin = point(f.geometry.base_origin_mm),
                           .base_yaw = f.geometry.base_yaw_deg * 1_deg,
                           .tool_offset = point(f.geometry.tool_offset_mm),
                           .tool_yaw = f.geometry.tool_yaw_deg * 1_deg,
                           .limits =
                             motion::ScaraKinematics::JointLimits{
                               .minimum = { .shoulder = f.shoulder.minimum_deg * 1_deg,
                                            .elbow = f.elbow.minimum_deg * 1_deg,
                                            .z = f.z.minimum_mm * 1_mm },
                               .maximum = { .shoulder = f.shoulder.maximum_deg * 1_deg,
                                            .elbow = f.elbow.maximum_deg * 1_deg,
                                            .z = f.z.maximum_mm * 1_mm } },
                           .minimum_bend_sine = f.geometry.minimum_bend_sine };
            c.workspace_minimum = point(f.workspace.minimum_mm);
            c.workspace_maximum = point(f.workspace.maximum_mm);
            c.work = { .origin = point(f.workspace.work_origin_mm), .yaw = f.workspace.work_yaw_deg * 1_deg };

            c.path_tolerance = f.planner.path_tolerance_mm * 1_mm;
            c.blend_tolerance = f.planner.blend_tolerance_mm * 1_mm;
            c.joint_blend_tolerance = { .shoulder = f.planner.shoulder_blend_deg * 1_deg,
                                        .elbow = f.planner.elbow_blend_deg * 1_deg,
                                        .z = f.planner.z_blend_mm * 1_mm };
        }

        std::expected<void, std::string> set_axes(MotionProfile& profile,
                                                  const ProfileFile& file,
                                                  const tr::Capabilities& hw)
        {
            auto& c{ profile.mechanics };
            const std::array motors{ file.shoulder.motor, file.elbow.motor, file.z.motor };
            const std::array forward{ file.shoulder.reference_forward,
                                      file.elbow.reference_forward,
                                      file.z.reference_forward };
            const std::array shaft_reference{ file.shoulder.motor_reference_deg,
                                              file.elbow.motor_reference_deg,
                                              file.z.motor_reference_deg };
            for (std::size_t j{}; j < JOINTS.size(); ++j) {
                if (motors[j] < 1 || motors[j] > motors.size()) {
                    return std::unexpected(std::format("{} motor must be 1, 2 or 3", JOINTS[j]));
                }
                const auto motor{ static_cast<std::uint8_t>(motors[j] - 1) };
                c.motor_for_joint[j] = motor;
                const auto* const order{ std::ranges::find(JOINTS, file.homing.order[j]) };
                if (order == JOINTS.end()) {
                    return std::unexpected("Homing order must name shoulder, elbow and z");
                }
                c.homing_order[j] = static_cast<std::uint8_t>(order - JOINTS.begin());
                if (forward[j] != bool(hw.reference_forward_mask & (1U << motor))) {
                    return std::unexpected(
                      std::format("{} reference direction disagrees with M4", JOINTS[j]));
                }
                // Compare coordinates on the actual pulse grid, including fractional M4 datums.
                const double steps{ (shaft_reference[j] * 1_deg).get() / hw.step_radians[motor] };
                if (!std::isfinite(steps) ||
                    std::abs(steps - hw.reference_steps[motor]) > ROUNDING_TOLERANCE_STEPS) {
                    return std::unexpected(std::format("{} shaft reference disagrees with M4", JOINTS[j]));
                }
                c.homing[j].configured = true;
                c.homing[j].positive = forward[j];
            }
            const std::array rotaries{ &file.shoulder, &file.elbow };
            for (std::size_t j{}; j < rotaries.size(); ++j) {
                const auto& r{ *rotaries[j] };
                if (!std::ranges::all_of(
                      std::array{
                        r.velocity_deg_s, r.acceleration_deg_s2, r.deceleration_deg_s2, r.jerk_deg_s3 },
                      positive)) {
                    return std::unexpected(
                      std::format("{} dynamic limits must be finite and positive", JOINTS[j]));
                }
                c.rotary[j] = { .motor_revolutions_per_axis_revolution = r.motor_revs_per_joint_rev,
                                .direction = direction(r.reversed),
                                .motor_reference = r.motor_reference_deg * 1_deg,
                                .axis_reference = r.joint_reference_deg * 1_deg };
                c.rotary_dynamics[j] = { .velocity = r.velocity_deg_s * 1_deg_s,
                                         .acceleration = r.acceleration_deg_s2 * 1_deg_s2,
                                         .deceleration = r.deceleration_deg_s2 * 1_deg_s2,
                                         .jerk = r.jerk_deg_s3 * 1_deg_s3 };
            }
            const auto& z{ file.z };
            if (!std::ranges::all_of(
                  std::array{ z.velocity_mm_s, z.acceleration_mm_s2, z.deceleration_mm_s2, z.jerk_mm_s3 },
                  positive)) {
                return std::unexpected("Z dynamic limits must be finite and positive");
            }
            c.linear = { .travel_per_output_revolution = z.screw_lead_mm_per_rev * 1_mm,
                         .motor_revolutions_per_output_revolution = z.motor_revs_per_output_rev,
                         .direction = direction(z.reversed),
                         .motor_reference = z.motor_reference_deg * 1_deg,
                         .axis_reference = z.joint_reference_mm * 1_mm };
            c.linear_dynamics = { .velocity = z.velocity_mm_s * 1_mm_s,
                                  .acceleration = z.acceleration_mm_s2 * 1_mm_s2,
                                  .deceleration = z.deceleration_mm_s2 * 1_mm_s2,
                                  .jerk = z.jerk_mm_s3 * 1_mm_s3 };
            return {};
        }

        void set_editing_limits(MotionProfile& profile, const RobotModel& model)
        {
            const auto limits{ model.jointLimits() };
            profile.maximum_return = { .shoulder = AngularVelocity::create(limits[0].velocity),
                                       .elbow = AngularVelocity::create(limits[1].velocity),
                                       .z = Velocity::create(limits[2].velocity) };
            const auto travel{ [&](unsigned joint) {
                return limits[joint].maximum - limits[joint].minimum;
            } };
            profile.maximum_rotary_step = Angle::create(std::min(travel(0), travel(1)));
            profile.maximum_linear_step = Distance::create(travel(2));
        }

        template<typename Quantity>
        bool valid_steps(const std::array<Quantity, 3>& values, double travel)
        {
            return positive(values[0].get()) && values[0] < values[1] && values[1] < values[2] &&
                   std::isfinite(values[2].get()) && values[2].get() <= travel;
        }

        std::expected<void, std::string> check(const MotionTuning& t,
                                               const MotionProfile& p,
                                               const RobotModel& model)
        {
            const auto& hw{ model.hardware() };
            const auto limits{ model.jointLimits() };
            const std::array speeds{ t.return_speed.shoulder.get(),
                                     t.return_speed.elbow.get(),
                                     t.return_speed.z.get() };
            for (std::size_t j{}; j < JOINTS.size(); ++j) {
                const auto m{ p.mechanics.motor_for_joint[j] };
                const auto& h{ t.reference[j] };
                const double hardware_maximum{ hw.step_radians[m] * hw.limits[m].velocity };
                if (!positive(p.maximum_seek[j].get()) || p.maximum_seek[j].get() > hardware_maximum) {
                    return std::unexpected(std::format("{} maximum seek exceeds M4 capability", JOINTS[j]));
                }
                if (!positive(h.seek.get()) || h.seek > p.maximum_seek[j]) {
                    return std::unexpected(std::format("{} seek exceeds its profile range", JOINTS[j]));
                }
                if (!positive(h.latch.get()) || h.latch >= h.seek) {
                    return std::unexpected(
                      std::format("{} latch must be positive and below seek", JOINTS[j]));
                }
                if (!positive(h.timeout.get()) ||
                    h.timeout.get() > ::motion::operating::MAX_PROGRAM_SECONDS) {
                    return std::unexpected(std::format("{} timeout must be positive and at most {} s",
                                                       JOINTS[j],
                                                       ::motion::operating::MAX_PROGRAM_SECONDS));
                }
                if (!positive(speeds[j]) || speeds[j] > limits[j].velocity) {
                    return std::unexpected(std::format("{} return speed exceeds its joint range", JOINTS[j]));
                }
            }
            if (!positive(p.maximum_feed.get()) || !positive(t.feed.get()) || t.feed > p.maximum_feed) {
                return std::unexpected("Cartesian feed exceeds its profile range");
            }
            const auto travel{ [&](std::size_t joint) {
                return limits[joint].maximum - limits[joint].minimum;
            } };
            if (!valid_steps(t.rotary_steps, std::min(travel(0), travel(1)))) {
                return std::unexpected(
                  "Rotary jog steps must increase from positive small to large within joint travel");
            }
            if (!valid_steps(t.linear_steps, travel(2))) {
                return std::unexpected(
                  "Linear jog steps must increase from positive small to large within Z travel");
            }
            return {};
        }
    }

    void apply_tuning(RobotConfiguration& mechanics, const MotionTuning& tuning)
    {
        for (std::size_t j{}; j < tuning.reference.size(); ++j) {
            mechanics.homing[j].seek = tuning.reference[j].seek;
            mechanics.homing[j].latch = tuning.reference[j].latch;
            mechanics.homing[j].timeout = tuning.reference[j].timeout;
        }
        mechanics.return_speed = tuning.return_speed;
        mechanics.feed = tuning.feed;
    }

    std::expected<MotionProfile, std::string> read_profile(
      std::string_view text,
      const tr::Capabilities& hardware,
      std::optional<RobotConfiguration::Purpose> required_purpose)
    {
        const auto result{ decode<ProfileFile>(text, MAX_PROFILE_BYTES) };
        if (!result) {
            return std::unexpected(result.error());
        }
        const auto& f{ *result };
        if (f.schema_version != SCHEMA_VERSION || !valid_id(f.profile_id) || f.revision == 0) {
            return std::unexpected("Invalid profile ID, revision or schema version");
        }
        // Hardware supplies Physical. The Linux simulator also accepts explicitly installed virtual profiles.
        const auto purpose{ required_purpose.value_or(f.purpose == "simulation"
                                                        ? RobotConfiguration::Purpose::Simulation
                                                        : RobotConfiguration::Purpose::Physical) };
        const bool physical{ purpose == RobotConfiguration::Purpose::Physical };
        if (f.purpose != (physical ? "physical" : "simulation") || (physical && !f.calibrated)) {
            return std::unexpected(physical ? "Physical robot requires a calibrated physical profile"
                                            : "Simulator requires a simulation profile");
        }
        const auto expected{ hexadecimal(f.expected_hardware) };
        if (!expected || *expected == 0 || *expected != hardware.hardware_fingerprint) {
            return std::unexpected("Profile hardware fingerprint disagrees with M4");
        }
        // Bind tuning to commissioning values, independent of comments and table ordering.
        const auto canonical{ glz::write_toml(f) };
        if (!canonical) {
            return std::unexpected("Could not fingerprint the robot profile");
        }
        MotionProfile profile{ .id = f.profile_id,
                               .revision = f.revision,
                               .fingerprint = hash_bytes(*canonical) };
        auto& mechanics{ profile.mechanics };
        mechanics.purpose = purpose;
        mechanics.calibrated = f.calibrated;
        mechanics.expected_hardware = *expected;
        const motion::JointPosition neutral{ .shoulder = f.homing.neutral_shoulder_deg * 1_deg,
                                             .elbow = f.homing.neutral_elbow_deg * 1_deg,
                                             .z = f.homing.neutral_z_mm * 1_mm };
        mechanics.neutral_position = neutral;
        set_geometry(mechanics, f);
        if (auto axes{ set_axes(profile, f, hardware) }; !axes) {
            return std::unexpected(axes.error());
        }
        profile.maximum_seek = { f.shoulder.maximum_seek_rpm * 1_rpm,
                                 f.elbow.maximum_seek_rpm * 1_rpm,
                                 f.z.maximum_seek_rpm * 1_rpm };
        profile.maximum_feed = f.planner.maximum_feed_mm_s * 1_mm_s;
        auto& tuning{ profile.defaults };
        tuning.reference = { reference(f.shoulder.reference),
                             reference(f.elbow.reference),
                             reference(f.z.reference) };
        tuning.return_speed = { .shoulder = f.shoulder.return_deg_s * 1_deg_s,
                                .elbow = f.elbow.return_deg_s * 1_deg_s,
                                .z = f.z.return_mm_s * 1_mm_s };
        tuning.feed = f.planner.feed_mm_s * 1_mm_s;
        set_steps(tuning, f.jog);
        apply_tuning(mechanics, tuning);
        try {
            const RobotModel model{ mechanics, hardware };
            if (physical && model.physicalAdmission() != tr::Error::None) {
                return std::unexpected("M4 coordinated motion unavailable");
            }
            const auto target{ model.toMotors(neutral) };
            const auto pose{ model.kinematics().forward(neutral) };
            const auto inside{ [](Distance coordinate, Distance low, Distance high) {
                return coordinate >= low && coordinate <= high;
            } };
            if (!pose ||
                !inside(pose->position.x, mechanics.workspace_minimum.x, mechanics.workspace_maximum.x) ||
                !inside(pose->position.y, mechanics.workspace_minimum.y, mechanics.workspace_maximum.y) ||
                !inside(pose->position.z, mechanics.workspace_minimum.z, mechanics.workspace_maximum.z)) {
                return std::unexpected("Neutral tool position lies outside the workspace");
            }
            const auto bounds{ model.motorLimits() };
            for (std::size_t m{}; m < target.size(); ++m) {
                const auto counts{ tr::quantize(target[m]) };
                if (!counts || static_cast<double>(*counts) < bounds[m].minimum ||
                    static_cast<double>(*counts) > bounds[m].maximum) {
                    return std::unexpected("Neutral position exceeds effective motor limits");
                }
            }
            set_editing_limits(profile, model);
            if (auto ok{ check(tuning, profile, model) }; !ok) {
                return std::unexpected(ok.error());
            }
        } catch (const std::exception& e) {
            return std::unexpected(e.what());
        }
        return profile;
    }

    std::expected<MotionProfile, std::string> plant_profile(const RobotConfiguration& configuration,
                                                            const tr::Capabilities& hardware)
    {
        if (configuration.purpose != RobotConfiguration::Purpose::Simulation) {
            return std::unexpected("Native plant profile expected");
        }
        try {
            const RobotModel model{ configuration, hardware };
            MotionProfile profile{ .id = "native-plant",
                                   .revision = 1,
                                   .fingerprint = model.fingerprint(),
                                   .mechanics = configuration };
            auto& tuning{ profile.defaults };
            const auto limits{ model.jointLimits() };
            tuning.return_speed = { .shoulder = AngularVelocity::create(RETURN_FRACTION * limits[0].velocity),
                                    .elbow = AngularVelocity::create(RETURN_FRACTION * limits[1].velocity),
                                    .z = Velocity::create(RETURN_FRACTION * limits[2].velocity) };
            tuning.feed = configuration.feed;
            profile.maximum_feed = configuration.feed;
            for (std::size_t j{}; j < JOINTS.size(); ++j) {
                const auto& h{ configuration.homing[j] };
                tuning.reference[j] = { .seek = h.seek, .latch = h.latch, .timeout = h.timeout };
                const auto m{ configuration.motor_for_joint[j] };
                profile.maximum_seek[j] =
                  AngularVelocity::create(hardware.step_radians[m] * hardware.limits[m].velocity);
            }
            tuning.rotary_steps = DEFAULT_ROTARY_STEPS;
            tuning.linear_steps = DEFAULT_LINEAR_STEPS;
            apply_tuning(profile.mechanics, tuning);
            set_editing_limits(profile, model);
            if (auto ok{ check(tuning, profile, model) }; !ok) {
                return std::unexpected(ok.error());
            }
            return profile;
        } catch (const std::exception& e) {
            return std::unexpected(e.what());
        }
    }

    std::expected<void, std::string> validate_tuning(const MotionTuning& tuning,
                                                     const MotionProfile& profile,
                                                     const tr::Capabilities& hardware)
    {
        try {
            return check(tuning, profile, RobotModel{ profile.mechanics, hardware });
        } catch (const std::exception& e) {
            return std::unexpected(e.what());
        }
    }

    std::expected<MotionTuning, std::string> read_tuning(std::string_view text,
                                                         const MotionProfile& profile,
                                                         const tr::Capabilities& hardware)
    {
        const auto result{ decode<TuningFile>(text, MAX_TUNING_BYTES) };
        if (!result) {
            return std::unexpected(result.error());
        }
        const auto& f{ *result };
        const auto binding{ hexadecimal(f.profile_fingerprint) };
        if (f.schema_version != SCHEMA_VERSION || !binding || *binding != profile.fingerprint ||
            f.profile_id != profile.id || f.revision != profile.revision) {
            return std::unexpected("Tuning has an incompatible schema or robot profile");
        }
        MotionTuning tuning{ .reference = { reference(f.shoulder), reference(f.elbow), reference(f.z) },
                             .return_speed = { .shoulder = f.shoulder_return_deg_s * 1_deg_s,
                                               .elbow = f.elbow_return_deg_s * 1_deg_s,
                                               .z = f.z_return_mm_s * 1_mm_s },
                             .feed = f.feed_mm_s * 1_mm_s };
        set_steps(tuning, f.jog);
        if (auto ok{ validate_tuning(tuning, profile, hardware) }; !ok) {
            return std::unexpected(ok.error());
        }
        return tuning;
    }

    std::expected<std::string, std::string> write_tuning(const MotionTuning& tuning,
                                                         const MotionProfile& profile)
    {
        TuningFile file{ .schema_version = SCHEMA_VERSION,
                         .revision = profile.revision,
                         .profile_id = profile.id,
                         .profile_fingerprint = std::format("{:016x}", profile.fingerprint),
                         .shoulder = reference(tuning.reference[0]),
                         .elbow = reference(tuning.reference[1]),
                         .z = reference(tuning.reference[2]),
                         .shoulder_return_deg_s =
                           tuning.return_speed.shoulder.get<AngularVelocityUnits::deg_s>(),
                         .elbow_return_deg_s = tuning.return_speed.elbow.get<AngularVelocityUnits::deg_s>(),
                         .z_return_mm_s = tuning.return_speed.z.get<VelocityUnits::mm_s>(),
                         .feed_mm_s = tuning.feed.get<VelocityUnits::mm_s>() };
        for (std::size_t i{}; i < tuning.rotary_steps.size(); ++i) {
            file.jog.rotary_steps_deg[i] = tuning.rotary_steps[i].get<AngleUnits::deg>();
            file.jog.linear_steps_mm[i] = tuning.linear_steps[i].get<DistanceUnits::mm>();
        }
        std::string text{};
        if (const auto error{ glz::write_toml(file, text) }) {
            return std::unexpected(glz::format_error(error, text));
        }
        return text;
    }
}
