// SPDX-License-Identifier: MIT
#include <qt/stakingpage.h>
#include <walletgui.h>
#include <qt/bitcoinunits.h>
#include <QPainter>
#include <QPainterPath>
#include <QGroupBox>
#include <QSizePolicy>
#include <algorithm>
#include <deque>
#include <limits>
#include <qt/walletmodel.h>
#include <chainparams.h>
#include <interfaces/node.h>
#include <node/cpu_mining.h>
#include <interfaces/wallet.h>
#include <rpc/protocol.h>
#include <univalue.h>
#include <util/chaintype.h>
#include <QDateTime>
#include <QCheckBox>
#include <QUrl>
#include <QDebug>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <utility>

// Cumulative, bounded session history; no artificial hash rate or estimated yield.
class StakeHistoryChart final : public QWidget {
    std::deque<std::pair<qint64,uint64_t>> m_samples;
public:
    explicit StakeHistoryChart(QWidget* parent):QWidget(parent) {
        setMinimumHeight(100);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setAccessibleName(tr("Accepted stake history"));
    }
    void clear() { m_samples.clear(); update(); }
    void append(qint64 elapsed,uint64_t accepted) {
        if (!m_samples.empty() && m_samples.back().first==elapsed && !(elapsed==0 && m_samples.back().second==0 && accepted>0)) m_samples.back().second=accepted;
        else m_samples.emplace_back(elapsed,accepted);
        while(m_samples.size()>1 && (m_samples.size()>1801 || elapsed-m_samples.front().first>1800)) m_samples.pop_front();
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const qint64 end=m_samples.empty()?0:m_samples.back().first;
        const qint64 begin=m_samples.empty()?0:m_samples.front().first;
        const double span=double(std::max<qint64>(1,end-begin));
        const uint64_t ceiling=m_samples.empty()?1:std::max<uint64_t>(1,m_samples.back().second);
        const QRectF plot=QRectF(rect()).adjusted(48,12,-12,-25);
        if(plot.width()<=0 || plot.height()<=0) return;
        p.setPen(palette().color(QPalette::Mid));
        p.drawLine(plot.bottomLeft(),plot.bottomRight());
        p.drawLine(plot.topLeft(),plot.bottomLeft());
        p.setPen(palette().color(QPalette::Text));
        p.drawText(QRectF(0,0,43,24),Qt::AlignRight|Qt::AlignVCenter,QString::number(static_cast<qulonglong>(ceiling)));
        p.drawText(QRectF(0,plot.bottom()-12,43,24),Qt::AlignRight|Qt::AlignVCenter,QStringLiteral("0"));
        p.drawText(QRectF(plot.left(),plot.bottom()+3,plot.width(),20),Qt::AlignLeft,begin==0?tr("Session start"):tr("Earlier"));
        p.drawText(QRectF(plot.left(),plot.bottom()+3,plot.width(),20),Qt::AlignRight,tr("%1 s").arg(end));
        QPainterPath line;
        QPointF previous;
        bool first=true;
        for(const auto& sample:m_samples) {
            const QPointF point(plot.left()+plot.width()*double(sample.first-begin)/span,
                plot.bottom()-plot.height()*double(sample.second)/double(ceiling));
            if(first) { line.moveTo(point); first=false; }
            else { line.lineTo(point.x(),previous.y()); line.lineTo(point); }
            previous=point;
        }
        p.setPen(QPen(palette().color(QPalette::Highlight),2));
        p.drawPath(line);
        if(m_samples.size()==1) p.drawPoint(previous);
    }
};

