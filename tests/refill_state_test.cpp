#include <cassert>
#include <cmath>
#include <limits>
#include "components/growbud/growbud.h"

using namespace esphome::growbud;

namespace {
RefillConfig config;
RefillSafety safe{true, false, false, false, false, false};

RefillState armed() {
  RefillState state;
  state.set_hardware_enabled(true);
  state.boot(RefillFault::NONE);
  assert(state.fault() == RefillFault::STARTUP);
  assert(state.reset_fault(config, safe));
  assert(!state.active());
  return state;
}

RefillState running(uint32_t now = 0, bool manual = false) {
  auto state = armed();
  if (manual) assert(state.request_manual(config, safe, true));
  auto decision = state.measurement(manual ? ReservoirRequest::MANUAL_REFILL : ReservoirRequest::POST_IRRIGATION,
      state.operation(), true, 4, config, safe, !manual, now);
  assert(decision.start && state.active() && state.automatic() != manual);
  return state;
}

void test_configuration() {
  assert(config.valid());
  for (float value : {NAN, INFINITY, -1.0f, 0.0f, 501.0f}) {
    auto bad = config; bad.capacity = value; assert(!bad.valid());
  }
  for (float value : {NAN, INFINITY, -1.0f, 18.0f, 19.0f}) {
    auto bad = config; bad.start_gallons = value; assert(!bad.valid());
  }
  for (float value : {NAN, INFINITY, -1.0f, 0.0f, 5.0f, 21.0f}) {
    auto bad = config; bad.stop_gallons = value; assert(!bad.valid());
  }
  for (float value : {NAN, INFINITY, -1.0f, 0.0f, 1801.0f}) {
    auto bad = config; bad.maximum_seconds = value; assert(!bad.valid());
  }
  for (float value : {NAN, INFINITY, 1.9f, 50.0f, 201.0f}) {
    auto bad = config; bad.full_cm = value; assert(!bad.valid());
  }
  auto bad = config; bad.empty_cm = 9; assert(!bad.valid());
  bad = config; bad.minimum_gain = 0; assert(!bad.valid());
  bad = config; bad.minimum_gain = 21; assert(!bad.valid());
  bad = config; bad.monitor_ms = 0; assert(!bad.valid());
  bad = config; bad.measurement_timeout_ms = bad.monitor_ms; assert(!bad.valid());
  bad = config; bad.no_flow_ms = 1; assert(!bad.valid());
  for (float volume : {4.0f, 5.0f}) {
    auto state = armed();
    assert(state.measurement(ReservoirRequest::POST_IRRIGATION, state.operation(), true, volume, config, safe, true, 100).start);
  }
  for (float volume : {5.1f, 18.0f, 20.0f}) {
    auto state = armed();
    assert(!state.measurement(ReservoirRequest::POST_IRRIGATION, state.operation(), true, volume, config, safe, true, 100).start);
    assert(!state.busy());
  }
  auto state = armed();
  assert(!state.measurement(ReservoirRequest::POST_IRRIGATION, state.operation(), true, 4, config, safe, false, 0).start);
  bad = config; bad.full_cm = 50;
  assert(!state.measurement(ReservoirRequest::POST_IRRIGATION, state.operation(), true, 4, bad, safe, true, 0).start);
  assert(!state.request_manual(bad, safe, true));
}

void test_purposes_and_manual() {
  for (auto purpose : {ReservoirRequest::STARTUP, ReservoirRequest::READ, ReservoirRequest::FULL,
                       ReservoirRequest::EMPTY, ReservoirRequest::POST_REFILL, ReservoirRequest::REFILL_MONITOR,
                       ReservoirRequest::MANUAL_REFILL}) {
    auto state = armed();
    assert(!state.measurement(purpose, state.operation(), true, 4, config, safe, true, 0).start);
    assert(!state.busy());
  }
  // An acquisition requested before acknowledgment/cancellation cannot start refill.
  auto acknowledged = armed();
  const auto old_post = acknowledged.operation();
  acknowledged.finish();
  assert(acknowledged.reset_fault(config, safe));
  assert(!acknowledged.measurement(ReservoirRequest::POST_IRRIGATION, old_post, true, 4, config, safe, true, 0).start);
  auto state = armed();
  assert(!state.request_manual(config, safe, false)); // Acquisition busy.
  assert(state.request_manual(config, safe, true));
  const auto cancelled = state.operation();
  assert(state.manual_pending() && !state.active());
  assert(!state.request_manual(config, safe, true));
  state.finish();
  assert(!state.busy() && state.fault() == RefillFault::NONE);
  assert(!state.measurement(ReservoirRequest::MANUAL_REFILL, cancelled, true, 4, config, safe, false, 0).start);
  assert(state.request_manual(config, safe, true));
  assert(!state.measurement(ReservoirRequest::MANUAL_REFILL, cancelled, true, 4, config, safe, false, 0).start);
  auto failed = state.measurement(ReservoirRequest::MANUAL_REFILL, state.operation(), false, NAN, config, safe, false, 0);
  assert(failed.stop && failed.fault == RefillFault::MEASUREMENT && !state.active());
  state.finish(failed.fault);
  assert(!state.request_manual(config, safe, true));
  assert(state.reset_fault(config, safe));
  assert(state.request_manual(config, safe, true));
  assert(!state.measurement(ReservoirRequest::MANUAL_REFILL, state.operation(), true, 18, config, safe, false, 0).start);
  assert(!state.busy());
  state = running(0, true); // Automatic switch off does not prevent manual refill.
  assert(!state.automatic());
  state.finish();
  assert(!state.active() && state.fault() == RefillFault::NONE);
  state = running();
  state.finish(); // Disabling automatic refill follows the same nonfault stop.
  assert(state.fault() == RefillFault::NONE);
}

void test_monitoring_and_progress() {
  auto state = running();
  const auto token = state.operation();
  auto result = state.measurement(ReservoirRequest::REFILL_MONITOR, token, true, 18, config, safe, true, 2000);
  assert(result.stop && result.success && result.fault == RefillFault::NONE);
  state.finish();
  assert(!state.measurement(ReservoirRequest::REFILL_MONITOR, token, true, 2, config, safe, true, 4000).start);
  state = running();
  result = state.measurement(ReservoirRequest::REFILL_MONITOR, state.operation(), false, NAN, config, safe, true, 2000);
  assert(result.stop && result.fault == RefillFault::MEASUREMENT);
  state = running();
  assert(!state.measurement(ReservoirRequest::REFILL_MONITOR, state.operation(), true, 4.1, config, safe, true, 10000).stop);
  assert(!state.measurement(ReservoirRequest::REFILL_MONITOR, state.operation(), true, 3.9, config, safe, true, 20000).stop);
  assert(state.watchdog(config, safe, true, 30000) == RefillFault::NO_FLOW);
  state = running();
  assert(!state.measurement(ReservoirRequest::REFILL_MONITOR, state.operation(), true, 4.3, config, safe, true, 20000).stop);
  assert(!state.measurement(ReservoirRequest::REFILL_MONITOR, state.operation(), true, 4.2, config, safe, true, 40000).stop);
  assert(state.watchdog(config, safe, true, 49999) == RefillFault::NONE);
  assert(state.watchdog(config, safe, true, 50000) == RefillFault::NO_FLOW);
  // Historical median would delay shutdown: conversion must use the current raw echo.
  ReservoirState reservoir;
  reservoir.record_distance(48); reservoir.record_distance(48); reservoir.record_distance(14);
  assert(reservoir.volume_gallons(10, 50, 20) == 1);
  assert(ReservoirState::volume_from_distance(14, 10, 50, 20) == 18);
  assert(std::isnan(ReservoirState::volume_from_distance(NAN, 10, 50, 20)));
  assert(std::isnan(ReservoirState::volume_from_distance(201, 10, 50, 20)));
}

void test_safety_runtime_and_faults() {
  auto state = running(0xfffffff0U);
  auto short_run = config; short_run.maximum_seconds = 1;
  assert(state.watchdog(short_run, safe, true, uint32_t(0xfffffff0U + 999U)) == RefillFault::NONE);
  assert(state.watchdog(short_run, safe, true, uint32_t(0xfffffff0U + 1000U)) == RefillFault::RUNTIME);
  auto runtime_result = state.measurement(ReservoirRequest::REFILL_MONITOR, state.operation(), true, 18,
      short_run, safe, true, uint32_t(0xfffffff0U + 1000U));
  assert(runtime_result.stop && runtime_result.fault == RefillFault::RUNTIME);
  auto invalid = config; invalid.capacity = NAN;
  assert(state.watchdog(invalid, safe, true, 0) == RefillFault::CONFIGURATION);
  assert(state.watchdog(config, safe, false, 0) == RefillFault::RELAY);
  for (int condition = 0; condition < 6; ++condition) {
    auto unsafe = safe;
    switch (condition) {
      case 0: unsafe.hardware = false; break;
      case 1: unsafe.irrigation = true; break;
      case 2: unsafe.settling = true; break;
      case 3: unsafe.calibration = true; break;
      case 4: unsafe.high_water = true; break;
      case 5: unsafe.supply_low = true; break;
    }
    auto idle = armed();
    assert(!idle.request_manual(config, unsafe, true));
    assert(!idle.measurement(ReservoirRequest::POST_IRRIGATION, idle.operation(), true, 4, config, unsafe, true, 0).start);
    assert(state.watchdog(config, unsafe, true, 0) != RefillFault::NONE);
    idle.finish(RefillFault::RUNTIME);
    assert(!idle.reset_fault(config, unsafe));
    assert(idle.fault() == RefillFault::RUNTIME);
  }
  auto idle = armed();
  assert(idle.watchdog(config, safe, true, 0) == RefillFault::RELAY);
  for (auto fault : {RefillFault::RUNTIME, RefillFault::MEASUREMENT, RefillFault::NO_FLOW,
                    RefillFault::CONFIGURATION, RefillFault::CALIBRATION_CHANGED, RefillFault::HIGH_WATER,
                    RefillFault::SUPPLY_LOW, RefillFault::RELAY, RefillFault::MUTUAL_EXCLUSION}) {
    state = running();
    state.finish(fault);
    state.finish(); // Normal cancellation cannot clear a fault.
    assert(state.fault() == fault);
    assert(!state.request_manual(config, safe, true));
    state.boot(fault);
    assert(!state.busy() && state.fault() == fault);
    assert(state.reset_fault(config, safe));
    assert(!state.active());
  }
  state = running(); state.boot(RefillFault::NONE);
  assert(!state.active() && state.fault() == RefillFault::STARTUP);
  RefillState disabled;
  disabled.boot(RefillFault::RUNTIME);
  assert(!disabled.request_manual(config, safe, true));
  assert(!disabled.measurement(ReservoirRequest::POST_IRRIGATION, 0, true, 4, config, safe, true, 0).start);
}

void test_acquisition_and_deferred_irrigation() {
  ReservoirState reservoir;
  assert(reservoir.measurement_requested(ReservoirRequest::MANUAL_REFILL, false, false, 42));
  reservoir.acquisition_started(0xfffffff0U);
  assert(!reservoir.acquisition_timed_out(uint32_t(0xfffffff0U + 999U), 1000));
  assert(reservoir.acquisition_timed_out(uint32_t(0xfffffff0U + 1000U), 1000));
  reservoir.cancel_request();
  assert(reservoir.request_cancelled() && reservoir.pending_operation() == 42);
  assert(!reservoir.measurement_requested(ReservoirRequest::REFILL_MONITOR));
  reservoir.record_distance(NAN); // Physical callback drains the cancelled slot.
  assert(reservoir.measurement_requested(ReservoirRequest::REFILL_MONITOR, false, false, 43));
  assert(!reservoir.request_cancelled() && reservoir.pending_operation() == 43);
  assert(!reservoir.measurement_requested(ReservoirRequest::FULL));
  reservoir.record_distance(30);
  IrrigationSchedule schedule;
  assert(schedule.evaluate(100, 1, false).next_run == 160);
  assert(!schedule.evaluate(160, 1, false, true).run_due);
  assert(schedule.next_run() == 160);
  assert(!schedule.evaluate(500, 1, false, true).run_due);
  assert(schedule.evaluate(501, 1, false, false).run_due);
  assert(schedule.next_run() == 561);
  assert(!schedule.evaluate(501, 1, false, false).run_due);
  assert(!schedule.evaluate(561, 1, true, false).run_due);
  assert(schedule.evaluate(562, 1, false, false).run_due);
}
}  // namespace

int main() {
  test_configuration();
  test_purposes_and_manual();
  test_monitoring_and_progress();
  test_safety_runtime_and_faults();
  test_acquisition_and_deferred_irrigation();
}
