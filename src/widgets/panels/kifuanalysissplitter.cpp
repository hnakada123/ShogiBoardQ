/// @file kifuanalysissplitter.cpp
/// @brief 棋譜解析の結果の表と、選んだ手の説明の間の境目の実装

#include "kifuanalysissplitter.h"

#include "analysissettings.h"
#include "kifuanalysisdetailview.h"

#include <QHeaderView>
#include <QScrollArea>
#include <QTableView>
#include <QTimer>

KifuAnalysisSplitter::KifuAnalysisSplitter(QTableView* table, KifuAnalysisDetailView* detail, QWidget* parent)
    : QSplitter(Qt::Vertical, parent)
    , m_table(table)
    , m_detail(detail)
{
    // 説明は、高さが足りなければスクロールする（親を付けて作ると、その場で表より先に並ぶので、addWidget で渡す）
    auto* detailArea = new QScrollArea;
    detailArea->setObjectName(QStringLiteral("analysisDetailArea"));
    detailArea->setFrameShape(QFrame::NoFrame);
    detailArea->setWidgetResizable(true);
    detailArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    detailArea->setBackgroundRole(QPalette::Window);
    detailArea->viewport()->setBackgroundRole(QPalette::Window);
    detailArea->setWidget(detail);
    detailArea->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);

    setObjectName(QStringLiteral("analysisResultsSplitter"));
    setChildrenCollapsible(true);
    addWidget(table);
    addWidget(detailArea);
    setCollapsible(0, false);
    setStretchFactor(0, 1);
    setStretchFactor(1, 0);
    if (const QByteArray state = AnalysisSettings::kifuAnalysisSplitterState(); !state.isEmpty())
        m_auto = !restoreState(state);
    connect(this, &QSplitter::splitterMoved, this, &KifuAnalysisSplitter::onMoved);
}

void KifuAnalysisSplitter::resizeEvent(QResizeEvent* event)
{
    scheduleFit();
    QSplitter::resizeEvent(event);
}

void KifuAnalysisSplitter::onMoved()
{
    // 利用者が境目を決めたら、それを保存して以後は自分で配分しない
    m_auto = false;
    AnalysisSettings::kifuAnalysisSplitterState.set(saveState());
}

void KifuAnalysisSplitter::scheduleFit()
{
    if (!m_auto || m_fitPending) return;
    m_fitPending = true;
    // 境目の配分は、領域の大きさが決まってから（大きさの変更を処理し終えた後）に決める
    QTimer::singleShot(0, this, &KifuAnalysisSplitter::fit);
}

void KifuAnalysisSplitter::fit()
{
    m_fitPending = false;
    if (!m_auto) return;
    const int total = height() - handleWidth();
    if (total <= 0) return;
    // 表に見出しと数行が入るなら、説明に要る高さを渡す。入らなければ説明を畳む（境目を動かせば出せる）
    const int tableRoom = m_table->horizontalHeader()->sizeHint().height()
        + 4 * m_table->verticalHeader()->defaultSectionSize();
    const int detail = m_detail->sizeHint().height();
    const QList<int> wanted = total - detail >= tableRoom ? QList<int>{total - detail, detail} : QList<int>{total, 0};
    if (sizes() != wanted) setSizes(wanted);
}
