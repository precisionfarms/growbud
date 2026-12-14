# Reservoir refill implementation report

Implemented December 14, 2026. No firmware was flashed and no physical hardware
or live Home Assistant instance was tested.

## Inspection and scope

Inspected `growbud.yaml`, `components/growbud/{__init__.py,growbud.h,growbud.cpp}`,
`components/pump_scheduler/*`, legacy `tent_controller_base.yaml`, all existing
Python/C++ tests, `tests/growbud_test_device.yaml`, `requirements-dev.txt`, the
project README, and both Home Assistant files. No applicable AGENTS.md was found.
The repository pins ESPHome 2026.11.2; no dependency pins were changed.

Changed files:

- `growbud.yaml`: entities, local watchdog, refill scripts, request purposes,
  setting-change stops, and irrigation/calibration guards.
- `components/growbud/growbud.h` and `.cpp`: request identity/cancellation/deadline,
  shared current-distance conversion, public calibration validation, and a
  backward-compatible scheduling block argument.
- `components/growbud/refill_state.h` and `.cpp` (new): deterministic refill logic.
- `components/growbud/__init__.py`: disabled hardware default, timing validation,
  GPIO reservations, classic ESP32 check and opt-in hardware validation.
- `packages/refill-relay.yaml`, `refill-high-water.yaml`, `refill-supply-low.yaml`
  (new): opt-in hardware only.
- `home-assistant/dashboard.yaml` and `README.md`: conditional refill section,
  Overview status, actual pump state, confirmed start/reset, immediate stop.
- Project `README.md`, `docs/hardware.md`, `docs/reservoir-refill.md`, and this report.
- `tests/refill_state_test.cpp`, `test_refill.py`, `run_cpp_tests.py`,
  `validate_remote_package.py`, and the two refill device fixtures (new).
- Existing `test_event_reservoir.py` and `test_chemistry.py`: regression assertions
  now distinguish startup/post-irrigation requests while preserving behavior.

No lighting/chemistry implementation or legacy UART functionality was changed.

## Architecture and state transitions

YAML controls real hardware, acquisition, preferences, watchdog execution and
entity publication. C++ makes deterministic state/eligibility/stop decisions.
Without the opt-in relay package no refill GPIO is declared, and the relay pointer
is null. The package binds the internal ALWAYS_OFF GPIO switch after setup.
There is one guarded relay-on path, following a successful fresh eligibility result.
Every refill stop path first writes relay off before refill logging/publication,
fault persistence or further requests.

| Event | Transition |
|---|---|
| Hardware disabled | Disabled; no activation possible |
| Refill-enabled boot | Relay off, pending/active operations cleared, Fault lockout |
| Safe acknowledgment | Fault cleared, pump off; new acquisition required |
| Automatic switch on, no operation | Idle |
| Eligible fresh post-irrigation volume <= start | Automatic Refilling |
| Manual on | Pending fresh eligibility; relay stays off |
| Eligible fresh manual result below stop | Manual Refilling, independent of automatic switch |
| Current raw-derived volume >= stop | Relay off; monitoring stops; settle and one verification read |
| Manual off / automatic off during automatic run | Relay off, pending operation cancelled; no new fault |
| Safety/runtime/configuration/progress/measurement failure | Relay off, Fault latched; no retries |

A separate pending flag and active flag distinguish waiting for manual eligibility
from a running pump. Request purposes distinguish startup, manual reservoir read,
full/empty calibration, post-irrigation, manual eligibility, monitoring and final
verification. Refill generations associate eligible results with the current
operation and invalidate results requested before cancellation/acknowledgment.
Turning Automatic Refill off also cancels a pending post-irrigation eligibility
read. A cancelled physical request retains its slot until its callback arrives,
so a late echo cannot be mistaken for a newer acquisition. Refill pending/active
state is cleared on failure; the cancelled hardware slot remains unavailable if
the driver never returns. Reboot is then required to recover that acquisition.