StakingPage::StakingPage(interfaces::Node& node,std::function<WalletModel*()> wallet,QWidget* parent,std::function<QString(WalletModel*)> display_name)
    : QWidget(parent),m_node(node),m_wallet(std::move(wallet)),m_display_name(std::move(display_name))
{
    auto* layout=new QVBoxLayout(this);
    auto* title=new QLabel(tr("Staking"),this);
    auto font=title->font(); font.setBold(true); font.setPointSize(font.pointSize()+3); title->setFont(font);
    layout->addWidget(title);
    auto* notice=new QLabel(Params().GetChainType()==ChainType::MAIN
        ?tr("Mainnet staking requires a ready node and an eligible unlocked local wallet. Start staking explicitly. Rewards are not guaranteed.")
        :tr("Isolated regtest qualification only. Test rewards have no monetary value."),this);
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto* form=new QFormLayout;
    m_selected=new QLabel(this);
    m_selected->setTextFormat(Qt::PlainText);
    m_status=new QLabel(tr("Stopped"),this); m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setObjectName("stakingStatus");
    m_blocks=new QLabel(QStringLiteral("0"),this); m_blocks->setObjectName("stakingAccepted");
    form->addRow(tr("Wallet:"),m_selected);
    form->addRow(tr("Status:"),m_status);
    m_network_height=new QLabel(tr("Unavailable"),this);
    m_next_subsidy=new QLabel(tr("Unavailable"),this);
    m_next_subsidy->setToolTip(tr("Public staking subsidy if the next block is proof of stake, excluding fees and returned principal. Not a prediction of wallet eligibility or successful staking."));
    form->addRow(tr("Block height:"),m_network_height);
    form->addRow(tr("Next staking subsidy:"),m_next_subsidy);
    form->addRow(tr("Accepted stake blocks:"),m_blocks);
    m_rewards=new QLabel(BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,0),this);
    m_rewards->setToolTip(tr("Gross public reward output of locally accepted stakes, including fees; excludes returned principal and development output. Not a spendable balance or reorg-adjusted total."));
    m_duration=new QLabel(QStringLiteral("00:00:00"),this);
    m_last_accepted=new QLabel(tr("None"),this);
    m_eligible=new QLabel(tr("Not measured"),this);
    form->addRow(tr("Session rewards:"),m_rewards);
    form->addRow(tr("Elapsed session time:"),m_duration);
    form->addRow(tr("Last accepted stake:"),m_last_accepted);
    form->addRow(tr("Eligible protected staking:"),m_eligible);
    m_eligible->setToolTip(tr("Authenticated eligible value and output count at the last protected inventory observation; not an estimate or ordinary wallet balance."));
    layout->addLayout(form);
    m_protected_mode=new QCheckBox(tr("Use protected staking"),this);
    m_protected_mode->setObjectName("protectedStakingMode");
    layout->addWidget(m_protected_mode);
    auto* maturity=new QLabel(tr("Eligible stake is not your spendable balance. Returned stake principal may need to mature again. See Quantum Shield Help for protected holdings."),this);
    maturity->setWordWrap(true); layout->addWidget(maturity);
    auto* history=new QGroupBox(tr("Accepted stake history"),this);
    auto* history_layout=new QVBoxLayout(history);
    m_chart=new StakeHistoryChart(history);
    history_layout->addWidget(m_chart);
    layout->addWidget(history,1);
    auto* buttons=new QHBoxLayout;
    m_start=new QPushButton(tr("Start Staking"),this); m_start->setObjectName("stakingStart");
    m_stop=new QPushButton(tr("Stop Staking"),this); m_stop->setObjectName("stakingStop");
    buttons->addWidget(m_start); buttons->addWidget(m_stop);
    layout->addLayout(buttons);
    connect(m_start,&QPushButton::clicked,this,&StakingPage::start);
    connect(m_stop,&QPushButton::clicked,this,&StakingPage::requestStop);
    auto* timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,&StakingPage::refresh);
    m_network_sample.start();
    timer->start(250);
    refresh();
}

StakingPage::~StakingPage()
{
    requestStop();
    // The owner destroys the page before node teardown. At most one bounded
    // RPC is in flight; no candidate can be submitted after this destructor.
    if (m_pending.valid()) m_pending.wait();
}

bool StakingPage::ready() const
{
    if (!m_node.context() || m_node.shutdownRequested() ||
        !m_node.localStakingSlotSeconds()) return false;
    auto* model=m_wallet();
    return model && !model->wallet().isLocked() &&
        !model->wallet().privateKeysDisabled() && !model->wallet().hasExternalSigner();
}

void StakingPage::start()
{
    if (m_enabled || m_pending.valid() || !xnuva::gui::stakingEnabled() || !ready()) return;
    m_wallet_guard=m_wallet()->wallet().localStakingGuard();
    if (!m_wallet_guard || !m_wallet_guard()) return;
    m_session_wallet=m_wallet()->wallet().getWalletName();
    m_protected_session=m_protected_mode->isChecked() && m_wallet()->wallet().hasProtectedRecord();
    m_cancel=std::stop_source{};
    m_enabled=true;
    m_last_slot=-1;
    m_accepted=0;
    m_session_rewards=0;
    m_rewards_known=true;
    m_rewards->setText(BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,0));
    m_last_accepted->setText(tr("None"));
    m_eligible->setText(tr("Not measured"));
    m_duration->setText(QStringLiteral("00:00:00"));
    m_elapsed.start();
    m_sample_second=0;
    m_chart->clear();
    m_chart->append(0,0);
    m_blocks->setText(QStringLiteral("0"));
    m_status->setText(tr("Waiting for eligible stake"));
    qInfo("Uminta staking qualification: start control accepted");
    refresh();
}

