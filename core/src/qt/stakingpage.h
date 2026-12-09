// SPDX-License-Identifier: MIT
#ifndef XNUVA_QT_STAKING_PAGE_H
#define XNUVA_QT_STAKING_PAGE_H
#include <QWidget>
#include <QElapsedTimer>
#include <consensus/amount.h>
#include <optional>
#include <QString>
#include <cstdint>
#include <functional>
#include <future>
#include <stop_token>
#include <string>
class QLabel;
class QCheckBox;
class QPushButton;
class WalletModel;
class StakeHistoryChart;
namespace interfaces { class Node; }

// Explicit local mainnet or isolated-regtest session. A pending candidate is discarded on
// stop, wallet change, locking or shutdown. No automatic startup.
class StakingPage final : public QWidget {
    Q_OBJECT
public:
    StakingPage(interfaces::Node& node, std::function<WalletModel*()> wallet, QWidget* parent, std::function<QString(WalletModel*)> display_name = {});
    ~StakingPage() override;
    void requestStop();
    bool busy() const { return m_enabled || m_pending.valid(); }
private:
    struct Attempt {
        bool submitted{false};
        bool accepted{false};
        bool waiting{false};
        std::optional<CAmount> reward;
        std::optional<uint64_t> eligible_count;
        std::optional<CAmount> eligible_amount;
        std::string block;
        std::string message;
        std::string parent; // Protected candidate's observed active tip
    };
    bool ready() const;
    void start();
    void refresh();
    interfaces::Node& m_node;
    std::function<WalletModel*()> m_wallet;
    std::function<QString(WalletModel*)> m_display_name;
    std::future<Attempt> m_pending;
    std::stop_source m_cancel;
    std::function<bool()> m_wallet_guard;
    std::string m_session_wallet;
    int64_t m_last_slot{-1};
    uint64_t m_accepted{0};
    CAmount m_session_rewards{0};
    bool m_rewards_known{true};
    QElapsedTimer m_elapsed;
    QElapsedTimer m_network_sample;
    qint64 m_sample_second{-1};
    bool m_enabled{false};
    bool m_protected_session{false};
    QCheckBox* m_protected_mode;
    QLabel* m_status;
    QLabel* m_selected;
    QLabel* m_network_height;
    QLabel* m_next_subsidy;
    QLabel* m_blocks;
    QLabel* m_rewards;
    QLabel* m_duration;
    QLabel* m_last_accepted;
    QLabel* m_eligible;
    StakeHistoryChart* m_chart;
    QPushButton* m_start;
    QPushButton* m_stop;
};
#endif
