// SPDX-License-Identifier: MIT
#include <qt/cpuminingdialog.h>
#include <walletgui.h>
#include <qt/mininghashrateformat.h>
#include <qt/walletmodel.h>
#include <qt/bitcoinunits.h>
#include <addresstype.h>
#include <chainparams.h>
#include <interfaces/node.h>
#include <node/cpu_mining.h>
#include <util/chaintype.h>
#include <QFormLayout>
#include <QDebug>
#include <QFontMetrics>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSizePolicy>
#include <deque>
#include <cmath>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <exception>
#include <thread>
#include <utility>

// Lightweight native Qt chart; bounded history, no Qt Charts dependency.
class MiningHashrateChart final : public QWidget
{
    std::deque<std::pair<qint64,double>> m_samples;
    bool m_finished{false};
public:
    explicit MiningHashrateChart(QWidget* parent): QWidget(parent)
    {
        setMinimumHeight(65);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setAccessibleName(tr("Hash rate history"));
    }
    void clear() { m_samples.clear(); m_finished=false; update(); }
    void append(qint64 elapsed, double value, bool finished=false)
    {
        m_samples.emplace_back(elapsed,std::isfinite(value)?std::max(0.0,value):0.0);
        while (m_samples.size()>1 && (elapsed-m_samples.front().first>1800000 || m_samples.size()>1801))
            m_samples.pop_front();
        m_finished=finished;
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        double ceiling=1.0;
        for (const auto& sample:m_samples) ceiling=std::max(ceiling,sample.second);
        const QString upper=FormatMiningHashrate(ceiling);
        const QFontMetrics metrics(painter.font());
        const int label_width=std::max(metrics.horizontalAdvance(upper),metrics.horizontalAdvance(QStringLiteral("0")))+8;
        const int label_height=metrics.height()+4;
        const QRectF plot=QRectF(rect()).adjusted(label_width+4,label_height/2.0,-8,-label_height*1.5);
        if (plot.width()<=0 || plot.height()<=0) return;
        painter.setPen(palette().color(QPalette::Mid));
        painter.drawLine(plot.bottomLeft(),plot.bottomRight());
        painter.drawLine(plot.topLeft(),plot.bottomLeft());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(QRectF(0,0,label_width,label_height),Qt::AlignRight|Qt::AlignVCenter,upper);
        painter.drawText(QRectF(0,plot.bottom()-label_height/2.0,label_width,label_height),Qt::AlignRight|Qt::AlignVCenter,QStringLiteral("0"));
        const qint64 end=m_samples.empty()?0:m_samples.back().first;
        const qint64 begin=std::max<qint64>(0,end-1800000);
        const qint64 span=std::max<qint64>(1,end-begin);
        const QString start_label=begin==0?tr("Session start"):tr("30 min earlier");
        const QString end_label=m_finished?tr("Session end"):tr("Now");
        const QRectF time_labels(plot.left(),plot.bottom()+2,plot.width(),label_height);
        if (metrics.horizontalAdvance(start_label)+metrics.horizontalAdvance(end_label)+8<=plot.width()) {
            painter.drawText(time_labels,Qt::AlignLeft|Qt::AlignVCenter,start_label);
        }
        if (metrics.horizontalAdvance(end_label)<=plot.width()) {
            painter.drawText(time_labels,Qt::AlignRight|Qt::AlignVCenter,end_label);
        }
        QPainterPath line;
        const auto count=m_samples.size();
        for (size_t i=0;i<count;++i) {
            const QPointF point(plot.left()+plot.width()*double(m_samples[i].first-begin)/double(span),
                plot.bottom()-plot.height()*m_samples[i].second/ceiling);
            if (i==0) line.moveTo(point); else line.lineTo(point);
        }
        painter.setPen(QPen(palette().color(QPalette::Highlight),2));
        painter.drawPath(line);
        if (count==1) painter.drawPoint(line.currentPosition());
    }
};

