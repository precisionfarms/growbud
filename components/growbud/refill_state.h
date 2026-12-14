#pragma once

#include <cstdint>

namespace esphome::growbud {

enum class ReservoirRequest : uint8_t;

enum class RefillFault : uint8_t {
  // Stable values are persisted by YAML and used by the hardware packages.
  NONE = 0, STARTUP = 1, RUNTIME = 2, MEASUREMENT = 3, NO_FLOW = 4,
  CONFIGURATION = 5, CALIBRATION_CHANGED = 6, HIGH_WATER = 7,
  SUPPLY_LOW = 8, RELAY = 9, MUTUAL_EXCLUSION = 10
};

struct RefillConfig {
  float full_cm{10}, empty_cm{50}, capacity{20};
  float start_gallons{5}, stop_gallons{18}, maximum_seconds{300};
  uint32_t monitor_ms{2000}, measurement_timeout_ms{1000}, no_flow_ms{30000};
  float minimum_gain{0.25f};
  bool valid() const;
};

struct RefillSafety {
  bool hardware{false}, irrigation{false}, settling{false}, calibration{false};
  bool high_water{false}, supply_low{false};
  bool eligible() const;
};

struct RefillDecision {
  bool start{false}, stop{false}, success{false};
  RefillFault fault{RefillFault::NONE};
};

// Pure local state: YAML owns relay writes, acquisition, and persistence.
class RefillState {
 public:
  void set_hardware_enabled(bool enabled) { this->hardware_enabled_ = enabled; }
  bool hardware_enabled() const { return this->hardware_enabled_; }
  void set_timing(uint32_t monitor, uint32_t timeout, uint32_t no_flow, float gain);
  RefillConfig timing_config() const { return this->timing_; }
  void boot(RefillFault stored_fault);
  bool request_manual(const RefillConfig &config, const RefillSafety &safety, bool acquisition_idle);
  RefillDecision measurement(ReservoirRequest purpose, uint32_t operation, bool valid, float volume,
                             const RefillConfig &config, const RefillSafety &safety,
                             bool automatic_enabled, uint32_t now);
  RefillFault watchdog(const RefillConfig &config, const RefillSafety &safety,
                       bool relay_on, uint32_t now) const;
  void finish(RefillFault fault = RefillFault::NONE);
  bool reset_fault(const RefillConfig &config, const RefillSafety &safety);
  bool active() const { return this->active_; }
  bool manual_pending() const { return this->manual_pending_; }
  bool busy() const { return this->active_ || this->manual_pending_; }
  bool automatic() const { return this->automatic_; }
  uint32_t operation() const { return this->operation_; }
  RefillFault fault() const { return this->fault_; }
  const char *status(bool automatic_enabled) const;

 protected:
  bool hardware_enabled_{false}, active_{false}, manual_pending_{false}, automatic_{false};
  uint32_t operation_{0}, started_ms_{0}, progress_ms_{0};
  float progress_volume_{0};
  RefillFault fault_{RefillFault::NONE};
  RefillConfig timing_{};
};

const char *refill_fault_string(RefillFault fault);

}  // namespace esphome::growbud
