# Reservoir refilling

Refill hardware and automatic initiation are disabled by default. Existing
controllers need no new wiring. The YAML packages own GPIOs, relay writes,
ultrasonic requests, watchdog execution, restored settings, and HA entities.
`RefillState` owns deterministic eligibility, operation identity, progress,
monotonic runtime, fault state, and stop decisions. Neither Wi-Fi, Home Assistant,
nor wall-clock time participates in refill safety.

## Enable hardware

Example consuming configuration (pin a released revision containing this feature;
`main` is shown only to illustrate the existing remote-package convention):

```yaml
substitutions:
  id_prefix: tent_1
  name_prefix: "Tent 1"
  growbud_component_source: github://precisionfarms/growbud@main
  refill_relay_pin: GPIO25
  refill_relay_inverted: "true"
  refill_monitor_interval: 2s
  reservoir_read_timeout: 1s
  refill_no_flow_timeout: 30s
  refill_minimum_gain_gallons: "0.25"

packages:
  growbud:
    url: https://github.com/precisionfarms/growbud
    ref: main
    files:
      - growbud.yaml
      - packages/refill-relay.yaml
      # Optional; include only when wired and commissioned:
      - packages/refill-high-water.yaml
      - packages/refill-supply-low.yaml
```

The relay package sets `growbud.refill_hardware_enabled: true`; setting that flag
without a GPIO relay package fails validation. Relay substitutions are GPIO25
and inverted true by default. Float substitutions are `refill_high_water_pin`
(GPIO34), `refill_high_water_inverted` (false), `refill_supply_low_pin` (GPIO35),
and `refill_supply_low_inverted` (false). Do not include safety inputs without
wiring their external pull resistors. See [hardware](hardware.md).

## Settings and operation

Calibrate Reservoir Full and Empty with the actual corresponding water levels,
and set Reservoir Capacity for the installed container. Full distance must be
less than empty distance, both within 2–200cm. Volume uses the existing linear
reservoir conversion, so verify it against known volumes and reservoir geometry.
Manual editing and restored calibration numbers remain supported.

The following **illustrative commissioning values are not universally safe**:
20gal capacity, Refill Start Volume 5gal, Refill Stop Volume 18gal, Maximum Refill
Runtime 300s. All three refill numbers restore across reboots. Runtime is bounded
1–1800s; start must be nonnegative, below stop, and stop no greater than capacity.
Initial values use this example, but Automatic Refill remains off and startup
fault acknowledgment is required before any refill.

After irrigation ends, the existing settling delay (60s by default) completes.
The controller requests the existing asynchronous reservoir, pH, and EC readings.
Only that explicitly identified **post-irrigation reservoir** result can start an
automatic refill, when enabled and current volume is at or below start. Startup,
manual Read Reservoir, calibration, monitoring, and post-refill verification
results cannot start automatic refill. No idle reservoir polling is added.

Refill Pump requests a **new eligibility measurement** before a manual run. It
obeys the same safety checks but can run with Automatic Refill off and can start
above the automatic start threshold if still below target. Turning Refill Pump
off cancels pending eligibility as well as an active run. Turning Automatic
Refill off cancels an active automatic run, without stopping an eligible manual
run. Normal cancellation is not a fault. Use Stop Refill for immediate cancellation;
the dashboard confirms starting and acknowledging, not stopping.

While active, a fresh ultrasonic reading is requested every 2s. Change this with
`refill_monitor_interval` (250ms–10s); `reservoir_read_timeout` must be at least
100ms and shorter than the interval. Requests never overlap. Fresh validated raw
centimeters use the same conversion as displayed reservoir volume; the median
history is never used to delay a stop decision. One current reading at/above
target stops immediately. This conservative decision may stop early from a noisy
high-level echo; commissioning and an overflow cutoff remain necessary.

After a successful target stop, the relay is turned off first, monitoring ends,
the reservoir settles, and one final reservoir reading updates the display.
There are **no additional pH or EC requests**. The next normal post-irrigation
sequence captures chemistry changes. An invalid final read marks reservoir data
stale/unavailable and cannot restart filling.

No-flow checks require at least **0.25gal accumulated increase within 30s** by
default, using a progress window rather than requiring every sample to rise.
`refill_minimum_gain_gallons` and `refill_no_flow_timeout` (at least one monitoring
interval, at most 10min) configure this. For the illustrative 20gal/40cm calibration
span, 0.25gal corresponds to 0.5cm, above the 0.1cm display resolution. A pump must
exceed roughly 0.5gal/min over this window with enough margin for noise. Actual
ultrasonic repeatability, turbulence, geometry, capacity and pump flow may require
substantial adjustment. These defaults require physical validation, not an
assumption that every installation can detect that volume reliably.

## Stops, faults, and recovery