CpuMiningPage::CpuMiningPage(interfaces::Node& node,std::function<WalletModel*()> wallet,QWidget* parent,std::function<QString(WalletModel*)> display_name)
    : QWidget(parent),m_node(node),m_wallet(std::move(wallet)),m_display_name(std::move(display_name))
{
    auto* layout=new QVBoxLayout(this);
    auto* title=new QLabel(tr("CPU Mining"),this);
    auto font=title->font();
    font.setBold(true);
    if (font.pointSize()>0) font.setPointSize(font.pointSize()+3);
    title->setFont(font);
    layout->addWidget(title);
    auto* note=new QLabel(Params().GetChainType()==ChainType::MAIN
        ?tr("Mainnet mining requires explicit startup permission, a synchronised node and connected peers. Mining uses electricity and generates heat. Rewards are not guaranteed.")
        :tr("Regtest mining only. Test rewards have no monetary value. Mining is off until you choose Start."),this);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* columns=new QHBoxLayout;
    auto* session_box=new QGroupBox(tr("Mining session"),this);
    auto* form=new QFormLayout(session_box);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* network_box=new QGroupBox(tr("Network and rewards"),this);
    auto* network=new QFormLayout(network_box);
    columns->addWidget(session_box,1);
    columns->addWidget(network_box,1);
    layout->addLayout(columns);
    auto value=[this](QFormLayout* owner,const QString& name,const QString& initial) {
        auto* label=new QLabel(initial,this);
        label->setTextFormat(Qt::PlainText);
        owner->addRow(name,label);
        return label;
    };
    m_status=value(form,tr("Status:"),tr("Stopped"));
    m_status->setObjectName("cpuMiningStatus");
    m_status->setWordWrap(true);
    m_algorithm=value(form,tr("Algorithm:"),tr("Automatic"));
    m_threads=new QSpinBox(this);
    m_threads->setObjectName("cpuMiningWorkers");
    m_threads->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    m_threads->setMinimumHeight(m_threads->sizeHint().height());
    const auto cpus=std::max(1u,std::thread::hardware_concurrency());
    m_threads->setRange(1,static_cast<int>(std::min(16u,cpus)));
    m_threads->setValue(static_cast<int>(std::max(1u,std::min(4u,cpus/4))));
    m_threads->setSuffix(tr(" / %1").arg(cpus));
    form->addRow(tr("CPU workers:"),m_threads);
    m_reward_wallet=value(form,tr("Reward wallet:"),tr("No wallet loaded"));
    m_duration=value(form,tr("Session time:"),QStringLiteral("00:00:00"));
    m_hashrate=value(form,tr("Current hash rate:"),tr("0.0 H/s"));
    m_hashrate->setToolTip(tr("Approximate rolling five-second hash rate. Zero when stopped or waiting."));
    m_average=value(form,tr("Average hash rate:"),tr("0.0 H/s"));
    m_height=value(network,tr("Block height:"),tr("Unavailable"));
    m_difficulty=value(network,tr("Next work difficulty:"),tr("Unavailable"));
    m_subsidy=value(network,tr("Next miner subsidy:"),tr("Unavailable"));
    m_subsidy->setToolTip(tr("Public miner subsidy if the next block is proof of work, excluding transaction fees and development allocation. Based on the current local tip."));
    m_blocks=value(network,tr("Accepted blocks:"),QStringLiteral("0"));
    m_blocks->setObjectName("cpuMiningAccepted");
    m_rejected=value(network,tr("Rejected blocks:"),QStringLiteral("0"));
    m_rewards=value(network,tr("Session rewards:"),BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,0));
    m_rewards->setToolTip(tr("Public miner reward at local acceptance, including the miner's share of fees and excluding the development output. Historical session total; not adjusted for reorganisations or a spendable balance."));
    auto* chart_box=new QGroupBox(tr("Hash rate history"),this);
    chart_box->setToolTip(tr("Rolling hash rates sampled during the mining session."));
    auto* chart_layout=new QVBoxLayout(chart_box);
    chart_layout->setContentsMargins(4,4,4,4);
    m_chart=new MiningHashrateChart(chart_box);
    chart_layout->addWidget(m_chart);
    layout->addWidget(chart_box,1);
    m_start=new QPushButton(tr("Start Mining"),this);
    m_stop=new QPushButton(tr("Stop Mining"),this);
    m_start->setObjectName("cpuMiningStart");
    m_stop->setObjectName("cpuMiningStop");
    auto* advanced=new QPushButton(tr("Advanced"),this);
    auto* actions=new QHBoxLayout;
    actions->addWidget(m_start,1);
    actions->addWidget(m_stop,1);
    actions->addWidget(advanced);
    layout->addLayout(actions);
    auto* details=new QDialog(this);
    details->setWindowTitle(tr("Mining diagnostics"));
    auto* details_layout=new QVBoxLayout(details);
    m_details=new QLabel(tr("No mining session yet."),details);
    m_details->setTextFormat(Qt::PlainText);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    details_layout->addWidget(m_details);
    auto* close=new QDialogButtonBox(QDialogButtonBox::Close,details);
    details_layout->addWidget(close);
    connect(close,&QDialogButtonBox::rejected,details,&QDialog::hide);
    connect(advanced,&QPushButton::clicked,details,&QDialog::show);
    connect(m_start,&QPushButton::clicked,this,&CpuMiningPage::startMining);
    connect(m_stop,&QPushButton::clicked,this,&CpuMiningPage::requestStop);
    m_sample_clock.start();
    auto* timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,&CpuMiningPage::refresh);
    timer->start(250);
    refresh();
}
CpuMiningPage::~CpuMiningPage()=default;

