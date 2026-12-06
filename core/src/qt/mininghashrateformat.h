// SPDX-License-Identifier: MIT
#ifndef AURZOLA_QT_MININGHASHRATEFORMAT_H
#define AURZOLA_QT_MININGHASHRATEFORMAT_H

#include <QCoreApplication>
#include <QString>

#include <cmath>

// Presentation only: the worker, chart samples and network accounting retain H/s.
inline QString FormatMiningHashrate(double rate)
{
    if (!std::isfinite(rate) || rate < 0.0) rate = 0.0;
    // Decimal SI units. Keep one decimal, using the same scale for the axis and labels.
    if (rate >= 999950000000.0) {
        return QCoreApplication::translate("CpuMiningPage", "%1 TH/s").arg(rate / 1e12, 0, 'f', 1);
    }
    if (rate >= 999950000.0) {
        return QCoreApplication::translate("CpuMiningPage", "%1 GH/s").arg(rate / 1e9, 0, 'f', 1);
    }
    if (rate >= 999950.0) {
        return QCoreApplication::translate("CpuMiningPage", "%1 MH/s").arg(rate / 1e6, 0, 'f', 1);
    }
    if (rate >= 999.95) {
        return QCoreApplication::translate("CpuMiningPage", "%1 kH/s").arg(rate / 1e3, 0, 'f', 1);
    }
    return QCoreApplication::translate("CpuMiningPage", "%1 H/s").arg(rate, 0, 'f', 1);
}
#endif // AURZOLA_QT_MININGHASHRATEFORMAT_H
