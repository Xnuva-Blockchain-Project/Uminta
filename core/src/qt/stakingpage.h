// SPDX-License-Identifier: MIT
#ifndef XNUVA_QT_STAKING_PAGE_H
#define XNUVA_QT_STAKING_PAGE_H
#include <QWidget>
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
namespace interfaces { class Node; }

// Explicit isolated-regtest session. A pending candidate is discarded on
// stop, wallet change, locking or shutdown. No automatic startup.
class StakingPage final : public QWidget {
    Q_OBJECT
public:
    StakingPage(interfaces::Node& node, std::function<WalletModel*()> wallet, QWidget* parent);
    ~StakingPage() override;
    void requestStop();
private:
    struct Attempt {
        bool submitted{false};
        bool accepted{false};
        bool waiting{false};
        std::string block;
        std::string message;
        std::string parent; // Protected candidate's observed active tip
    };
    bool ready() const;
    void start();
    void refresh();
    interfaces::Node& m_node;
    std::function<WalletModel*()> m_wallet;
    std::future<Attempt> m_pending;
    std::stop_source m_cancel;
    std::string m_session_wallet;
    int64_t m_last_slot{-1};
    uint64_t m_accepted{0};
    bool m_enabled{false};
    bool m_protected_session{false};
    QCheckBox* m_protected_mode;
    QLabel* m_status;
    QLabel* m_selected;
    QLabel* m_blocks;
    QPushButton* m_start;
    QPushButton* m_stop;
};
#endif