Only fresh post-irrigation results can start automatic refill. Raw validated
centimeters are converted through `ReservoirState`; median history remains for
display but never controls target shutdown. No periodic reservoir requests occur
outside active refill. Final verification requests no chemistry and cannot restart
refill. Existing asynchronous post-irrigation pH/EC requests remain unchanged.

The scheduler retains its due timestamp while blocked by pending/active refill or
successful refill settling. The next normal once-per-minute evaluation after
release executes once and establishes a new interval from that time; it does not
consume a due run while blocked or generate catch-up runs. Manual irrigation during
refill is rejected. Refill faults alone do not block safe irrigation.

## Hardware, entities and configuration

[Hardware documentation](hardware.md) contains the full GPIO inventory, source
references, wiring and module restrictions. New assignments are relay GPIO25,
optional high-water GPIO34 and optional supply-low GPIO35. Existing GPIO26
irrigation, GPIO27 lighting, GPIO32/33 ultrasound and GPIO18/19 I2C are retained.
GPIO1/3 remain system UART. GPIO16/17 are reserved for future pH UART; they are
unavailable on PSRAM WROVER modules and are not allocated here. GPIO22/23 retain
the legacy EC UART and are reserved for future EC provisioning. Both EZO circuits
continue normal I2C operation at pH 0x63 and EC 0x64. No existing pin conflict was
found for the proposed refill pins. Actual installed module/carrier remains to
be verified because no schematic or exact module marking is in the repository.

New entities: Automatic Refill, Refill Pump, Refill Start Volume, Refill Stop
Volume, Maximum Refill Runtime, Refill Status, Refill Fault Reason, Reset Refill
Fault, plus Refill Hardware Configured for conditional dashboard visibility.
Only the automatic switch and three user numbers restore. The manual switch
reflects actual GPIO relay callbacks and never restores an on request. The
internal relay is not exposed. Status/reason publish only on change.

New substitutions:

| Name | Initial value |
|---|---|
| `refill_relay_pin` | GPIO25, opt-in package only |
| `refill_relay_inverted` | true |
| `refill_monitor_interval` | 2s |
| `reservoir_read_timeout` | 1s |
| `refill_no_flow_timeout` | 30s |
| `refill_minimum_gain_gallons` | 0.25 |
| `refill_high_water_pin` / `_inverted` | GPIO34 / false, optional package |
| `refill_supply_low_pin` / `_inverted` | GPIO35 / false, optional package |

Start/stop/runtime defaults are illustrative 5gal / 18gal / 300s for a 20gal
reservoir. Thresholds, relay polarity, raw echo noise, progress resolution and
actual pump rates require commissioning. The [operating guide](reservoir-refill.md)
provides the full remote configuration example, ranges and rationale.

## Safety and persistence

The 100ms local watchdog enforces finite bounded runtime, unsigned wraparound-safe
elapsed time, relay agreement, irrigation exclusion, safety inputs, valid live
configuration, measurement deadline and progress window. Safety input callbacks
stop immediately on unsafe edges; only return-to-safe is delayed 100ms. Optional
inputs start unsafe until the first hardware state. GPIO34/35 need external pulls.
The default normally-closed contact wiring also treats broken wires as unsafe.

Configuration/calibration changes during pending or active refill stop and latch
a fault. Calibration cannot run while either pump runs, and pending calibration
prevents refill. Fault reasons have explicit stable stored numeric values.
A restored byte changes only when fault/acknowledgment state changes, avoiding
per-measurement flash writes. The existing ESPHome preference write interval is
unchanged. Sudden power loss may lose the most recent reason, so every enabled
boot conservatively locks out; an interrupted operation can never resume.
Acknowledgment leaves the pump off, cancels an operation if needed, rejects unsafe
hardware/invalid settings, and invalidates pre-acknowledgment acquisitions.

Independent hardware overflow cutoff, startup driver biasing, appropriate relay
power handling and independent dry-run protection remain installation requirements.
The ESP32 inputs and software do not replace that hardware.

## Automated validation

Final runs used **ESPHome 2026.11.2** with ESP-IDF 5.5.6, `esp32dev`:

