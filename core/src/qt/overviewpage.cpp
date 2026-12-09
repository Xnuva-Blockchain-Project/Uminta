// Copyright (c) 2011-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/overviewpage.h>
#include <qt/forms/ui_overviewpage.h>

#include <qt/bitcoinunits.h>
#include <qt/clientmodel.h>
#include <qt/guiconstants.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/transactionfilterproxy.h>
#include <qt/transactionoverviewwidget.h>
#include <qt/transactiontablemodel.h>
#include <qt/walletmodel.h>

#include <interfaces/node.h>
#include <univalue.h>

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QDateTime>
#include <QPainter>
#include <QStatusTipEvent>
#include <QTimer>
#include <chrono>

#include <algorithm>
#include <map>

#define DECORATION_SIZE 54
#define NUM_ITEMS 5

Q_DECLARE_METATYPE(interfaces::WalletBalances)

class TxViewDelegate : public QAbstractItemDelegate
{
    Q_OBJECT
public:
    explicit TxViewDelegate(const PlatformStyle* _platformStyle, QObject* parent = nullptr)
        : QAbstractItemDelegate(parent), platformStyle(_platformStyle)
    {
        connect(this, &TxViewDelegate::width_changed, this, &TxViewDelegate::sizeHintChanged);
    }

    inline void paint(QPainter *painter, const QStyleOptionViewItem &option,
                      const QModelIndex &index ) const override
    {
        painter->save();

        QIcon icon = qvariant_cast<QIcon>(index.data(TransactionTableModel::RawDecorationRole));
        QRect mainRect = option.rect;
        QRect decorationRect(mainRect.topLeft(), QSize(DECORATION_SIZE, DECORATION_SIZE));
        int xspace = DECORATION_SIZE + 8;
        int ypad = 6;
        int halfheight = (mainRect.height() - 2*ypad)/2;
        QRect amountRect(mainRect.left() + xspace, mainRect.top()+ypad, mainRect.width() - xspace, halfheight);
        QRect addressRect(mainRect.left() + xspace, mainRect.top()+ypad+halfheight, mainRect.width() - xspace, halfheight);
        icon = platformStyle->SingleColorIcon(icon);
        icon.paint(painter, decorationRect);

        QDateTime date = index.data(TransactionTableModel::DateRole).toDateTime();
        QString address = index.data(Qt::DisplayRole).toString();
        qint64 amount = index.data(TransactionTableModel::AmountRole).toLongLong();
        bool confirmed = index.data(TransactionTableModel::ConfirmedRole).toBool();
        QVariant value = index.data(Qt::ForegroundRole);
        QColor foreground = option.palette.color(QPalette::Text);
        if(value.canConvert<QBrush>())
        {
            QBrush brush = qvariant_cast<QBrush>(value);
            foreground = brush.color();
        }

        painter->setPen(foreground);
        QRect boundingRect;
        painter->drawText(addressRect, Qt::AlignLeft | Qt::AlignVCenter, address, &boundingRect);

        if(amount < 0)
        {
            foreground = COLOR_NEGATIVE;
        }
        else if(!confirmed)
        {
            foreground = COLOR_UNCONFIRMED;
        }
        else
        {
            foreground = option.palette.color(QPalette::Text);
        }
        painter->setPen(foreground);
        QString amountText = BitcoinUnits::formatWithUnit(unit, amount, true, BitcoinUnits::SeparatorStyle::ALWAYS);
        if(!confirmed)
        {
            amountText = QString("[") + amountText + QString("]");
        }

        QRect amount_bounding_rect;
        painter->drawText(amountRect, Qt::AlignRight | Qt::AlignVCenter, amountText, &amount_bounding_rect);

        painter->setPen(option.palette.color(QPalette::Text));
        QRect date_bounding_rect;
        painter->drawText(amountRect, Qt::AlignLeft | Qt::AlignVCenter, GUIUtil::dateTimeStr(date), &date_bounding_rect);

        // 0.4*date_bounding_rect.width() is used to visually distinguish a date from an amount.
        const int minimum_width = 1.4 * date_bounding_rect.width() + amount_bounding_rect.width();
        const auto search = m_minimum_width.find(index.row());
        if (search == m_minimum_width.end() || search->second != minimum_width) {
            m_minimum_width[index.row()] = minimum_width;
            Q_EMIT width_changed(index);
        }

        painter->restore();
    }

