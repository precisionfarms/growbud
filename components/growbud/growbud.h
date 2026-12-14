#pragma once

#include <cstdint>
#include <ctime>
#include "refill_state.h"

#include "esphome/core/component.h"
#include "esphome/core/time.h"

namespace esphome::growbud {

constexpr float RESERVOIR_MIN_DISTANCE_CM = 2.0f;
constexpr float RESERVOIR_MAX_DISTANCE_CM = 200.0f;

enum class MeasurementStatus : uint8_t { UNAVAILABLE, STALE, VALID };

struct LightingSchedule {
  time_t window_start;
  time_t window_off;
  bool lights_should_be_on;
};

struct GrowCycleDates {
  ESPTime bloom;
  ESPTime harvest;
};

struct IrrigationEvaluation {
  time_t next_run;
  bool run_due;
  bool initialized;
};

class ChemistryState {
 public:
  void ph_measurement_requested() { this->ph_pending_ = true; }
  void ec_measurement_requested() { this->ec_pending_ = true; }
  bool record_ph(float value);
  bool record_ec(float value);
  void mark_ph_failed() { this->ph_pending_ = false; this->ph_failed_ = true; }
  void mark_ec_failed() { this->ec_pending_ = false; this->ec_failed_ = true; }
  MeasurementStatus ph_status() const;
  MeasurementStatus ec_status() const;
  bool ph_measurement_pending() const { return this->ph_pending_; }
  bool ec_measurement_pending() const { return this->ec_pending_; }
  bool has_valid_ph() const { return this->ph_valid_; }
  float last_ph() const { return this->last_ph_; }

 protected:
  static MeasurementStatus status_(bool valid, bool failed);
  float last_ph_{0.0f};
  float last_ec_{0.0f};
  bool ph_valid_{false};
  bool ec_valid_{false};
  bool ph_failed_{false};
  bool ec_failed_{false};
  bool ph_pending_{false};
  bool ec_pending_{false};
};

class PumpState {
 public:
  bool begin(int requested_seconds, uint32_t now_ms);
  bool begin_maintenance(uint32_t now_ms);
  void complete() { this->active_ = false; }
  bool watchdog_should_stop(bool relay_on, uint32_t now_ms);
  uint32_t maximum_runtime_ms() const { return this->maximum_runtime_ms_; }
  static int bounded_duration_seconds(int requested_seconds);
  // Normal maintenance completion runs at 15 minutes. The extra second keeps
  // the independent watchdog from racing that expected completion.
  static constexpr uint32_t MAINTENANCE_RUNTIME_MS = (15U * 60U + 1U) * 1000U;

 protected:
  bool active_{false};
  uint32_t started_ms_{0};
  uint32_t maximum_runtime_ms_{0};
};

class IrrigationSchedule {
 public:
  IrrigationEvaluation evaluate(time_t now, int interval_minutes, bool pump_relay_on, bool blocked = false);
  void reset() { this->next_run_ = 0; }
  time_t next_run() const { return this->next_run_; }

 protected:
  time_t next_run_{0};
};

enum class ReservoirRequest : uint8_t {
  NONE = 0, READ = 1, FULL = 2, EMPTY = 3, STARTUP = 4, POST_IRRIGATION = 5,
  MANUAL_REFILL = 6, REFILL_MONITOR = 7, POST_REFILL = 8
};

class ReservoirState {
 public:
  bool measurement_requested(ReservoirRequest request = ReservoirRequest::READ,
                             bool pump_running = false, bool settling = false, uint32_t operation = 0);
  ReservoirRequest pending_request() const { return this->pending_request_; }
  uint32_t pending_operation() const { return this->pending_operation_; }
  bool request_cancelled() const { return this->request_cancelled_; }
  void mark_measurement_failed() { this->measurement_failed_ = true; }
  void cancel_request() { this->request_cancelled_ = true; }
  bool acquisition_timed_out(uint32_t now, uint32_t timeout) const;
  void acquisition_started(uint32_t now) { this->request_started_ms_ = now; }
  static bool valid_distance(float distance_cm);
  static bool valid_calibration(float full_cm, float empty_cm);
  static float volume_from_distance(float distance_cm, float full_cm, float empty_cm, float capacity);
  bool complete_calibration(float distance_cm, float &full_cm, float &empty_cm,
                            bool pump_running = false, bool settling = false);
  bool record_distance(float distance_cm);
  MeasurementStatus status(float full_distance_cm, float empty_distance_cm) const;
  float distance_cm() const { return this->filtered_distance_cm_; }
  float level_fraction(float full_distance_cm, float empty_distance_cm) const;
  float volume_gallons(float full_distance_cm, float empty_distance_cm, float capacity_gallons) const;
  bool has_accepted_distance() const { return this->sample_count_ != 0; }

 protected:
  static bool valid_calibration_(float full_distance_cm, float empty_distance_cm);
  void update_median_();

  float samples_[3]{0.0f, 0.0f, 0.0f};
  float filtered_distance_cm_{0.0f};
  uint8_t sample_count_{0};
  uint8_t next_sample_{0};
  ReservoirRequest pending_request_{ReservoirRequest::NONE};
  bool measurement_failed_{false};
  bool request_cancelled_{false};
  uint32_t pending_operation_{0}, request_started_ms_{0};
};

class GrowBudComponent : public Component {
 public:
  ChemistryState &chemistry() { return this->chemistry_; }
  PumpState &pump() { return this->pump_; }
  RefillState &refill() { return this->refill_; }
  ReservoirState &reservoir() { return this->reservoir_; }

  static LightingSchedule calculate_lighting_schedule(const ESPTime &now, int start_hour, float duration_hours);
  static ESPTime previous_local_day(const ESPTime &date);
  static ESPTime add_calendar_days(const ESPTime &date, int days);
  static GrowCycleDates calculate_grow_cycle(const ESPTime &start_date, int days_in_veg, int days_in_bloom);
  static int calendar_days_since(const ESPTime &today, const ESPTime &then);

  IrrigationEvaluation evaluate_irrigation(time_t now, int interval_minutes, bool pump_relay_on, bool blocked = false);
  void reset_irrigation_schedule() { this->irrigation_.reset(); }
  time_t next_pump_run() const { return this->irrigation_.next_run(); }

 protected:
  ChemistryState chemistry_{};
  PumpState pump_{};
  IrrigationSchedule irrigation_{};
  ReservoirState reservoir_{};
  RefillState refill_{};
};

const char *measurement_status_string(MeasurementStatus status);

}  // namespace esphome::growbud
