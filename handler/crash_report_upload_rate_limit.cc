// Copyright 2025 The Crashpad Authors
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "handler/crash_report_upload_rate_limit.h"

#include <stdint.h>
#include <time.h>

#include <algorithm>
#include <optional>

#include "util/misc/metrics.h"

namespace crashpad {

ShouldRateLimitResult ShouldRateLimit(
    time_t now,
    time_t last_upload_attempt_time,
    uint32_t interval_seconds,
    double upload_attempts_allowed_after_last_upload_attempt,
    double max_upload_attempts_allowed) {
  if (max_upload_attempts_allowed < 1) {
    return {0, Metrics::CrashSkippedReason::kUploadThrottled};
  }

  if (now >= last_upload_attempt_time) {
    if (interval_seconds == 0) {
      return {max_upload_attempts_allowed, std::nullopt};
    }
    // Calculate the number of upload attempts allowed now based on the time
    // elapsed since the last upload attempt.
    const time_t elapsed_seconds = now - last_upload_attempt_time;
    double upload_attempts_allowed =
        std::max(0.0, upload_attempts_allowed_after_last_upload_attempt);
    // Make `replenished` fractional so that attempts replenish even when a full
    // interval hasn't elapsed since the last crash.
    const double replenished =
        (elapsed_seconds * max_upload_attempts_allowed) / interval_seconds;
    upload_attempts_allowed = std::min(upload_attempts_allowed + replenished,
                                       max_upload_attempts_allowed);
    return {
        upload_attempts_allowed,
        upload_attempts_allowed < 1
            ? std::make_optional(Metrics::CrashSkippedReason::kUploadThrottled)
            : std::nullopt};
  } else if (last_upload_attempt_time - now < kBackwardsClockTolerance) {
    // The most recent upload attempt purportedly occurred in the future. If
    // it “happened” at least `kBackwardsClockTolerance` in the future, assume
    // that the last upload attempt time is bogus, attempt to upload the report,
    // and reset allowed uploads to the maximum. If the most recent upload time
    // is in the future but within `kBackwardsClockTolerance`, accept it and
    // don’t attempt to upload the report.
    return {upload_attempts_allowed_after_last_upload_attempt,
            Metrics::CrashSkippedReason::kUnexpectedTime};
  }
  return {max_upload_attempts_allowed, std::nullopt};
}

}  // namespace crashpad