    inline QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto search = m_minimum_width.find(index.row());
        const int minimum_text_width = search == m_minimum_width.end() ? 0 : search->second;
        return {DECORATION_SIZE + 8 + minimum_text_width, DECORATION_SIZE};
    }

    BitcoinUnit unit{BitcoinUnit::BTC};

Q_SIGNALS:
    //! An intermediate signal for emitting from the `paint() const` member function.
    void width_changed(const QModelIndex& index) const;

private:
    const PlatformStyle* platformStyle;
    mutable std::map<int, int> m_minimum_width;
};

#include <qt/overviewpage.moc>

// Read-only status for the currently selected local node. No production-active
// interpretation is supported by schema v1, even if a provider is present.
QString ShieldStatusText(const UniValue& status)
{
    const auto unknown = OverviewPage::tr("Quantum Shield: status unavailable. Protection is not verified.");
    try {
        if (!status.isObject() || status["schema_version"].getInt<int>() != 1) return unknown;
        const bool production=status["status"].get_str()=="integrated" &&
            status["activation_status"].get_str()=="active";
        if (!production && (status["status"].get_str()!="not_integrated" ||
            status["activation_status"].get_str()!="not_configured")) return unknown;
        if (!status["legacy_outputs_protected"].isFalse() ||
            !status["consensus_integrated"].isBool() ||
            status["consensus_integrated"].isTrue()!=production ||
            !status["protected_receiving_enabled"].isBool() ||
            !status["protected_spending_enabled"].isBool()) return unknown;
        if (!production && (!status["protected_receiving_enabled"].isFalse() ||
            !status["protected_spending_enabled"].isFalse())) return unknown;
        for (const auto* field : {"candidate_native_paths_built", "candidate_wallet_built",
                                  "candidate_modules_built", "provider_available",
                                  "fixture_enforcement_enabled"}) {
            if (!status[field].isBool()) return unknown;
        }
        const auto chain = status["chain"].get_str();
        if (chain != "main" && chain != "test" && chain != "testnet4" &&
            chain != "signet" && chain != "regtest") return unknown;
        const auto height = status["blocks"].getInt<int>();
        const auto tip = status["bestblockhash"].get_str();
        if (height < -1 || tip.size() != 64 || tip.find_first_not_of("0123456789abcdef") != std::string::npos ||
            ((height == -1) != (tip == std::string(64, '0')))) return unknown;
        if (status["candidate_wallet_built"].isTrue() && !status["candidate_native_paths_built"].isTrue()) return unknown;
        if (status["provider_available"].isTrue() && !status["candidate_modules_built"].isTrue()) return unknown;
        // Optional additive v1 field: older nodes remain compatible.
        if (!status["operational_regtest_enforcement"].isNull() && !status["operational_regtest_enforcement"].isBool()) return unknown;
        if (production) {
            const bool custody=status["provider_available"].isTrue() && status["candidate_wallet_built"].isTrue();
            if (chain!="main" || height<1 || !status["candidate_native_paths_built"].isTrue() ||
                !status["candidate_modules_built"].isTrue() || !status["fixture_enforcement_enabled"].isFalse() ||
                status["operational_regtest_enforcement"].isTrue() ||
                status["protected_receiving_enabled"].isTrue()!=custody ||
                status["protected_spending_enabled"].isTrue()!=custody) return unknown;
            if (!custody) return OverviewPage::tr("Quantum Shield: production consensus active; protected wallet operations unavailable. Ordinary holdings are not automatically protected.");
            return OverviewPage::tr("Quantum Shield: production consensus active; protected receiving and spending enabled. Ordinary holdings are not automatically protected.");
        }
        if (status["operational_regtest_enforcement"].isTrue()) {
            if (chain!="regtest" || !status["candidate_native_paths_built"].isTrue() ||
                !status["candidate_modules_built"].isTrue()) return unknown;
            if (!status["provider_available"].isTrue()) return OverviewPage::tr("Quantum Shield: operational regtest configured; provider unavailable. Protection is not verified.");
            return OverviewPage::tr("Quantum Shield: operational regtest configured; provider available. Production protection inactive.");
        }
        if (status["fixture_enforcement_enabled"].isTrue()) {
            if (chain != "regtest" || !status["candidate_native_paths_built"].isTrue() ||
                !status["candidate_modules_built"].isTrue()) return unknown;
            if (!status["provider_available"].isTrue()) return OverviewPage::tr("Quantum Shield: regtest fixture configured; provider unavailable. Protection is not verified.");
            return OverviewPage::tr("Quantum Shield: regtest enforcement configured; provider available. Production protection is inactive.");
        }
        return OverviewPage::tr("Quantum Shield: production protection inactive. Existing holdings are not automatically protected.");
    } catch (...) {
        return unknown;
    }
}

