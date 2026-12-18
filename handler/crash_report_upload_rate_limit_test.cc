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

#include <time.h>

#include <optional>

#include "gtest/gtest.h"
#include "util/misc/metrics.h"

namespace crashpad::test {
namespace {

using Metrics::CrashSkippedReason::kUnexpectedTime;
using Metrics::CrashSkippedReason::kUploadThrottled;

constexpr time_t kOneHour = 60 * 60;

TEST(CrashReportUploadRateLimitTest, ShouldRateLimit_OnePerHour) {
  const time_t now = time(nullptr);

  // Allow upload if the last upload attempt time is in the future, at or beyond
  // `kBackwardsClockTolerance`.
  auto should_rate_limit =
      ShouldRateLimit(now, now + kBackwardsClockTolerance + 1, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1u);

  should_rate_limit =
      ShouldRateLimit(now, now + kBackwardsClockTolerance, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1u);

  // Skip upload if the last attempt time is in the future but within
  // `kBackwardsClockTolerance`.
  should_rate_limit =
      ShouldRateLimit(now, now + kBackwardsClockTolerance - 1, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, kUnexpectedTime);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0);

  should_rate_limit = ShouldRateLimit(now, now + 1, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, kUnexpectedTime);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0);

  // Skip upload if the last attempt was under one interval ago.
  should_rate_limit = ShouldRateLimit(now, now, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, kUploadThrottled);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0);

  // Allow upload if the last attempt was one interval or more ago.
  should_rate_limit = ShouldRateLimit(now, now - kOneHour, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1);

  should_rate_limit = ShouldRateLimit(now, now - kOneHour - 1, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1);

  should_rate_limit = ShouldRateLimit(now, 0, kOneHour, 0, 1);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1);
}

TEST(CrashReportUploadRateLimitTest, ShouldRateLimit_UploadAttemptsAllowed) {
  const time_t now = time(nullptr);

  // Allow 6 upload attempts per 60 seconds, so a new upload attempt replenishes
  // every 10 seconds.
  constexpr time_t kIntervalSeconds = 60;
  constexpr unsigned int kMaxUploadAttemptsAllowed = 6;

  // After 9 seconds, 0.9 upload attempts should have replenished (and the
  // upload should be skipped).
  auto should_rate_limit = ShouldRateLimit(
      now, now - 9, kIntervalSeconds, 0, kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, kUploadThrottled);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0.9);

  // After 11 seconds, 1.1 allowed upload attempts should have replenished (and
  // the upload should be allowed).
  should_rate_limit = ShouldRateLimit(
      now, now - 11, kIntervalSeconds, 0, kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1.1);

  // After 20 seconds, 2.0 allowed upload attempts should have replenished.
  should_rate_limit = ShouldRateLimit(
      now, now - 20, kIntervalSeconds, 0, kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 2.0);

  // If the previous number of allowed upload attempts is greater than the
  // maximum, it should be capped.
  should_rate_limit = ShouldRateLimit(now,
                                      now,
                                      kIntervalSeconds,
                                      kMaxUploadAttemptsAllowed + 100,
                                      kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed,
            kMaxUploadAttemptsAllowed);

  // If there were previously 0.5 allowed upload attempts and 6 seconds have
  // elapsed, there should now be 1.1 allowed upload attempts.
  should_rate_limit = ShouldRateLimit(
      now, now - 6, kIntervalSeconds, 0.5, kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1.1);
}

// Handle invalid args without crashing, in case args came from, e.g., a
// corrupted settings file.
TEST(CrashReportUploadRateLimitTest, InvalidArgs) {
  const time_t now = time(nullptr);
  const time_t last_upload_attempt_time = now - 2;
  constexpr time_t kIntervalSeconds = 20;
  constexpr double kPreviousUploadAttemptsAllowed = 0;
  constexpr unsigned int kMaxUploadAttemptsAllowed = 5;

  // Handle an interval length of zero.
  auto should_rate_limit = ShouldRateLimit(now,
                                           last_upload_attempt_time,
                                           0,
                                           kPreviousUploadAttemptsAllowed,
                                           kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed,
            kMaxUploadAttemptsAllowed);

  // Handle zero, negative, or fractional maximum allowed attempts per interval.
  should_rate_limit = ShouldRateLimit(now,
                                      last_upload_attempt_time,
                                      kIntervalSeconds,
                                      kPreviousUploadAttemptsAllowed,
                                      0);
  EXPECT_EQ(should_rate_limit.skip_reason, kUploadThrottled);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0u);

  should_rate_limit = ShouldRateLimit(now,
                                      last_upload_attempt_time,
                                      kIntervalSeconds,
                                      kPreviousUploadAttemptsAllowed,
                                      -5);
  EXPECT_EQ(should_rate_limit.skip_reason, kUploadThrottled);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0u);

  should_rate_limit = ShouldRateLimit(now,
                                      last_upload_attempt_time,
                                      kIntervalSeconds,
                                      kPreviousUploadAttemptsAllowed,
                                      0.5);
  EXPECT_EQ(should_rate_limit.skip_reason, kUploadThrottled);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0u);

  // Handle negative previous allowed upload attempts.
  should_rate_limit = ShouldRateLimit(
      now, now, kIntervalSeconds, -10, kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, kUploadThrottled);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 0u);

  should_rate_limit = ShouldRateLimit(
      now, now - 4, kIntervalSeconds, -10, kMaxUploadAttemptsAllowed);
  EXPECT_EQ(should_rate_limit.skip_reason, std::nullopt);
  EXPECT_EQ(should_rate_limit.upload_attempts_allowed, 1u);
}

}  // namespace
}  // namespace crashpad::test
