// SPDX-License-Identifier: MIT
#ifndef XNUVA_QT_CPU_MINING_PAGE_H
#define XNUVA_QT_CPU_MINING_PAGE_H
#include <QWidget>
#include <QString>
#include <QElapsedTimer>
#include <functional>
#include <memory>
class WalletModel;
class QLabel;
class QPushButton;
class QSpinBox;
class MiningHashrateChart;
namespace node { class CpuMiningSession; }
namespace interfaces { class Node; }

class CpuMiningPage final : public QWidget
{
    Q_OBJECT
public:
    CpuMiningPage(interfaces::Node& node, std::function<WalletModel*()> wallet, QWidget* parent, std::function<QString(WalletModel*)> display_name = {});
    ~CpuMiningPage() override;
    void requestStop();
    bool busy() const { return bool(m_session); }
Q_SIGNALS:
    void activityChanged(bool active, bool stopping);
private:
    void startMining();
    void refresh();
    interfaces::Node& m_node;
    std::function<WalletModel*()> m_wallet;
    std::function<QString(WalletModel*)> m_display_name;
    std::unique_ptr<node::CpuMiningSession> m_session;
    QString m_reward_wallet_name;
    QLabel* m_reward_wallet;
    QLabel* m_algorithm;
    QLabel* m_hashrate;
    QLabel* m_blocks;
    QLabel* m_status;
    QLabel* m_average;
    QLabel* m_duration;
    QLabel* m_height;
    QLabel* m_difficulty;
    QLabel* m_subsidy;
    QLabel* m_rejected;
    QLabel* m_rewards;
    QLabel* m_details;
    MiningHashrateChart* m_chart;
    QElapsedTimer m_elapsed;
    QElapsedTimer m_stop_elapsed;
    QElapsedTimer m_sample_clock;
    double m_peak{0};
    QPushButton* m_start;
    QPushButton* m_stop;
    QSpinBox* m_threads;
};
#endif
