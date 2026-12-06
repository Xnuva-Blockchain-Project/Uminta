// Copyright (c) 2026 The XNUVA Blockchain Project developers
// Distributed under the MIT software license, see COPYING.
#ifndef AURZOLA_UTIL_SYNC_PROGRESS_H
#define AURZOLA_UTIL_SYNC_PROGRESS_H

#include <algorithm>
#include <cstdint>

namespace aurzola {
// Heuristic for a chain without calibrated transaction statistics.
// Not a consensus rule or proof of synchronisation. Header heights and
// elapsed time provide an estimate only; initialblockdownload is authoritative.
inline double EstimateSyncProgress(int validated_height, int header_height,
                                   int64_t header_time, int64_t now, int64_t spacing)
{
    const double validated = std::max(0, validated_height);
    const double known = std::max({1.0, validated, static_cast<double>(header_height)});
    // Ignore future timestamps and allow one target interval without
    // inventing additional blocks. Older tips remain estimates.
    const double elapsed = std::max(0.0, static_cast<double>(now) - static_cast<double>(header_time));
    const double extra = spacing > 0 ? std::max(0.0, elapsed / spacing - 1.0) : 0.0;
    return std::clamp(validated / (known + extra), 0.0, 1.0);
}
} // namespace aurzola
#endif // AURZOLA_UTIL_SYNC_PROGRESS_H
