"""Check link images: the embedded ELF is data, not a mixed C++ ABI."""

import subprocess


def test_native_and_controller_link_isolation(simulator, m4, m7, request):
    def symbols(path):
        return subprocess.check_output(
            [request.config.getoption("nm"), "--defined-only", "--demangle", path], text=True
        )

    host = symbols(simulator)
    io = symbols(m4)
    ui = symbols(m7)
    for required in (
        "simulation::Machine::execute",
        "simulation::Session::start",
        "simulation::assets::m4_image()",
        "simulation::assets::m7_image()",
    ):
        assert required in host, f"native simulation is missing {required}"
    for forbidden in ("_tx_thread_schedule", "simulation::client::call", "touchgfx::", "runtime::thread::"):
        assert forbidden not in host, f"controller runtime leaked into native application: {forbidden}"
    for image, local, peer in ((io, "io", "ui"), (ui, "ui", "io")):
        for required in ("simulation::client::call", "icc::InterCoreTransport::", f"{local}::Application::"):
            assert required in image, f"{local} image is missing {required}"
        for forbidden in (
            f"{peer}::Application::",
            "icc::InProcessTransport::",
            "simulation::Machine::",
            "simulation::Session::",
            "simulation::viewer::",
            "simulation::assets::",
            "SimulatedStepHardware::",
            "Tmc2209Model::",
            "simulation::CollisionMesh::",
            "simulation::ContactSensors::",
            "simulation::Kinematics::",
            "Assimp::",
        ):
            assert forbidden not in image, f"{forbidden} leaked into {local} image"

    assert "simulation::viewer::ModelAsset::read(" in host, "native viewer must use the model importer"
    assert "runtime_filex_initialize" not in io, "M4 must not mount the filesystem"
    assert "runtime_filex_initialize" in ui, "M7 owns persistent media"
    assert "simulation::ControllerLink::" in ui and "simulation::ControllerLink::" not in io
    for required in (
        "ui::motion::RotaryAxisConversion::toAxisPosition",
        "ui::motion::LinearAxisConversion::toAxisPosition",
    ):
        assert required in host and required in ui, f"pure shared conversion missing: {required}"

    native_tests = request.config.getoption("native_test")
    assert native_tests, "Supply --native-test executables (CTest does this automatically)"
    for executable in native_tests:
        image = symbols(executable)
        assert "testing::InitGoogleTest" in image, executable
        for forbidden in ("_tx_thread_schedule", "runtime_libstdcxx_initialize", "simulation::client::call"):
            assert forbidden not in image, f"ThreadX runtime leaked into {executable}: {forbidden}"