void CpuMiningPage::startMining()
{
    if(m_session || !xnuva::gui::miningEnabled()) return;
    try {
        auto* model=m_wallet();
        if(!model || !m_node.context() || m_node.shutdownRequested() ||
            !node::CpuMiningReady(*m_node.context()) ||
            model->wallet().privateKeysDisabled() || model->wallet().hasExternalSigner()) {
            m_status->setText(tr("Mining unavailable for this network or wallet."));
            return;
        }
        auto destination=model->wallet().getNewDestination(model->wallet().getDefaultAddressType(),"CPU mining reward");
        if(!destination) {
            m_status->setText(tr("Cannot create a reward address. Check your wallet."));
            return;
        }
        m_reward_wallet_name=m_display_name?m_display_name(model):model->getDisplayName();
        m_session=std::make_unique<node::CpuMiningSession>(*m_node.context(),
            GetScriptForDestination(*destination),static_cast<unsigned>(m_threads->value()));
        m_elapsed.start();
        m_stop_elapsed.invalidate();
        m_sample_clock.restart();
        m_peak=0;
        m_chart->clear();
        m_chart->append(0,0.0);
        m_status->setText(tr("Preparing mining dataset..."));
        qInfo("Uminta CPU mining: start control accepted");
    } catch(const std::exception&) {
        m_status->setText(tr("Unable to start mining safely."));
    }
    refresh();
}
void CpuMiningPage::requestStop()
{
    if(!m_session) return;
    try {
        if (!m_stop_elapsed.isValid()) m_stop_elapsed.start();
        m_session->requestStop();
        qInfo("Uminta CPU mining: stop requested");
        m_status->setText(tr("Stopping safely..."));
    } catch(const std::exception&) {
        // A failure to allocate a stop thread must not leave mining running.
        m_session.reset();
        m_status->setText(tr("Stopped"));
        m_hashrate->setText(tr("0.0 H/s"));
    }
    refresh();
}
void CpuMiningPage::refresh()
{
    bool stopping=false;
    const bool sample=m_sample_clock.elapsed()>=1000;
    if (sample) m_sample_clock.restart();
    if(m_session) {
        auto status=m_session->status();
        stopping=status.stopping;
        if(stopping && !status.finished) m_status->setText(tr("Stopping safely..."));
        else if(status.state=="Preparing") m_status->setText(tr("Preparing mining dataset..."));
        else if(status.state=="Mining") m_status->setText(tr("Mining"));
        else if(status.state=="Waiting") m_status->setText(tr("Waiting for eligible work"));
        else if(status.state=="Mining error") m_status->setText(tr("Mining stopped due to an error."));
        else m_status->setText(tr("Stopped"));
        m_algorithm->setText(status.algorithm.empty()?tr("Automatic"):QString::fromStdString(status.algorithm));
        m_hashrate->setText(FormatMiningHashrate(status.finished?0.0:status.hashes_per_second));
        m_blocks->setText(QString::number(static_cast<qulonglong>(status.accepted)));
        m_rejected->setText(QString::number(static_cast<qulonglong>(status.rejected)));
        m_rewards->setText(BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,status.accepted_rewards));
        const qint64 elapsed=m_elapsed.isValid()?m_elapsed.elapsed():0;
        const qint64 seconds=elapsed/1000;
        m_duration->setText(QStringLiteral("%1:%2:%3").arg(seconds/3600,2,10,QLatin1Char('0'))
            .arg(seconds/60%60,2,10,QLatin1Char('0')).arg(seconds%60,2,10,QLatin1Char('0')));
        const double average=elapsed>0?1000.0*double(status.hashes)/double(elapsed):0.0;
        m_average->setText(FormatMiningHashrate(average));
        m_peak=std::max(m_peak,status.hashes_per_second);
        m_details->setText(tr("Total hashes: %1\nPeak rolling rate: %2\nStale submissions: %3\nNetwork hash rate: Unavailable\nStop elapsed: %4")
            .arg(static_cast<qulonglong>(status.hashes)).arg(FormatMiningHashrate(m_peak))
            .arg(static_cast<qulonglong>(status.stale))
            .arg(m_stop_elapsed.isValid()?tr("%1 s").arg(m_stop_elapsed.elapsed()/1000.0,0,'f',1):tr("Not requested")));
        if(sample || status.finished) m_chart->append(elapsed,status.finished?0.0:status.hashes_per_second,status.finished);
        if(status.finished) {
            qInfo("Uminta CPU mining: session ended; accepted=%llu hashes=%llu",
                static_cast<unsigned long long>(status.accepted),static_cast<unsigned long long>(status.hashes));
            m_session.reset();
        }
    }
    const bool active=bool(m_session);
    const bool node_ready=m_node.context() && !m_node.shutdownRequested();
    if (sample || !node_ready) {
        const auto network=node_ready?node::GetCpuMiningNetworkStatus(*m_node.context()):std::nullopt;
        if (network) {
            if (!active) m_algorithm->setText(QString::fromStdString(network->algorithm));
            m_height->setText(QString::number(network->height));
            m_difficulty->setText(QString::number(network->difficulty,'g',6));
            m_subsidy->setText(BitcoinUnits::formatWithUnit(BitcoinUnit::BTC,network->next_subsidy));
        } else {
            m_height->setText(tr("Unavailable"));
            m_difficulty->setText(tr("Unavailable"));
            m_subsidy->setText(tr("Unavailable"));
        }
    }
    auto* wallet=node_ready?m_wallet():nullptr;
    m_reward_wallet->setText(active?m_reward_wallet_name:(wallet?(m_display_name?m_display_name(wallet):wallet->getDisplayName()):tr("No wallet loaded")));
    const bool ready=!active && wallet && !wallet->wallet().privateKeysDisabled() &&
        !wallet->wallet().hasExternalSigner() && node::CpuMiningReady(*m_node.context());
    m_start->setEnabled(ready && xnuva::gui::miningEnabled());
    m_threads->setEnabled(!active);
    m_stop->setEnabled(active && !stopping);
    Q_EMIT activityChanged(active,active && stopping);
}
