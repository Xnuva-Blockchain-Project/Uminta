// SPDX-License-Identifier: MIT
#include <qt/stakingpage.h>
#include <qt/walletmodel.h>
#include <chainparams.h>
#include <interfaces/node.h>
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

StakingPage::StakingPage(interfaces::Node& node,std::function<WalletModel*()> wallet,QWidget* parent)
    : QWidget(parent),m_node(node),m_wallet(std::move(wallet))
{
    auto* layout=new QVBoxLayout(this);
    auto* title=new QLabel(tr("Staking"),this);
    auto font=title->font(); font.setBold(true); font.setPointSize(font.pointSize()+3); title->setFont(font);
    layout->addWidget(title);
    auto* notice=new QLabel(tr("Isolated regtest qualification only. Select protected staking to use your encrypted protected record. Production staking is not authorised."),this);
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
    form->addRow(tr("Accepted stake blocks:"),m_blocks);
    layout->addLayout(form);
    m_protected_mode=new QCheckBox(tr("Use protected staking"),this);
    m_protected_mode->setObjectName("protectedStakingMode");
    layout->addWidget(m_protected_mode);
    layout->addStretch();
    auto* buttons=new QHBoxLayout;
    m_start=new QPushButton(tr("Start Staking"),this); m_start->setObjectName("stakingStart");
    m_stop=new QPushButton(tr("Stop Staking"),this); m_stop->setObjectName("stakingStop");
    buttons->addWidget(m_start); buttons->addWidget(m_stop);
    layout->addLayout(buttons);
    connect(m_start,&QPushButton::clicked,this,&StakingPage::start);
    connect(m_stop,&QPushButton::clicked,this,&StakingPage::requestStop);
    auto* timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,&StakingPage::refresh);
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
        Params().GetChainType()!=ChainType::REGTEST ||
        m_node.getNetworkActive()) return false;
    auto* model=m_wallet();
    return model && !model->wallet().isLocked() &&
        !model->wallet().privateKeysDisabled() && !model->wallet().hasExternalSigner();
}

void StakingPage::start()
{
    if (m_enabled || m_pending.valid() || !ready()) return;
    m_session_wallet=m_wallet()->wallet().getWalletName();
    m_protected_session=m_protected_mode->isChecked();
    m_cancel=std::stop_source{};
    m_enabled=true;
    m_last_slot=-1;
    m_accepted=0;
    m_blocks->setText(QStringLiteral("0"));
    m_status->setText(tr("Waiting for eligible stake"));
    qInfo("Uminta staking qualification: start control accepted");
    refresh();
}

void StakingPage::requestStop()
{
    if (m_enabled) qInfo("Uminta staking qualification: stop requested");
    m_cancel.request_stop();
    m_enabled=false;
    m_stop->setEnabled(false);
    m_status->setText(m_pending.valid()?tr("Stopping: waiting for outstanding work..."):tr("Stopped"));
}

void StakingPage::refresh() try
{
    using namespace std::chrono_literals;
    auto* model=m_node.context() && !m_node.shutdownRequested()?m_wallet():nullptr;
    m_selected->setText(model?model->getDisplayName():tr("No wallet loaded"));
    const bool available=ready();
    if (m_enabled && (!available || !model || model->wallet().getWalletName()!=m_session_wallet)) requestStop();
    if (m_pending.valid() && m_pending.wait_for(0s)==std::future_status::ready) {
        Attempt result=m_pending.get();
        if (result.submitted && result.accepted) {
            m_blocks->setText(QString::number(static_cast<qulonglong>(++m_accepted)));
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
            m_pending=std::async(std::launch::async,[node,stop=m_cancel.get_token(),block=std::move(result.block),parent=std::move(result.parent)]{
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
                    out.accepted=node->submitLocalQualificationStake(block,stop);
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
        const int64_t slot=QDateTime::currentSecsSinceEpoch()/16;
        if (slot!=m_last_slot) {
            m_last_slot=slot;
            auto* node=&m_node;
            m_pending=std::async(std::launch::async,[node,stop=m_cancel.get_token(),wallet=m_session_wallet,protected_mode=m_protected_session,slot]{
                Attempt out;
                try {
                    if (stop.stop_requested() || node->shutdownRequested()) { out.waiting=true; return out; }
                    UniValue result;
                    if (protected_mode) {
                        out.parent=node->executeRpc("getbestblockhash",UniValue(UniValue::VARR),"").get_str();
                        const std::string uri="/wallet/"+QUrl::toPercentEncoding(QString::fromStdString(wallet)).toStdString();
                        // Native wallet notifications/rescan persist this inventory.
                        // Do not rescan the entire chainstate every staking slot.
                        const auto inventory=node->executeRpc("getqualificationprotectedwallet",UniValue(UniValue::VARR),uri);
                        if (inventory["tip"].get_str()!=out.parent) { out.waiting=true; return out; }
                        if (inventory["coverage"].get_str()!="full-rescan") return out;
                        const auto& eligible=inventory["eligible"].getValues();
                        UniValue points(UniValue::VARR);
                        if (!eligible.empty()) {
                            const size_t groups=(eligible.size()+15)/16;
                            const size_t start=16*(static_cast<uint64_t>(slot)%groups);
                            for (size_t i=start;i<eligible.size() && i<start+16;++i)
                                points.push_back(eligible[i]);
                        }
                        if (points.empty()) { out.waiting=true; return out; }
                        UniValue params(UniValue::VARR); params.push_back(points);
                        result=node->executeRpc("selectqualificationprotectedstake",params,uri);
                        if (result.isNull() || node->executeRpc("getbestblockhash",UniValue(UniValue::VARR),"").get_str()!=out.parent) { out.waiting=true; return out; }
                    } else {
                        UniValue params(UniValue::VARR); params.push_back(0); params.push_back(wallet); params.push_back(true);
                        result=node->executeRpc("createqualificationstake",params,"");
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
    m_protected_mode->setEnabled(!m_enabled && !m_pending.valid());
    m_start->setEnabled(!m_enabled && !m_pending.valid() && available);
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