| Check | Result |
|---|---|
| All Python tests, including existing regressions and new configuration tests | 58 passed |
| Existing `growbud_component_test` C++ executable | Passed |
| Existing `timezone_semantics` C++ executable | Passed |
| New `refill_state_test` C++ executable | Passed |
| Configuration, refill disabled | Passed |
| Configuration, refill enabled | Passed |
| Configuration, each optional safety input and both together | Passed |
| Configurable inversion and reserved/reused GPIO rejection | Passed |
| Unsupported ESP32 variant, unconfigured hardware and invalid timeout rejection | Passed |
| Full disabled firmware compilation | Passed |
| Full enabled firmware compilation, both safety inputs included | Passed |
| Git-package plus git external-component snapshot, disabled/enabled | Passed |
| Dashboard YAML parse and standard-card/action/confirmation structural assertions | Passed |
| `git diff --check` | Passed |

State tests exercise inclusive start threshold, target shutdown, invalid
calibration/capacity/threshold/runtime, failed/unavailable fresh measurements,
manual eligibility and cancellation, late/cancelled/generation-mismatched results,
excluded acquisition purposes, runtime wraparound, no-flow and noisy progress,
safety/configuration/relay faults, reset/startup/reboot lockout, raw versus median
conversion, overlapping acquisitions, and deferred once-only irrigation.
Python tests cover hardware/entity wiring, active-only monitoring, cancellation,
setting-change stops, relay-off ordering, persistence/publication wiring, input
polarity/debounce, optional configuration, unchanged chemistry acquisition and
conditional dashboard behavior. Real NVS power-loss behavior and live HA rendering
are not emulated and remain physical/integration commissioning checks.

Remote compatibility was tested with temporary git snapshots of these unpublished
files and a subprocess-only URL rewrite for the external-component source. Nothing
was pushed or published. The public GitHub branch does not receive these changes
until the owner publishes them; that deployment was not tested.

The current Intel macOS environment uses the ESPHome 2026.11.2 package with its
existing dependency environment after an upstream cryptography/aioesphomeapi
resolver conflict encountered during the preceding calibration work. No dependency
pins were altered here. All reported configuration, code generation and firmware
builds ran with 2026.11.2; a clean fully resolved install on this Intel environment
is not claimed.

## Firmware impact

ESPHome-reported usage, bytes. Baseline is the existing calibration-enabled
firmware before refill changes, same target/tool version. Enabled includes both
optional float inputs; differences also include fixture metadata/build identifiers.

| Build | Application flash | Static RAM | Flash delta | RAM delta |
|---|---:|---:|---:|---:|
| Before refill | 863,927 | 50,620 | — | — |
| Refill support, hardware disabled | 873,871 | 51,948 | +9,944 | +1,328 |
| Refill enabled + both inputs | 876,295 | 52,324 | +12,368 | +1,704 |

Enabled usage is 47.8% of the 1,835,008-byte application partition and 29.0% of
reported 180,736-byte RAM capacity. Hardware-disabled firmware includes refill
state/entities/guards but declares no refill GPIO. Compiled images remain under
ignored `tests/.esphome/build/` directories.

## Remaining physical validation and assumptions

No physical validation was performed. Follow the full checklist in
[refill commissioning](reservoir-refill.md#physical-commissioning-checklist),
starting with an unloaded relay/indicator. Verify the installed module and GPIOs,
relay bias/inversion and off behavior through resets/power loss, calibration and
known volumes, target/runtime/no-flow shutdown, sensor disconnection, manual and
automatic cancellation, both floats and broken wires, irrigation exclusion,
reboot lockout and preference timing, independent overflow/dry-run cutoff, local
operation without Wi-Fi/HA, and reservoir-only final verification. Do not transfer
water unattended before applicable tests pass.

Intentional conservative choices: every enabled reboot requires acknowledgment;
failed eligible refill measurements also lock out before a run starts; manual
irrigation during refill is rejected; a scheduled run resumes on the next existing
schedule evaluation; a permanently missing ultrasonic callback keeps acquisition
blocked until reboot. No nutrient dosing, solution-type distinction, UART
provisioning, protocol switching, or multiplexer controls were added.
