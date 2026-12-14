# PrecisionFarms Controller hardware

The validation target is classic ESP32 (`esp32dev`, ESP-IDF), with the exposed
GPIOs of a WROOM-class module. The repository contains no PCB schematic or exact
installed module part number. Confirm the module marking and carrier wiring
before assembly. Refill configuration validation rejects other ESP32 variants.

| GPIO | Assignment | Firmware status |
|---|---|---|
| 1 / 3 | System UART TX / RX | Logger / programming; reserved |
| 16 / 17 | Future pH UART TX / RX | Reserved, unused in this milestone |
| 18 / 19 | Shared I2C SDA / SCL | Existing EZO bus `bus_a` |
| 22 / 23 | Future EC UART TX / RX | Existing legacy `ec_uart`, 9600 baud |
| 25 | Refill relay | Opt-in `packages/refill-relay.yaml` |
| 26 | Irrigation relay | Existing, active-low, internal, ALWAYS_OFF |
| 27 | Lighting SSR | Existing assignment retained |
| 32 / 33 | Ultrasonic trigger / echo | Existing configurable assignments |
| 34 | High-water safety float | Optional, input-only, external pull resistor |
| 35 | Supply low-water float | Optional, input-only, external pull resistor |

GPIO25 is output-capable and unused by the existing canonical package. GPIO34/35
are available inputs on the validation target. The complete board must be
checked for carrier-level conflicts. ESPHome catches pin reuse; the GrowBud
validator additionally rejects refill assignments on reserved bus, UART, pump,
lighting, and ultrasonic pins. Keep the reserved UART pins available even when
not connected.

GPIO16/17 are **not available for general use on PSRAM-equipped WROVER modules**.
The WROOM/DevKit target exposes them, but `esp32dev` alone cannot prove which
physical module is installed. Future pH UART provisioning requires a compatible
module/carrier; do not assume WROVER compatibility. See Espressif's
[DevKitC module restrictions](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html)
and [GPIO restrictions](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/peripherals/gpio.html).

## Atlas Scientific circuits and legacy UART

Both EZO circuits continue operating on shared SDA18/SCL19: pH at 0x63 (99), EC
at 0x64 (100). No acquisition, chemistry calibration, or I2C behavior is changed.
The existing `ec_uart` on TX22/RX23 and the confirmed dashboard UART-to-I2C
maintenance command are retained: the command sends `I2C,100` over the UART to a
circuit that is already in UART mode. The existing EZO `Baud,9600` command is also
retained. These are legacy maintenance capabilities, not an implemented automatic
provisioning path. `tent_controller_base.yaml` is a legacy configuration, not the
canonical package, and is not changed.

Future replacement-circuit identification/provisioning reserves TX16/RX17 for
pH and TX22/RX23 for EC. EZO UART and I2C modes share physical signal pins.
Appropriate hardware switching or electrical isolation must separate them from
the shared I2C bus before driving UART signals. Do not wire two active interfaces
to those circuit pins. This milestone adds no provisioning, protocol switching,
or multiplexer control.

## Refill relay

Include the relay package explicitly. The default proposed output is GPIO25,
active-low (`refill_relay_inverted: "true"`), with `ALWAYS_OFF`. The internal
relay is never exposed to Home Assistant. Without that package, no refill GPIO
is configured; a null relay binding and disabled hardware flag prevent activation.
Changing the pin or polarity requires recompiling and commissioning the board.

Use a rated relay/driver, suitable pump power supply, suppression for inductive
loads, and protection appropriate to the pump. Do not power the pump from a
GPIO. Arrange a normally-off power path. **External biasing must hold the driver
inactive while the ESP32 pins are high impedance during startup, reset, brownout,
or loss of controller power.** For an active-low driver this usually requires
an appropriate pull-up and compatible driver interface; verify the actual board.
Software restore settings cannot control pins before firmware initialization.

HC-SR04 ECHO remains level shifted from 5V to approximately 3.3V. Use common
grounds and suitable wiring segregation for pumps and sensor signals.

## Optional float inputs

Include either or both safety packages. Defaults are GPIO34 (high water) and
GPIO35 (supply low). Both are input-only without internal pull-ups/pull-downs.
Use an **external 10k pull-up to 3.3V** and a normally-closed safe-state contact to
ground. The contact opens on unsafe water level; a broken signal wire then also
reads unsafe. Never apply 5V to these GPIOs. Confirm the float's orientation and
contact state at each water level; reverse its mechanics or configure polarity
if necessary. Each pin and inversion has a substitution in its package.

Unsafe edges stop refilling immediately in the input callback. Return-to-safe
edges require 100ms of stability; no delayed-on debounce postpones shutdown.
Inputs are treated as unsafe until their first actual state arrives. A single
unsafe edge latches a fault, avoiding repeated starts from contact chatter.
A short to ground can defeat this wiring; it is not a certified safety circuit.

An **independent hardware overflow cutoff capable of removing refill pump power
is required for unattended commercial deployment**. ESP32 floats and software
monitoring are additional checks, not substitutes. Provide appropriate independent
pump dry-run protection as well: a supply float, motor protection, and pump-rated
controls appropriate to the installation. No-flow software alone cannot guarantee
pump protection.

See [refill commissioning](reservoir-refill.md) before connecting a water pump.