The local 100ms watchdog independently enforces bounded elapsed runtime, progress,
relay/state agreement, mutual exclusion and safety inputs. GPIO safety edges also
stop immediately. Time differences use unsigned monotonic arithmetic, including
millisecond wraparound. A separate acquisition deadline stops refilling if a raw
result never arrives; the native ultrasonic driver also reports no-echo failures.
The watchdog runs locally even when a delayed monitoring script does not finish.
Physical relay off is the first action on every refill stop path.

Refilling cannot begin while irrigation, settling, calibration, another refill,
another acquisition, an unsafe float, or a latched fault prevents it. Calibration
buttons are blocked while either pump runs. Calibration/capacity/threshold/runtime
edits during a pending or active refill turn the pump off and latch a fault.
Maximum runtime, failed acquisition, no progress, invalid configuration, high
water, supply depletion, relay inconsistency, or mutual-exclusion violations also
latch faults. A failed eligible refill measurement conservatively locks out even
when it fails before the pump has started. There is no automatic retry.

Manual and scheduled irrigation cannot start while refill is active or pending,
or while successful refill verification is settling. A due scheduled run retains
its due time while blocked. The next normal schedule evaluation after release
runs once, then schedules the next interval from that time; no backlog or duplicate
runs are generated. Existing once-per-minute schedule evaluation is retained.
Manual irrigation requests during refill are rejected rather than queued. A refill
fault stops refilling and does not block otherwise safe irrigation.

A restored byte stores the fault reason and changes only on faults/acknowledgment;
measurements do not write preferences. ESPHome preference writes may be delayed
and sudden loss can interrupt them. Therefore **every refill-enabled reboot
requires a conservative startup acknowledgment**, even after a clean shutdown.
The relay always initializes off and no operation resumes after reboot. If a
stored fault survived, its reason is retained; otherwise Startup lockout is shown.
This trades convenience for safety without assuming atomic/durable active-run
writes. A reboot without a persisted reason cannot distinguish an interrupted
run from a normal boot.

Reset Refill Fault turns the relay off, cancels pending/active operations, and
only clears the lockout if hardware conditions and refill configuration are safe.
It never requests a measurement or activates the pump. A new eligible
post-irrigation result or explicit new manual request is required afterward.
Fault text/status only publish when changed. Operation generations and retained
acquisition purposes reject late/cancelled callbacks. A cancelled physical
acquisition retains its busy slot until its callback drains it; if the driver
never returns, further acquisitions remain blocked until controller restart.

## Physical commissioning checklist

Start with an **unloaded relay or indicator**, not a connected refill pump.

- [ ] Confirm the exact module, full GPIO allocation, carrier wiring and PSRAM restrictions.
- [ ] Confirm refill relay pin, driver polarity, external inactive bias and normally-off power path.
- [ ] Verify relay off during cold startup, reset, reboot, brownout and controller power loss.
- [ ] Verify no refill GPIO/activation with the hardware package omitted.
- [ ] Calibrate full/empty distances and capacity; compare known volumes and raw echo repeatability.
- [ ] Set start/stop thresholds and runtime for the actual reservoir, pump rate and overflow headroom.
- [ ] Verify startup lockout, safe fault acknowledgment, and no activation from acknowledgment alone.
- [ ] Verify fresh-measurement manual activation and immediate active/pending cancellation.
- [ ] Verify automatic initiation only after irrigation and settling, at/below start.
- [ ] Verify target shutdown with representative turbulence and realistic sensor noise.
- [ ] Verify exact maximum-runtime shutdown, including a stalled monitoring script.
- [ ] Disconnect/obstruct the ultrasonic sensor during eligibility and during refill; verify off/latched fault.
- [ ] Prevent flow; verify no-flow shutdown. Test slow normal flow and noise; tune progress thresholds.
- [ ] Verify irrigation/refill exclusion for manual and scheduled starts, deferred once-only irrigation and recovery after faults.
- [ ] Verify calibration/setting changes stop refill and calibration cannot start during either pump run.
- [ ] Open high-water contact and disconnect its wire; verify immediate shutdown and latched fault.
- [ ] Open supply-low contact and disconnect its wire; verify shutdown, lockout and dry-run protection.
- [ ] Test the independent hardware overflow power cutoff without relying on the ESP32.
- [ ] Interrupt power during refill; verify no resume and lockout after reboot, including before preference writes flush.
- [ ] Verify HA pump state follows relay, changed-only status/fault publication, and both dashboard confirmations.
- [ ] Repeat local runtime, safety and cancellation tests without Wi-Fi or Home Assistant.
- [ ] Verify final reservoir-only verification and no additional chemistry requests after refill.

Connect the actual pump only after the unloaded tests pass; repeat applicable tests
with supervised, limited water volumes and containment. Do not perform unattended
water transfer until every applicable physical safety test has passed. No physical
hardware validation was performed as part of this implementation.
