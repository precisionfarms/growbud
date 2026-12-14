#include "growbud.h"
#include <cmath>

namespace esphome::growbud {

bool RefillConfig::valid() const {
  return ReservoirState::valid_calibration(full_cm, empty_cm) &&
      std::isfinite(capacity) && capacity > 0 && capacity <= 500 &&
      std::isfinite(start_gallons) && std::isfinite(stop_gallons) &&
      start_gallons >= 0 && start_gallons < stop_gallons && stop_gallons <= capacity &&
      std::isfinite(maximum_seconds) && maximum_seconds >= 1 && maximum_seconds <= 1800 &&
      monitor_ms >= 250 && monitor_ms <= 10000 && measurement_timeout_ms >= 100 &&
      measurement_timeout_ms < monitor_ms && no_flow_ms >= monitor_ms && no_flow_ms <= 600000 &&
      std::isfinite(minimum_gain) && minimum_gain > 0 && minimum_gain <= capacity;
}

bool RefillSafety::eligible() const {
  return hardware && !irrigation && !settling && !calibration && !high_water && !supply_low;
}

void RefillState::set_timing(uint32_t monitor, uint32_t timeout, uint32_t no_flow, float gain) {
  this->timing_.monitor_ms = monitor;
  this->timing_.measurement_timeout_ms = timeout;
  this->timing_.no_flow_ms = no_flow;
  this->timing_.minimum_gain = gain;
}

void RefillState::boot(RefillFault stored_fault) {
  this->active_ = this->manual_pending_ = false;
  ++this->operation_;
  // Flash writes may be delayed or interrupted: every enabled boot locks out.
  this->fault_ = this->hardware_enabled_
      ? (stored_fault == RefillFault::NONE ? RefillFault::STARTUP : stored_fault)
      : RefillFault::NONE;
}

bool RefillState::request_manual(const RefillConfig &config, const RefillSafety &safety,
                                bool acquisition_idle) {
  if (!this->hardware_enabled_ || this->busy() || this->fault_ != RefillFault::NONE ||
      !config.valid() || !safety.eligible() || !acquisition_idle)
    return false;
  this->manual_pending_ = true;
  ++this->operation_;
  return true;
}

RefillDecision RefillState::measurement(ReservoirRequest purpose, uint32_t operation, bool valid,
                                       float volume, const RefillConfig &config,
                                       const RefillSafety &safety, bool automatic_enabled, uint32_t now) {
  const bool monitor = purpose == ReservoirRequest::REFILL_MONITOR && this->active_ && operation == this->operation_;
  const bool manual = purpose == ReservoirRequest::MANUAL_REFILL && this->manual_pending_ && operation == this->operation_;
  const bool automatic = purpose == ReservoirRequest::POST_IRRIGATION && operation == this->operation_ && automatic_enabled && !this->busy();
  if (!monitor && !manual && !automatic)
    return {};
  if (this->fault_ != RefillFault::NONE || !this->hardware_enabled_)
    return {};
  RefillFault fault = RefillFault::NONE;
  if (!config.valid()) fault = RefillFault::CONFIGURATION;
  else if (safety.high_water) fault = RefillFault::HIGH_WATER;
  else if (safety.supply_low) fault = RefillFault::SUPPLY_LOW;
  else if (!safety.eligible()) {
    if (monitor) fault = RefillFault::MUTUAL_EXCLUSION;
    else { this->manual_pending_ = false; return {}; }
  } else if (!valid || !std::isfinite(volume) || volume < 0 || volume > config.capacity) fault = RefillFault::MEASUREMENT;
  if (fault != RefillFault::NONE)
    return {false, true, false, fault};
  if (monitor) {
    if (static_cast<uint32_t>(now - this->started_ms_) >= static_cast<uint32_t>(config.maximum_seconds * 1000))
      return {false, true, false, RefillFault::RUNTIME};
    if (volume >= config.stop_gallons) return {false, true, true, RefillFault::NONE};
    // Window baseline is monotonic: individual noisy/downward samples do not reset it.
    if (volume - this->progress_volume_ >= config.minimum_gain) {
      this->progress_volume_ = volume;
      this->progress_ms_ = now;
    }
    if (static_cast<uint32_t>(now - this->progress_ms_) >= config.no_flow_ms)
      return {false, true, false, RefillFault::NO_FLOW};
    return {};
  }
  this->manual_pending_ = false;
  if (volume >= config.stop_gallons || (automatic && volume > config.start_gallons)) return {};
  this->active_ = true;
  this->automatic_ = automatic;
  if (automatic) ++this->operation_;
  this->started_ms_ = this->progress_ms_ = now;
  this->progress_volume_ = volume;
  return {true, false, false, RefillFault::NONE};
}

RefillFault RefillState::watchdog(const RefillConfig &config, const RefillSafety &safety,
                                 bool relay_on, uint32_t now) const {
  if (relay_on != this->active_) return RefillFault::RELAY;
  if (!this->busy()) return RefillFault::NONE;
  if (!config.valid() || !safety.hardware) return RefillFault::CONFIGURATION;
  if (safety.high_water) return RefillFault::HIGH_WATER;
  if (safety.supply_low) return RefillFault::SUPPLY_LOW;
  if (safety.irrigation || safety.calibration || safety.settling) return RefillFault::MUTUAL_EXCLUSION;
  if (!this->active_) return RefillFault::NONE;
  if (static_cast<uint32_t>(now - this->started_ms_) >= static_cast<uint32_t>(config.maximum_seconds * 1000))
    return RefillFault::RUNTIME;
  if (static_cast<uint32_t>(now - this->progress_ms_) >= config.no_flow_ms) return RefillFault::NO_FLOW;
  return RefillFault::NONE;
}

void RefillState::finish(RefillFault fault) {
  this->active_ = this->manual_pending_ = false;
  ++this->operation_;  // Invalidates all results belonging to the previous operation.
  if (fault != RefillFault::NONE) this->fault_ = fault;
}

bool RefillState::reset_fault(const RefillConfig &config, const RefillSafety &safety) {
  if (this->busy() || !this->hardware_enabled_ || !config.valid() || !safety.eligible()) return false;
  this->fault_ = RefillFault::NONE;
  ++this->operation_;
  return true;
}

const char *RefillState::status(bool automatic_enabled) const {
  if (!this->hardware_enabled_) return "Disabled";
  if (this->fault_ != RefillFault::NONE) return "Fault";
  if (this->active_) return "Refilling";
  return automatic_enabled || this->manual_pending_ ? "Idle" : "Disabled";
}

const char *refill_fault_string(RefillFault fault) {
  switch (fault) {
    case RefillFault::NONE: return "";
    case RefillFault::STARTUP: return "Startup lockout: inspect reservoir and acknowledge";
    case RefillFault::RUNTIME: return "Maximum refill runtime reached";
    case RefillFault::MEASUREMENT: return "Fresh reservoir measurement failed or timed out";
    case RefillFault::NO_FLOW: return "Insufficient refill progress";
    case RefillFault::CONFIGURATION: return "Invalid or changed refill configuration";
    case RefillFault::CALIBRATION_CHANGED: return "Reservoir calibration changed during refill";
    case RefillFault::HIGH_WATER: return "High-water safety input unsafe or unavailable";
    case RefillFault::SUPPLY_LOW: return "Supply reservoir low or safety input unavailable";
    case RefillFault::RELAY: return "Refill relay and operation state inconsistent";
    case RefillFault::MUTUAL_EXCLUSION: return "Conflicting pump, calibration, or settling operation";
    default: return "Stored refill fault: inspection required";
  }
}

}  // namespace esphome::growbud