OverviewPage::OverviewPage(const PlatformStyle *platformStyle, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::OverviewPage),
    m_platform_style{platformStyle},
    txdelegate(new TxViewDelegate(platformStyle, this))
{
    ui->setupUi(this);
    ui->labelQuantumShieldStatus->setTextFormat(Qt::PlainText);
    ui->labelQuantumShieldStatus->setText(ShieldStatusText(UniValue{}));
    m_shield_refresh = new QPushButton(tr("Refresh Quantum Shield status"), this);
    m_shield_refresh->setObjectName("refreshQuantumShieldStatus");
    ui->topLayout->insertWidget(2, m_shield_refresh);
    ui->labelQuantumShieldStatus->hide();
    m_shield_refresh->hide();
    connect(m_shield_refresh, &QPushButton::clicked, this, [this] {
        m_shield_age.invalidate(); refreshShieldStatus();
    });
    m_shield_timer = new QTimer(this);
    m_shield_timer->setObjectName("quantumShieldStatusTimer");
    m_shield_timer->setInterval(250);
    connect(m_shield_timer, &QTimer::timeout, this, &OverviewPage::refreshShieldStatus);
    // Start only when both models are attached.

    // use a SingleColorIcon for the "out of sync warning" icon
    QIcon icon = m_platform_style->SingleColorIcon(QStringLiteral(":/icons/warning"));
    ui->labelTransactionsStatus->setIcon(icon);
    ui->labelWalletStatus->setIcon(icon);

    // Recent transactions
    ui->listTransactions->setItemDelegate(txdelegate);
    ui->listTransactions->setIconSize(QSize(DECORATION_SIZE, DECORATION_SIZE));
    ui->listTransactions->setMinimumHeight(NUM_ITEMS * (DECORATION_SIZE + 2));
    ui->listTransactions->setAttribute(Qt::WA_MacShowFocusRect, false);

    connect(ui->listTransactions, &TransactionOverviewWidget::clicked, this, &OverviewPage::handleTransactionClicked);

    // start with displaying the "out of sync" warnings
    showOutOfSyncWarning(true);
    connect(ui->labelWalletStatus, &QPushButton::clicked, this, &OverviewPage::outOfSyncWarningClicked);
    connect(ui->labelTransactionsStatus, &QPushButton::clicked, this, &OverviewPage::outOfSyncWarningClicked);
}

void OverviewPage::handleTransactionClicked(const QModelIndex &index)
{
    if(filter)
        Q_EMIT transactionClicked(filter->mapToSource(index));
}

