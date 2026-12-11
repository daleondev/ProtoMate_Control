# HAL Architecture

The HAL (`platform/hal`) provides peripheral access and device behavior. Robot motion planning, homing policy, gearing, kinematics and CLI commands belong to the application modules in `src/io`, `src/ui` and `src/common`. Thread scheduling, the C++ runtime and filesystem integration belong to `platform/runtime`.

## Layers and responsibilities

Paths in this table are relative to [`platform/hal`](../../platform/hal).

| Location | Responsibility | Dependencies within the HAL |
| --- | --- | --- |
| `drivers/itf` | Peripheral capability interfaces (`ISpi`, `IUart`, `IDigitalInput`, etc.) and their configuration/value types | Other driver contracts and common `util` |
| `drivers/impl/stm32`, `drivers/impl/linux` | Concrete classes implementing those interfaces using the selected platform | Driver contracts, driver helpers and platform support |
| `drivers/impl` | Shared step-generator/output algorithms | Driver contracts, helpers and the internal `StepHardware` backend boundary |
| `drivers/factory` | Select a backend, validate a supported resource/route, claim ownership and return its interface | Driver implementations and other driver factories |
| `devices/itf` | Device capabilities such as `IMotorFeedback`, `IStepperDriver`, `IButton` and `ILed` | Device/driver contracts and common `util` |
| `devices/impl` | Device behavior and protocols: TMC2209, DM542T, LAN9253, feedback, button and LED adapters | Injected driver interfaces and device helpers |
| `devices/factory` | Construction that differs by platform, currently TMC2209 transport/model composition | Driver factories and the selected device model |
| `board/board.hpp`, `board/arduino_giga/board.cpp`, `board/linux/board.cpp` | Translate robot/board roles into pins, peripherals, driver addresses and device compositions | Public factories and portable device implementations |
| `core` | Expose resources belonging to the executing processor (`M4`, `M7`, or `Host`); select its status LED and runtime timer | Board factories and capability contracts |
| `hal.hpp/.cpp`, `stm32`, `linux` | Platform startup, console, panic handling, interrupt dispatch and platform synchronization | Selected platform/vendor facilities |
| `util`, `drivers/util`, `devices/util` | Common result types or helpers private to their respective layer | Same-layer or lower-level contracts; never board/application policy |

Each compiled layer has its own target. The public dependency chain is:

```text
platform::hal → hal::core → hal::board → hal::devices → hal::drivers
```

Each target compiles only its own sources; CMake selects the STM32 or Linux backend. GIGA provides onboard resources plus M4 motor timers/DMA, USART2, reference/diagnostic inputs and feedback. The Linux board composition supplies virtual resources for device regression tests; it does not define GIGA motor wiring. The Linux step and encoder workers are compiled as `hal_linux_services` objects using the runtime's C++ ABI and included in `hal_drivers`. Their opaque service objects keep that ABI boundary out of public interfaces.

### Design boundaries and conventions

- Interfaces and public factory headers contain no vendor handles, platform headers or board wiring. Configuration types live beside the interface, so an implementation never needs a factory header to obtain its own types. [`GpioTypes.hpp`](../../platform/hal/drivers/itf/GpioTypes.hpp) contains GPIO values and configuration; the actual input/output interfaces are separate.
- Concrete classes are declared in `.hpp` files and implemented in matching `.cpp` files. Coherent families can share a pair, as `GpioInput` and `GpioOutput` do in `Gpio.hpp/.cpp`. Shared algorithms stay in the common implementation directory; platform models stay in `impl/linux`. Small inline methods and template helpers remain in headers. Helper directories and namespaces consistently use **`util`**: `hal::util` for common/driver helpers and `hal::device::util` for device helpers.
- Device behavior uses injected interfaces and contains no peripheral selection or MCU register access. The explicit platform exception is synchronization: `InterruptGuard`, `Mutex` and `ThreadMutex` protect callbacks and shared state. TMC2209 and LAN9253 protocol classes can be concrete portable classes; capability interfaces are introduced where callers need interchangeable implementations. `IConfigurableStepperDriver` extends `IStepperDriver` with optional configuration.
- The board layer defines wiring and composes those objects. It contains no host simulation registry or simulated register behavior. The Linux TMC2209 device factory attaches `Tmc2209Model` to a generic UART; tests can instead construct and inject their own model/transport. Generic SPI/UART drivers contain no motor or EtherCAT protocol. `hal.hpp` is the startup/vendor bridge and is not a header for ordinary device implementations or public contracts.

## Core catalog and resource ownership

Application entry points and runtime counter setup use `hal::core`:

```cpp
auto led = hal::core::create_status_led();
auto timer = hal::core::create_runtime_timer();
constexpr auto processor = hal::core::id(); // Id::M4, Id::M7, or Id::Host
```

`hal::core` uses `util::executing_core()` to select the compile-time construction catalog in [`core/Catalog.hpp`](../../platform/hal/core/Catalog.hpp). Each annotated entry lists the available roles and the board factories that create them:

