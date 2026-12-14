# GrowBud

`growbud.yaml` is the canonical ESPHome package for GrowBud controllers.

```yaml
substitutions:
  id_prefix: tent_1
  name_prefix: "Tent 1"
  growbud_component_source: github://precisionfarms/growbud@main
  reservoir_trigger_pin: GPIO32
  reservoir_echo_pin: GPIO33

packages:
  growbud:
    url: https://github.com/precisionfarms/growbud
    ref: main
    files: [growbud.yaml]
```

GrowBud uses ESPHome's build-environment timezone by default. When ESPHome runs
in the same correctly configured Home Assistant environment, no second timezone
setting is needed. ESPHome converts that timezone to a DST-aware POSIX rule and
embeds it in the firmware, while SNTP remains the independent source of current
time.

If firmware is built on a machine whose timezone differs from the grow site,
override the package's time component explicitly:

```yaml
time:
  - id: !extend growbud_time
    timezone: America/Denver
```

Use a local [TZ database](https://en.wikipedia.org/wiki/List_of_tz_database_time_zones)
region such as `America/Denver` or `Europe/London`. Rebuild and install the
firmware after changing the timezone.

`growbud.yaml` loads the reusable `growbud` external component from the same
GitHub repository. When pinning the package to a release tag, also set
`growbud_component_source` to that tag so the YAML package and component stay
on the same version, for example `github://precisionfarms/growbud@v1.2.3`.

## Development validation

`growbud.yaml` is validated through a representative ESP32/ESP-IDF device configuration in `tests/growbud_test_device.yaml`. The fixture uses local package inclusion and contains no production credentials.

Set up the pinned validation environment:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements-dev.txt
```

Validate the merged ESPHome configuration:

```sh
.venv/bin/esphome config tests/growbud_test_device.yaml
```

Compile the representative firmware:

```sh
.venv/bin/esphome compile tests/growbud_test_device.yaml
```

GrowBud configuration validation is tested with ESPHome 2026.11.2, the version pinned in `requirements-dev.txt`. Production device configurations should pin a released GrowBud tag rather than following `main`.

## Reservoir sensor

GrowBud's prototype reservoir monitor uses an HC-SR04 with GPIO32 for TRIG and
GPIO33 for ECHO by default. Both pins are substitutions and may be overridden by
the consuming device. Power the HC-SR04 from 5 V, connect grounds, and reduce its
5 V ECHO output to approximately 3.3 V with an appropriate divider or level
converter before connecting it to the ESP32. Software cannot make a direct 5 V
ECHO connection safe.

Set `Reservoir Full Distance`, `Reservoir Empty Distance`, and `Reservoir
Capacity` for the installed reservoir. Full distance must be less than empty
distance. Volume is a linear estimate intended for reservoirs with approximately
constant horizontal cross-section.

Use **Calibrate Reservoir Full** with water at the full operating level and
**Calibrate Reservoir Empty** at the empty operating level. Stop irrigation and
wait for the settling delay first. Each button requests a fresh 2–200 cm raw
measurement and saves the corresponding restored number; failed or busy requests
preserve the calibration. Either order is supported. An invalid pair reports
unavailable level and volume until full distance is less than empty distance.
Manual distance and capacity editing remains available. Calibration clears old
median samples so the published level reflects the newly measured surface.

After installation, verify both water levels, no-echo failure behavior, Home
Assistant updates, and calibration restoration after a reboot (allow ESPHome's
preference write interval before removing power). Confirm the volume estimate
against a known fill volume for the installed reservoir geometry.

## Automatic reservoir refill

Refill hardware and Automatic Refill are disabled by default. Enable the optional
relay package only after reviewing [hardware wiring and GPIO reservations](docs/hardware.md)
and [refill operation, configuration and commissioning](docs/reservoir-refill.md).
The controller uses fresh post-irrigation measurements to start automatic refill,
local raw-distance monitoring to stop at target, and latched local safety faults.
Every refill-enabled boot requires fault acknowledgment before a new eligible
operation. Manual refill also requires a fresh measurement.

Example configurations for validation are `tests/growbud_refill_test_device.yaml`
and `tests/growbud_refill_safety_test_device.yaml`. Both use local component sources;
the full remote-package deployment example is in the refill guide.

Run Python tests with `.venv/bin/python -m unittest discover -s tests`, host C++
tests with `.venv/bin/python tests/run_cpp_tests.py`, and the unpublished git-package
compatibility check with `.venv/bin/python tests/validate_remote_package.py`.
The C++ runner uses macOS `clang++` and the pinned ESPHome headers. The remote check
uses a temporary git snapshot and a subprocess-only URL rewrite; it neither
publishes changes nor modifies git configuration.
