import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest

import yaml
import esphome.config_validation as cv

ROOT = Path(__file__).parents[1]
SOURCE = (ROOT / "growbud.yaml").read_text()


def script(name):
    return SOURCE.split(f"  - id: ${{id_prefix}}_{name}\n", 1)[1].split("  - id:", 1)[0]


class RefillWiringTests(unittest.TestCase):
    def test_disabled_hardware_has_no_gpio_and_automation_defaults_off(self):
        self.assertNotIn("refill_hardware_enabled: true", SOURCE)
        self.assertIn("initial_value: 'nullptr'", SOURCE)
        automatic = SOURCE.split('name: "Automatic Refill"', 1)[1].split("  - platform:", 1)[0]
        self.assertIn("restore_mode: RESTORE_DEFAULT_OFF", automatic)
        self.assertIn("optimistic: true", automatic)
        self.assertIn("on_turn_off:", automatic)
        self.assertIn(".automatic()", automatic)
        manual = SOURCE.split('name: "Refill Pump"', 1)[1].split("sensor:", 1)[0]
        self.assertNotIn("optimistic: true", manual)
        self.assertIn("reason: 0", manual)
        self.assertIn("restore_mode: DISABLED", manual)

    def test_only_guarded_fresh_result_activates_relay(self):
        self.assertEqual(SOURCE.count("refill_relay)->turn_on()"), 1)
        callback = SOURCE.split("- platform: ultrasonic", 1)[1].split("- platform: ezo", 1)[0]
        self.assertLess(callback.index("refill().measurement("), callback.index("refill_relay)->turn_on()"))
        self.assertIn("volume_from_distance(\n                  x", callback)
        self.assertIn("const bool cancelled = reservoir.request_cancelled()", callback)
        self.assertIn("if (cancelled) return", callback)
        self.assertLess(callback.index("_stop_refill).execute"), callback.index('ESP_LOGW("reservoir", "Ignoring invalid'))
        self.assertIn("operation: 6", script("manual_refill"))
        self.assertIn("request_manual(", script("manual_refill"))
        self.assertIn("pending_request() ==", script("manual_refill"))

    def test_all_stops_remove_power_before_other_actions(self):
        stop = script("stop_refill")
        off = stop.index("refill_relay)->turn_off()")
        for action in (".finish(", ".publish_state(", "ESP_LOGW", "_verify_refill).execute()"):
            self.assertLess(off, stop.index(action))
        watchdog = SOURCE.split("id: ${id_prefix}_refill_watchdog", 1)[1].split("  - interval: 1s", 1)[0]
        self.assertIn(".watchdog(", watchdog)
        self.assertIn("acquisition_timed_out", watchdog)
        self.assertLess(watchdog.index("_stop_refill).execute"), watchdog.index("_publish_reservoir).execute"))
        for irrelevant in ("wifi", "api", "growbud_time"):
            self.assertNotIn(irrelevant, watchdog)

    def test_active_only_monitoring_and_reservoir_only_verification(self):
        monitor = script("monitor_refill")
        self.assertIn("while:", monitor)
        self.assertEqual(monitor.count("refill().active()"), 2)
        self.assertIn("delay: ${refill_monitor_interval}", monitor)
        self.assertIn("operation: 7", monitor)
        self.assertIn("_monitor_refill).stop()", script("stop_refill"))
        verify = script("verify_refill")
        self.assertIn("delay: ${reservoir_settling_delay}", verify)
        self.assertIn("operation: 8", verify)
        for name in ("chemistry", "ph_ezo", "ec_ezo"):
            self.assertNotIn(name, verify)
        post = script("post_irrigation_measurements")
        self.assertEqual(post.count("script.execute: ${id_prefix}_read_chemistry"), 1)
        self.assertIn("operation: 5", post)
        acquisition = script("acquire_reservoir")
        self.assertIn("refill.busy() && !essential", acquisition)
        self.assertIn("refill.operation());", acquisition)

    def test_calibration_and_irrigation_mutual_exclusion(self):
        callback = SOURCE.split("- platform: ultrasonic", 1)[1].split("- platform: ezo", 1)[0]
        self.assertIn("pump_switch).state || id(growbud_controller).refill().busy()", callback)
        for name in ("run_pump", "run_maintenance_pump"):
            block = script(name)
            self.assertIn("!id(growbud_controller).refill().busy()", block)
            self.assertLess(block.index("refill().busy()"), block.index("pump_switch).turn_on()"))
        self.assertIn("refill().busy() || id(${id_prefix}_refill_settling)", script("pump_script"))
        changed = script("refill_configuration_changed")
        self.assertIn("_stop_refill).execute(calibration ? 6 : 5", changed)
        self.assertEqual(SOURCE.count("calibration: true"), 3)
        self.assertEqual(SOURCE.count("calibration: false"), 3)

    def test_fault_storage_and_reset_cannot_start_pump(self):
        self.assertIn("type: uint8_t\n    restore_value: true", SOURCE)
        publication = script("publish_refill")
        self.assertIn("refill_fault_saved) != saved", publication)
        self.assertIn(".state != status", publication)
        self.assertIn(".state != reason", publication)
        reset = SOURCE.split('name: "Reset Refill Fault"', 1)[1].split("  - platform:", 1)[0]
        self.assertIn(".reset_fault(", reset)
        self.assertIn("refill_relay)->turn_off()", reset)
        self.assertNotIn("turn_on", reset)
        self.assertNotIn("acquire_reservoir", reset)

    def test_optional_relay_and_safety_inputs(self):
        relay = (ROOT / "packages/refill-relay.yaml").read_text()
        self.assertIn("GPIO25", relay)
        self.assertIn("inverted: ${refill_relay_inverted}", relay)
        self.assertIn("restore_mode: ALWAYS_OFF", relay)
        self.assertIn("internal: true", relay)
        for name, pin in (("high-water", 34), ("supply-low", 35)):
            safety = (ROOT / f"packages/refill-{name}.yaml").read_text()
            self.assertIn(f"GPIO{pin}", safety)
            self.assertIn("pullup: false", safety)
            self.assertIn("pulldown: false", safety)
            self.assertIn("delayed_off: 100ms", safety)
            self.assertNotIn("delayed_on:", safety)
            self.assertIn("trigger_on_initial_state: true", safety)
            self.assertIn("_stop_refill).execute", safety)

    def test_dashboard_standard_yaml_and_confirmations(self):
        dashboard = yaml.safe_load((ROOT / "home-assistant/dashboard.yaml").read_text())
        self.assertEqual(len(dashboard["views"]), 6)
        reservoir = next(v for v in dashboard["views"] if v["title"] == "Reservoir")
        refill = next(c for c in reservoir["cards"] if c.get("type") == "conditional")
        self.assertEqual(refill["conditions"][0]["entity"], "binary_sensor.refill_hardware_configured")
        content = yaml.safe_dump(refill)
        for entity in ("switch.automatic_refill", "switch.refill_pump", "number.refill_start_volume",
                       "number.refill_stop_volume", "number.maximum_refill_runtime", "sensor.refill_status",
                       "sensor.refill_fault_reason", "button.reset_refill_fault"):
            self.assertIn(entity, content)
        self.assertEqual(content.count("confirmation:"), 2)
        self.assertNotIn("hardware_relay", content)
        self.assertIn("sensor.refill_status", yaml.safe_dump(dashboard["views"][0]))


class RefillConfigurationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("growbud_schema", ROOT / "components/growbud/__init__.py")
        cls.schema = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.schema)

    def test_reserved_pins_and_input_only_pins_rejected_for_relay(self):
        for pin in (1, 3, 16, 17, 18, 19, 22, 23, 26, 27, 32, 33, 34, 35):
            with self.subTest(pin=pin), self.assertRaises(cv.Invalid):
                self.schema.refill_pin(f"GPIO{pin}")
        self.assertEqual(self.schema.refill_pin("GPIO25"), 25)

    def validate_config(self, fixture, extra="", valid=True, substitutions=None):
        with tempfile.TemporaryDirectory(prefix="growbud-config-") as directory:
            path = Path(directory) / "device.yaml"
            values = {"growbud_component_source": str(ROOT / "components")}
            values.update(substitutions or {})
            path.write_text(yaml.safe_dump({"substitutions": values}) +
                            f"packages:\n  device: !include {ROOT / 'tests' / fixture}\n" + extra)
            result = subprocess.run([str(ROOT / ".venv/bin/esphome"), "config", str(path)],
                                    capture_output=True, text=True, cwd=ROOT)
            output = result.stdout + result.stderr
            self.assertEqual(result.returncode == 0, valid, output[-4000:])
            return output

    def test_existing_disabled_configuration(self):
        output = self.validate_config("growbud_test_device.yaml")
        self.assertIn("refill_hardware_enabled: false", output)
        self.assertNotIn("id: growbud_test_refill_hardware_relay", output)

    def test_enabled_and_both_safety_inputs(self):
        for fixture in ("growbud_refill_test_device.yaml", "growbud_refill_safety_test_device.yaml"):
            with self.subTest(fixture=fixture):
                output = self.validate_config(fixture)
                self.assertIn("refill_hardware_enabled: true", output)

    def test_each_optional_safety_input(self):
        for name in ("high-water", "supply-low"):
            self.validate_config("growbud_refill_test_device.yaml",
                f"  safety: !include {ROOT / 'packages' / f'refill-{name}.yaml'}\n")

    def test_configurable_inversion_and_gpio_conflicts(self):
        output = self.validate_config("growbud_refill_test_device.yaml",
            substitutions={"refill_relay_inverted": "false"})
        self.assertIn("inverted: false", output)
        self.validate_config("growbud_refill_test_device.yaml", "growbud:\n  refill_relay_pin: GPIO16\n", False)
        self.validate_config("growbud_refill_test_device.yaml",
            "sensor:\n  - id: !extend reservoir_raw_distance\n    trigger_pin: GPIO25\n", False)
        self.validate_config("growbud_test_device.yaml", "growbud:\n  refill_hardware_enabled: true\n", False)
        self.validate_config("growbud_refill_test_device.yaml", "growbud:\n  reservoir_read_timeout: 3s\n", False)
        self.validate_config("growbud_refill_safety_test_device.yaml",
            "binary_sensor:\n  - id: !extend growbud_test_refill_high_water_input\n    pin:\n      number: GPIO18\n", False)
        self.validate_config("growbud_refill_safety_test_device.yaml",
            "esp32:\n  board: esp32-s3-devkitc-1\n  variant: ESP32S3\n", False)
