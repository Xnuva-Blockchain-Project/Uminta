// SPDX-License-Identifier: MIT
#pragma once

namespace node {
enum class ReindexRetryDecision { RETRY, DECLINED, INTERRUPTED };

// A GUI recovery question may block while a shutdown arrives. Sample the
// shutdown request on both sides of confirmation, and never clear it.
// No database I/O or permission to reindex is granted by this helper;
// callers must retain their existing eligibility and production guards.
template <typename ShutdownRequested, typename Confirm>
ReindexRetryDecision DecideReindexRetry(ShutdownRequested&& shutdown_requested, Confirm&& confirm)
{
    if (shutdown_requested()) return ReindexRetryDecision::INTERRUPTED;
    const bool accepted = confirm();
    if (shutdown_requested()) return ReindexRetryDecision::INTERRUPTED;
    return accepted ? ReindexRetryDecision::RETRY : ReindexRetryDecision::DECLINED;
}
} // namespace node