void StakingPage::requestStop()
{
    if (m_enabled) qInfo("Uminta staking qualification: stop requested");
    m_cancel.request_stop();
    if (m_enabled && m_elapsed.isValid()) {
        const qint64 elapsed=m_elapsed.elapsed()/1000;
        m_duration->setText(xnuva::gui::sessionDuration(elapsed));
        m_sample_second=elapsed;
        m_chart->append(elapsed,m_accepted);
    }
    m_enabled=false;
    m_stop->setEnabled(false);
    m_status->setText(m_pending.valid()?tr("Stopping: waiting for outstanding work..."):tr("Stopped"));
}

void StakingPage::refresh() try
{
    using namespace std::chrono_literals;
    const bool node_ready=m_node.context() && !m_node.shutdownRequested();
    if (!node_ready || m_network_sample.elapsed()>=1000) {
        m_network_sample.restart();
        const auto network=node_ready?node::GetCpuMiningNetworkStatus(*m_node.context()):std::nullopt;
        m_network_height->setText(network?QString::number(network->height):tr("Unavailable"));
        m_next_subsidy->setText(network && network->next_stake_subsidy
            ?BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,*network->next_stake_subsidy):tr("Unavailable"));
    }
    auto* model=node_ready?m_wallet():nullptr;
    m_selected->setText(model?(m_display_name?m_display_name(model):model->getDisplayName()):tr("No wallet loaded"));
    const bool available=ready();
    if (m_enabled && (!available || !model || !m_wallet_guard || !m_wallet_guard() || model->wallet().getWalletName()!=m_session_wallet)) requestStop();
    if (m_pending.valid() && m_pending.wait_for(0s)==std::future_status::ready) {
        Attempt result=m_pending.get();
        if (result.eligible_count && result.eligible_amount) {
            m_eligible->setText(tr("%1 (%2 outputs)").arg(BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,*result.eligible_amount)).arg(static_cast<qulonglong>(*result.eligible_count)));
        }
        if (result.submitted && result.accepted) {
            m_blocks->setText(QString::number(static_cast<qulonglong>(++m_accepted)));
            if (!result.reward || *result.reward<0 ||
                *result.reward>std::numeric_limits<CAmount>::max()-m_session_rewards) m_rewards_known=false;
            else m_session_rewards+=*result.reward;
            m_rewards->setText(m_rewards_known?BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,m_session_rewards):tr("Incomplete — reward lookup unavailable"));
            m_last_accepted->setText(QDateTime::currentDateTime().toString(QStringLiteral("dd/MM/yyyy HH:mm:ss")));
            m_chart->append(std::max<qint64>(0,m_elapsed.elapsed()/1000),m_accepted);
            qInfo("Uminta staking qualification: stake accepted");
            if (!m_enabled) qInfo("Uminta staking qualification: previously admitted stake settled during stopping");
        }
        if (!m_enabled) {
            m_status->setText(tr("Stopped"));
        } else if (!result.submitted && result.accepted && available) {
            // Candidate creation never submits. Only the GUI thread can
            // authorise the next stage while the same wallet is unlocked.
            auto* node=&m_node;
            m_status->setText(tr("Submitting stake"));
            m_pending=std::async(std::launch::async,[node,stop=m_cancel.get_token(),wallet_guard=m_wallet_guard,block=std::move(result.block),parent=std::move(result.parent),hash=std::move(result.message)]{
                Attempt out; out.submitted=true;
                try {
                    if (!parent.empty() && node->executeRpc("getbestblockhash",UniValue(UniValue::VARR),"").get_str()!=parent) {
                        out.submitted=false; out.waiting=true; return out;
                    }
                    if (stop.stop_requested() || node->shutdownRequested()) {
                        out.submitted=false; out.waiting=true; return out;
                    }
                    // Cancellation now reaches native validation, including
                    // its post-proof, pre-index-admission boundary.
                    out.accepted=node->submitLocalQualificationStake(block,stop,wallet_guard);
                    if (out.accepted) {
                        // Keep acceptance independent of optional display accounting.
                        try {
                            UniValue args(UniValue::VARR); args.push_back(hash); args.push_back(2);
                            const auto accepted=node->executeRpc("getblock",args,"");
                            const auto& tx=accepted["tx"].getValues().at(1);
                            const auto& reward=tx["vout"].getValues().at(2)["value"];
                            CAmount amount{0};
                            if (accepted["hash"].get_str()==hash && reward.isNum() &&
                                BitcoinUnits::parse(BitcoinUnit::BTC,QString::fromStdString(reward.getValStr()),&amount) && amount>=0) out.reward=amount;
                        } catch (...) {} // The block is already accepted.
                    }
                    if (!out.accepted && stop.stop_requested()) out.waiting=true;
                } catch (...) { out.accepted=false; }
                return out;
            });
        } else if (result.waiting || (result.submitted && result.accepted)) {
            m_status->setText(tr("Waiting for eligible stake"));
        } else {
            m_enabled=false;
            m_status->setText(tr("Staking stopped due to an error."));
        }
    }
    if (m_enabled && !m_pending.valid() && available) {
        const auto slot_seconds=m_node.localStakingSlotSeconds();
        if (!slot_seconds) { requestStop(); return; }
        const int64_t slot=QDateTime::currentSecsSinceEpoch()/slot_seconds;
        if (slot!=m_last_slot) {
            m_last_slot=slot;
            auto* node=&m_node;
            const bool production=Params().GetChainType()==ChainType::MAIN;
            m_pending=std::async(std::launch::async,[node,stop=m_cancel.get_token(),wallet=m_session_wallet,protected_mode=m_protected_session,slot,production]{
                Attempt out;
                try {
                    if (stop.stop_requested() || node->shutdownRequested()) { out.waiting=true; return out; }
                    UniValue result;
                    if (protected_mode) {
                        out.parent=node->executeRpc("getbestblockhash",UniValue(UniValue::VARR),"").get_str();
                        const std::string uri="/wallet/"+QUrl::toPercentEncoding(QString::fromStdString(wallet)).toStdString();
                        // Native wallet notifications/rescan persist this inventory.
                        // Do not rescan the entire chainstate every staking slot.
                        const auto inventory=node->executeRpc(production?"getprotectedwallet":"getqualificationprotectedwallet",UniValue(UniValue::VARR),uri);
                        if (inventory["tip"].get_str()!=out.parent) { out.waiting=true; return out; }
                        if (inventory["coverage"].get_str()!="full-rescan") return out;
                        const auto& eligible=inventory["eligible"].getValues();
                        out.eligible_count=static_cast<uint64_t>(eligible.size());
                        CAmount eligible_amount{0};
                        if (inventory["eligible_amount"].isNum() && BitcoinUnits::parse(BitcoinUnit::BTC,QString::fromStdString(inventory["eligible_amount"].getValStr()),&eligible_amount) && eligible_amount>=0) out.eligible_amount=eligible_amount;
                        UniValue points(UniValue::VARR);
                        if (!eligible.empty()) {
                            const size_t groups=(eligible.size()+15)/16;
                            const size_t start=16*(static_cast<uint64_t>(slot)%groups);
                            for (size_t i=start;i<eligible.size() && i<start+16;++i)
                                points.push_back(eligible[i]);
                        }
                        if (points.empty()) { out.waiting=true; return out; }
                        UniValue params(UniValue::VARR); params.push_back(points);
                        result=node->executeRpc(production?"selectprotectedstake":"selectqualificationprotectedstake",params,uri);
                        if (result.isNull() || node->executeRpc("getbestblockhash",UniValue(UniValue::VARR),"").get_str()!=out.parent) { out.waiting=true; return out; }
                    } else {
                        UniValue params(UniValue::VARR); params.push_back(0); params.push_back(wallet); params.push_back(true);
                        result=node->executeRpc(production?"createproductionstake":"createqualificationstake",params,"");
                    }
                    if (stop.stop_requested() || node->shutdownRequested()) { out.waiting=true; return out; }
                    out.block=result["hex"].get_str(); out.message=result["hash"].get_str();
                    out.accepted=!out.block.empty() && !out.message.empty();
                } catch (const UniValue& error) {
                    out.waiting=error["code"].isNum() && error["code"].getInt<int>()==RPC_INVALID_PARAMETER;
                } catch (...) {}
                return out;
            });
        }
    }
    if (m_enabled && m_elapsed.isValid()) {
        const qint64 elapsed=m_elapsed.elapsed()/1000;
        if (elapsed!=m_sample_second) {
            m_sample_second=elapsed;
            m_duration->setText(xnuva::gui::sessionDuration(elapsed));
            m_chart->append(elapsed,m_accepted);
        }
    }
    const bool has_protected=model && model->wallet().hasProtectedRecord();
    if (!has_protected && !m_enabled && !m_pending.valid()) m_protected_mode->setChecked(false);
    m_protected_mode->setVisible(has_protected);
    m_protected_mode->setEnabled(has_protected && !m_enabled && !m_pending.valid());
    m_start->setEnabled(!m_enabled && !m_pending.valid() && available && xnuva::gui::stakingEnabled());
    m_stop->setEnabled(m_enabled);
}
catch (...) {
    // Fail closed on a task launch or result failure. No new attempts until
    // the operator explicitly starts again and the outstanding task is gone.
    m_cancel.request_stop();
    m_enabled=false;
    m_status->setText(tr("Staking stopped due to an error."));
    m_start->setEnabled(false);
    m_stop->setEnabled(false);
}