```cpp
[[= util::Core::M4]] static constexpr Devices m4{
    .runtime_timer = [] { return board::create_timer(timer::Peripheral::Tim5); },
    .rtc = board::create_rtc,
    .rng = board::create_rng,
    .intercore_channel = board::create_intercore_channel,
};
```

Omitted roles are unavailable: their core factory returns `nullptr` (or an array of null pointers for the driver set). Reflection selects the entry at compile time and rejects missing or duplicate assignments for the selected processor. No device is constructed by reading the catalog.

- **M4** owns TIM5, all motor factories, shared RTC/RNG, and its local inter-core endpoint. It has no physical LED or button.
- **M7** owns TIM12, green/PJ13, red/PI12, blue/PE3, the user button/PC13, shared RTC/RNG, and its local inter-core endpoint. It has no motor factories. M7's runtime owns internal-flash file storage; QSPI remains reserved for executable images and assets.
- **Host** (`Core::Host`) retains virtual board devices for host tests: its own runtime timer, RTC/RNG, error LED and button, with no status LED or hardware peer channel. The board can still construct its virtual LEDs independently of those roles.

IO and UI are application names, not HAL identities.

`hal::board` only describes physical wiring and construction. It has no core parameter, core identity include or ownership policy. For example, `board::create_led(LedId::Red)` is available independently of the caller. GPIO and timer factories likewise select hardware without consulting core assignments. Application/runtime code uses `hal::core` to respect the catalog; direct board/driver access is intentionally unrestricted and must not operate a resource concurrently owned by another processor. Existing per-image resource leases and cross-core synchronization for shared devices remain in place.

Timer factories expose initialized TIM5 and TIM12 to either image. They wrap the peripheral without resetting it; CubeMX/platform startup still initializes the hardware once. Changing a catalog assignment that moves peripheral initialization or interrupts also requires updating that startup configuration. Motor wiring and startup behavior are listed in [GIGA hardware and bring-up](../hardware/giga-bringup.md#motor-and-ethercat-wiring). SPI5 is prepared for EtherCAT.

## Factories and resource selection

Configurable factories take a typed `Configuration` describing hardware resources. GPIO selects pins; buses select a peripheral; PWM/encoder configurations select a peripheral and its pin/channel route. Device roles and wiring choices belong to `hal::board`, not to the transport drivers.

```cpp
auto spi = hal::spi::create({ .peripheral = hal::spi::Peripheral::Spi5 });
auto uart = hal::uart::create({
    .peripheral = hal::uart::Peripheral::Usart2,
    .transport = { .local_echo = true, .settle_time = std::chrono::milliseconds{1} }
});
auto timer = hal::timer::create({ .peripheral = hal::timer::Peripheral::Tim5 });
auto pwm = hal::pwm::create({
    .timer = hal::timer::Peripheral::Tim1,
    .channel = hal::timer::Channel::Channel1,
    .pin = { hal::gpio::Port::E, 9 }
});
auto encoder = hal::encoder::create({
    .timer = hal::timer::Peripheral::Tim3,
    .a = { hal::gpio::Port::B, 4 }, .b = { hal::gpio::Port::A, 7 }
});
```

On current GIGA hardware, onboard GPIO, per-core timers, serialized RTC/RNG access and the inter-core channel are available. M4 owns TIM5; M7 owns TIM12 and USB CDC. RTC and RNG are shared through hardware-semaphore protection. Motor peripherals use TIM2/TIM3/TIM6/TIM7, DMA1 and USART2 on M4. SPI5 is prepared for EtherCAT, and TIM8 drives the display backlight. M7's runtime mounts the internal-flash volume. Native Ethernet remains unassigned.

Linux provides virtual peripheral resources and device models for regression tests. Its board composition does not claim physical wiring. Construction never starts motion; owners must explicitly start devices and manage their callbacks. Bus exclusivity and device-level transaction serialization remain separate responsibilities.

Operations report failures using `hal::util::Result` and `std::error_code`. The STM32 HAL-status conversion lives in `stm32/HalResult.hpp`; Linux failures use standard error codes or the host's `errno`. Callback context and permitted operations are specified on each interface. STM32 interrupt callbacks must be short and nonblocking; callers must respect callback lifetime and unregister/stop requirements before releasing their dependencies.

## Checking the structure

[`verify_hal_architecture.py`](../../cmake/tests/verify_hal_architecture.py) checks production includes, helper naming, interface/factory boundaries, selected platform sources and CMake source ownership. It is registered as `hal.architecture` in the Linux CTest suite. Both platform selections can be checked explicitly after configuring them:

```sh
python3 cmake/tests/verify_hal_architecture.py --source . --build build/debug-linux
python3 cmake/tests/verify_hal_architecture.py --source . --build build/giga-io-debug --platform stm32
python3 cmake/tests/verify_hal_architecture.py --source . --build build/giga-ui-debug --platform stm32
ctest --test-dir build/debug-linux --output-on-failure
```

Host device tests verify software behavior. Electrical timing and peripheral ownership require separate hardware validation as each subsystem is ported.