void OverviewPage::setPrivacy(bool privacy)
{
    m_privacy = privacy;
    if (!clientModel || !walletModel) return;
    clientModel->getOptionsModel()->setOption(OptionsModel::OptionID::MaskValues, privacy);
    const auto& balances = walletModel->getCachedBalance();
    if (balances.balance != -1) {
        setBalance(balances);
    }

    ui->listTransactions->setVisible(!m_privacy);

    const QString status_tip = m_privacy ? tr("Privacy mode activated for the Overview tab. To unmask the values, uncheck Settings->Mask values.") : "";
    setStatusTip(status_tip);
    QStatusTipEvent event(status_tip);
    QApplication::sendEvent(this, &event);
}

OverviewPage::~OverviewPage()
{
    m_shield_timer->stop();
    if (m_shield_status.valid()) m_shield_status.wait();
    delete ui;
}

void OverviewPage::setBalance(const interfaces::WalletBalances& balances)
{
    if (!walletModel || !walletModel->getOptionsModel()) return;
    BitcoinUnit unit = walletModel->getOptionsModel()->getDisplayUnit();
    ui->labelBalance->setText(BitcoinUnits::formatWithPrivacy(unit, balances.balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
    ui->labelUnconfirmed->setText(BitcoinUnits::formatWithPrivacy(unit, balances.unconfirmed_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
    ui->labelImmature->setText(BitcoinUnits::formatWithPrivacy(unit, balances.immature_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
    ui->labelTotal->setText(BitcoinUnits::formatWithPrivacy(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
    // only show immature (newly mined) balance if it's non-zero, so as not to complicate things
    // for the non-mining users
    bool showImmature = balances.immature_balance != 0;

    ui->labelImmature->setVisible(showImmature);
    ui->labelImmatureText->setVisible(showImmature);
}

void OverviewPage::refreshShieldStatus()
{
    using namespace std::chrono_literals;
    // The shutdown path detaches the client before deleting wallet models.
    // Never touch the native wallet interface once either model is detached.
    if (!clientModel || !walletModel) {
        m_shield_timer->stop();
        ui->labelQuantumShieldStatus->hide();
        m_shield_refresh->hide();
        m_shield_age.invalidate();
        ui->labelQuantumShieldStatus->setText(ShieldStatusText(UniValue{}));
        return;
    }
    // Match Shield navigation: the native record marker is independent of
    // display aliases and lock state. Ordinary wallets do not poll Shield.
    const bool has_record=walletModel->wallet().hasProtectedRecord();
    ui->labelQuantumShieldStatus->setVisible(has_record);
    m_shield_refresh->setVisible(has_record);
    if (m_shield_status.valid() && m_shield_status.wait_for(0s)==std::future_status::ready) {
        try {
            const auto result=m_shield_status.get();
            if (has_record) ui->labelQuantumShieldStatus->setText(result);
        } catch (...) { ui->labelQuantumShieldStatus->setText(ShieldStatusText(UniValue{})); }
    }
    if (!has_record) {
        m_shield_age.invalidate();
        ui->labelQuantumShieldStatus->setText(ShieldStatusText(UniValue{}));
        return;
    }
    if (!isVisible() || m_shield_status.valid() ||
        (m_shield_age.isValid() && m_shield_age.elapsed()<10000)) return;
    auto* node=&clientModel->node();
    if (node->shutdownRequested()) return;
    m_shield_age.start();
    try {
        m_shield_status=std::async(std::launch::async,[node] {
            try { return ShieldStatusText(node->executeRpc("getquantumshieldinfo",UniValue(UniValue::VARR),"")); }
            catch (...) { return ShieldStatusText(UniValue{}); }
        });
    } catch (...) { ui->labelQuantumShieldStatus->setText(ShieldStatusText(UniValue{})); }
}

void OverviewPage::setClientModel(ClientModel *model)
{
    // Quiesce before the controller can destroy wallet models.
    m_shield_timer->stop();
    if (m_shield_status.valid()) { m_shield_status.wait(); m_shield_status=std::future<QString>{}; }
    m_shield_age.invalidate();
    this->clientModel = model;
    ui->labelQuantumShieldStatus->setText(ShieldStatusText(UniValue{}));
    if (model) {
        // Show warning, for example if this is a prerelease version
        connect(model, &ClientModel::alertsChanged, this, &OverviewPage::updateAlerts);
        updateAlerts(model->getStatusBarWarnings());

        connect(model->getOptionsModel(), &OptionsModel::fontForMoneyChanged, this, &OverviewPage::setMonospacedFont);
        setMonospacedFont(clientModel->getOptionsModel()->getFontForMoney());
    }
    if (clientModel && walletModel) m_shield_timer->start();
    refreshShieldStatus();
}

void OverviewPage::setWalletModel(WalletModel *model)
{
    m_shield_timer->stop();
    if (m_shield_status.valid()) { m_shield_status.wait(); m_shield_status=std::future<QString>{}; }
    this->walletModel = model;
    m_shield_age.invalidate();
    if (clientModel && walletModel) m_shield_timer->start();
    refreshShieldStatus();
    if(model && model->getOptionsModel())
    {
        // Set up transaction list
        filter.reset(new TransactionFilterProxy());
        filter->setSourceModel(model->getTransactionTableModel());
        filter->setDynamicSortFilter(true);
        filter->setSortRole(Qt::EditRole);
        filter->setShowInactive(false);
        filter->sort(TransactionTableModel::Date, Qt::DescendingOrder);

        ui->listTransactions->setModel(filter.get());
        ui->listTransactions->setModelColumn(TransactionTableModel::ToAddress);

        connect(filter.get(), &TransactionFilterProxy::rowsInserted, this, &OverviewPage::LimitTransactionRows);
        connect(filter.get(), &TransactionFilterProxy::rowsRemoved, this, &OverviewPage::LimitTransactionRows);
        connect(filter.get(), &TransactionFilterProxy::rowsMoved, this, &OverviewPage::LimitTransactionRows);
        LimitTransactionRows();
        // Keep up to date with wallet
        setBalance(model->getCachedBalance());
        connect(model, &WalletModel::balanceChanged, this, &OverviewPage::setBalance);

        connect(model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &OverviewPage::updateDisplayUnit);
    }

    // update the display unit, to not use the default ("BTC")
    updateDisplayUnit();
}

void OverviewPage::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::PaletteChange) {
        QIcon icon = m_platform_style->SingleColorIcon(QStringLiteral(":/icons/warning"));
        ui->labelTransactionsStatus->setIcon(icon);
        ui->labelWalletStatus->setIcon(icon);
    }

    QWidget::changeEvent(e);
}

// Only show most recent NUM_ITEMS rows
void OverviewPage::LimitTransactionRows()
{
    if (filter && ui->listTransactions && ui->listTransactions->model() && filter.get() == ui->listTransactions->model()) {
        for (int i = 0; i < filter->rowCount(); ++i) {
            ui->listTransactions->setRowHidden(i, i >= NUM_ITEMS);
        }
    }
}

void OverviewPage::updateDisplayUnit()
{
    if (walletModel && walletModel->getOptionsModel()) {
        const auto& balances = walletModel->getCachedBalance();
        if (balances.balance != -1) {
            setBalance(balances);
        }

        // Update txdelegate->unit with the current unit
        txdelegate->unit = walletModel->getOptionsModel()->getDisplayUnit();

        ui->listTransactions->update();
    }
}

void OverviewPage::updateAlerts(const QString &warnings)
{
    this->ui->labelAlerts->setVisible(!warnings.isEmpty());
    this->ui->labelAlerts->setText(warnings);
}

void OverviewPage::showOutOfSyncWarning(bool fShow)
{
    ui->labelWalletStatus->setVisible(fShow);
    ui->labelTransactionsStatus->setVisible(fShow);
}

void OverviewPage::setMonospacedFont(const QFont& f)
{
    ui->labelBalance->setFont(f);
    ui->labelUnconfirmed->setFont(f);
    ui->labelImmature->setFont(f);
    ui->labelTotal->setFont(f);
}
