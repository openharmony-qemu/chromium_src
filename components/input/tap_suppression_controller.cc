// Copyright 2013 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/input/tap_suppression_controller.h"

#include "base/logging.h"
#include "base/notreached.h"
#include "base/trace_event/trace_event.h"

namespace input {

TapSuppressionController::Config::Config()
    : enabled(false), max_cancel_to_down_time(base::Milliseconds(180)) {}

TapSuppressionController::TapSuppressionController(const Config& config)
    : state_(config.enabled ? NOTHING : DISABLED),
#if BUILDFLAG(IS_ARKWEB)
      tapSuppressionEnabled_(config.enabled),
#endif
      max_cancel_to_down_time_(config.max_cancel_to_down_time) {
#if BUILDFLAG(IS_ARKWEB)
  LOG(INFO) << "FlingTapDebug init controller=" << this
            << " enabled=" << config.enabled
            << " window_ms=" << max_cancel_to_down_time_.InMilliseconds();
#endif
}

TapSuppressionController::~TapSuppressionController() = default;

void TapSuppressionController::GestureFlingCancelStoppedFling() {
  base::TimeTicks event_time = Now();
#if BUILDFLAG(IS_ARKWEB)
  const State previous_state = state_;
  // Each cancelled active fling starts a new suppression sequence, even when
  // the previous touch stopped a fling and then started another scroll.
  if (state_ != DISABLED) {
    fling_cancel_time_ = event_time;
    state_ = LAST_CANCEL_STOPPED_FLING;
  }
  LOG(INFO) << "FlingTapDebug cancel_stopped_fling controller=" << this
            << " state_before=" << previous_state << " state_after=" << state_;
#else
  switch (state_) {
    case DISABLED:
    case SUPPRESSING_TAPS:
      break;
    case NOTHING:
      fling_cancel_time_ = event_time;
      state_ = LAST_CANCEL_STOPPED_FLING;
      break;
    case LAST_CANCEL_STOPPED_FLING:
      break;
  }
#endif
}

bool TapSuppressionController::ShouldSuppressTapDown() {
  base::TimeTicks event_time = Now();
#if BUILDFLAG(IS_ARKWEB)
  const State previous_state = state_;
#endif
  bool suppress = false;
  switch (state_) {
    case DISABLED:
    case NOTHING:
      break;
    case LAST_CANCEL_STOPPED_FLING:
      suppress = (event_time - fling_cancel_time_) < max_cancel_to_down_time_;
      state_ = suppress ? SUPPRESSING_TAPS : NOTHING;
      break;
    // Stop suppressing tap end events.
    case SUPPRESSING_TAPS:
      state_ = NOTHING;
      break;
    default:
      NOTREACHED() << "Invalid state";
  }
#if BUILDFLAG(IS_ARKWEB)
  LOG(INFO) << "FlingTapDebug tap_down controller=" << this
            << " state_before=" << previous_state << " state_after=" << state_
            << " cancel_age_ms="
            << (fling_cancel_time_.is_null()
                    ? -1
                    : (event_time - fling_cancel_time_).InMilliseconds())
            << " suppress=" << suppress;
#endif
  return suppress;
}

bool TapSuppressionController::ShouldSuppressTapEnd() {
  bool suppress = false;
  switch (state_) {
    case DISABLED:
    case NOTHING:
      break;
    case LAST_CANCEL_STOPPED_FLING:
    case SUPPRESSING_TAPS:
      suppress = true;
      break;
  }
#if BUILDFLAG(IS_ARKWEB)
  LOG(INFO) << "FlingTapDebug tap_end controller=" << this << " state=" << state_
            << " suppress=" << suppress;
#endif
  return suppress;
}

base::TimeTicks TapSuppressionController::Now() {
  return base::TimeTicks::Now();
}

}  // namespace input
