/// @file dockregistry.cpp
/// @brief メインウィンドウのドックの表と、作成・配置・保存の実装

#include "dockregistry.h"
#include "themecolors.h"

#include "docksettings.h"
#include "floatingdockwidget.h"

#include <QAction>
#include <QCoreApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QMenu>

using DockId = DockRegistry::DockId;

namespace {
constexpr Qt::DockWidgetArea kRight = Qt::RightDockWidgetArea;
constexpr Qt::DockWidgetArea kBottom = Qt::BottomDockWidgetArea;

std::size_t indexOf(DockId id)
{
    return static_cast<std::size_t>(id);
}
} // namespace

const std::array<DockRegistry::DockSpec, DockRegistry::kDockCount>& DockRegistry::specs()
{
    // 右: 棋譜（メニューと棋譜解析は棋譜のタブに重ねて非表示）。下: 対局情報から定跡ツリーまでを1つのタブにまとめる。
    // 思考・ログなど頻繁に更新する下段のパネルは、描き直しをドックのタイトルとウィンドウまで広げない
    static const std::array<DockSpec, kDockCount> table = {{
        {DockId::Record, "RecordPaneDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜"), kRight,
         true, true, 0, 640, "RecordPaneDock", true},
        {DockId::GameInfo, "GameInfoDock", QT_TRANSLATE_NOOP("DockRegistry", "対局情報"), kBottom,
         true, false, 100, 0, "GameInfoDock", true},
        {DockId::Thinking, "ThinkingDock", QT_TRANSLATE_NOOP("DockRegistry", "思考"), kBottom,
         true, true, 100, 0, "ThinkingDock", false},
        {DockId::Consideration, "ConsiderationDock", QT_TRANSLATE_NOOP("DockRegistry", "検討"), kBottom,
         true, false, 100, 0, "ConsiderationDock", false},
        {DockId::UsiLog, "UsiLogDock", QT_TRANSLATE_NOOP("DockRegistry", "USI通信ログ"), kBottom,
         true, false, 100, 0, "UsiLogDock", false},
        {DockId::CsaLog, "CsaLogDock", QT_TRANSLATE_NOOP("DockRegistry", "CSA通信ログ"), kBottom,
         true, false, 100, 0, "CsaLogDock", false},
        {DockId::Comment, "CommentDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜コメント"), kBottom,
         true, false, 100, 0, "CommentDock", true},
        {DockId::BranchTree, "BranchTreeDock", QT_TRANSLATE_NOOP("DockRegistry", "分岐ツリー"), kBottom,
         true, false, 100, 0, "BranchTreeDock", true},
        {DockId::EvalChart, "EvalChartDock", QT_TRANSLATE_NOOP("DockRegistry", "評価値グラフ"), kBottom,
         true, false, 0, 0, "EvalChartDock", false},
        {DockId::Menu, "MenuWindowDock", QT_TRANSLATE_NOOP("DockRegistry", "メニュー"), kRight,
         false, false, 0, 0, "MenuWindowDock", true},
        // 定跡ウィンドウは1手ごとに表と局面のラベルが変わる
        {DockId::Joseki, "JosekiWindowDock", QT_TRANSLATE_NOOP("DockRegistry", "定跡"), kBottom,
         false, false, 0, 0, "JosekiWindowDock", false},
        // 定跡ツリー（独立ドック。初期は非表示、前面に出ている間だけ非同期更新）
        {DockId::JosekiTree, "JosekiTreeDock", QT_TRANSLATE_NOOP("DockRegistry", "定跡ツリー"), kBottom,
         false, false, 120, 0, "JosekiTreeDock", false},
        // 棋譜解析の結果は1局面ごとに表・進み具合・状況の文が変わる。結果の表は縦に長いので、高さのある右の列に置く
        {DockId::AnalysisResults, "AnalysisResultsDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜解析"), kRight,
         false, false, 0, 0, "KifuAnalysisResultsDock", true},
    }};
    return table;
}

const DockRegistry::DockSpec& DockRegistry::spec(DockId id)
{
    // 表は DockId の順に並べる
    const DockSpec& entry = specs().at(indexOf(id));
    Q_ASSERT(entry.id == id);
    return entry;
}

QString DockRegistry::title(DockId id)
{
    return QCoreApplication::translate("DockRegistry", spec(id).title);
}

DockRegistry::DockRegistry(QMainWindow* window, QMenu* displayMenu, QObject* parent)
    : QObject(parent)
    , m_window(window)
    , m_displayMenu(displayMenu)
{
    Q_ASSERT(m_window);
    m_window->setStyleSheet(m_window->styleSheet() + AppTheme::themed(QStringLiteral(
        "QMainWindow > QTabBar::tab { background: #edf0f3; color: #596571;"
        " border: none; border-bottom: 2px solid transparent; padding: 6px 12px; }"
        "QMainWindow > QTabBar::tab:hover { background: #e7edf3; color: #243b53; }"
        "QMainWindow > QTabBar::tab:selected { background: #ffffff; color: #243b53;"
        " border-bottom-color: #52799c; }")));
}

void DockRegistry::createAll(const Contents& contents)
{
    for (const DockSpec& entry : specs()) {
        QWidget* content = contents.at(indexOf(entry.id));
        if (!content) continue;
        const QString dockTitle = title(entry.id);
        auto* dock = new FloatingDockWidget(dockTitle, m_window);
        dock->setObjectName(QString::fromLatin1(entry.objectName));
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable
                          | QDockWidget::DockWidgetClosable);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        // タイトルバーの高さと色を設定（ドラッグ領域を認識しやすくする）
        dock->setStyleSheet(AppTheme::themed(QStringLiteral("QDockWidget::title { padding: 6px 8px; background-color: #edf0f3; }")));
        dock->setWidget(content);
        if (entry.minimumHeight > 0) {
            dock->setMinimumWidth(0);
            dock->setMinimumHeight(entry.minimumHeight);
        }
        if (m_displayMenu) {
            QAction* toggle = dock->toggleViewAction();
            toggle->setText(dockTitle);
            m_displayMenu->addAction(toggle);
        }
        connect(dock, &FloatingDockWidget::lockToggleRequested, this, &DockRegistry::onDockLockToggleRequested);
        m_docks.at(indexOf(entry.id)) = dock;
    }
    if (QDockWidget* results = dock(DockId::AnalysisResults)) {
        connect(results, &QDockWidget::visibilityChanged, this, &DockRegistry::giveResultsHeight, Qt::QueuedConnection);
    }
    placeAll();
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (!dock) continue;
        const DockSettings::DockState state =
            DockSettings::dockState(QString::fromLatin1(entry.settingsGroup), entry.defaultVisible);
        if (!state.geometry.isEmpty()) dock->restoreGeometry(state.geometry);
        dock->setFloating(state.floating);
        dock->setVisible(state.visible);
    }
    raiseDefaults();
}

QDockWidget* DockRegistry::dock(DockId id) const
{
    return id == DockId::Count ? nullptr : m_docks.at(indexOf(id));
}

QDockWidget* DockRegistry::findByObjectName(const QString& objectName) const
{
    for (const DockSpec& entry : specs()) {
        if (QDockWidget* created = m_docks.at(indexOf(entry.id))) {
            if (created->objectName() == objectName) return created;
        }
    }
    return nullptr;
}

QList<QDockWidget*> DockRegistry::docks() const
{
    QList<QDockWidget*> result;
    for (const DockSpec& entry : specs())
        if (QDockWidget* created = m_docks.at(indexOf(entry.id))) result.append(created);
    return result;
}

QString DockRegistry::settingsGroup(const QDockWidget* dock) const
{
    if (!dock) return {};
    for (const DockSpec& entry : specs()) {
        if (m_docks.at(indexOf(entry.id)) == dock) {
            return QString::fromLatin1(entry.settingsGroup);
        }
    }
    return {};
}

void DockRegistry::onDockLockToggleRequested(bool locked)
{
    if (auto* dock = qobject_cast<QDockWidget*>(sender())) {
        emit dockLockRequested(dock, locked);
    }
}

void DockRegistry::placeAll()
{
    QDockWidget* lastRight = nullptr;
    QDockWidget* lastBottom = nullptr;
    const bool compact = m_arrangement == Arrangement::Compact;
    if (compact) {
        // 右の列を上下に分ける。重ねたドックは分けられない（Qt はタブに足す）ので、重ねる前に分ける
        QDockWidget* upper = dock(DockId::Record);
        QDockWidget* lower = dock(DockId::Thinking);
        if (upper && lower && !upper->isFloating() && !lower->isFloating()) {
            m_window->addDockWidget(kRight, upper);
            m_window->splitDockWidget(upper, lower, Qt::Vertical);
            lastRight = upper;
            lastBottom = lower;
        }
    }
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (!dock || dock->isFloating() || dock == lastRight || dock == lastBottom) continue;
        const bool upperRight = compact ? entry.withRecord : entry.area == kRight;
        QDockWidget*& last = upperRight ? lastRight : lastBottom;
        if (last) {
            m_window->tabifyDockWidget(last, dock);
        } else {
            m_window->addDockWidget(compact ? kRight : entry.area, dock);
        }
        last = dock;
    }
}

void DockRegistry::applyDefaultSizes()
{
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (dock && entry.defaultWidth > 0) m_window->resizeDocks({dock}, {entry.defaultWidth}, Qt::Horizontal);
    }
    if (m_arrangement != Arrangement::Compact) return;
    QDockWidget* upper = dock(DockId::Record);
    QDockWidget* lower = dock(DockId::Thinking);
    if (upper && lower) m_window->resizeDocks({upper, lower}, {1, 1}, Qt::Vertical);
}

void DockRegistry::giveResultsHeight()
{
    constexpr int kUsefulResultsHeight = 380; // まとめ・絞り込みと、表の6〜7行
    QDockWidget* results = dock(DockId::AnalysisResults);
    QDockWidget* lower = dock(DockId::Thinking);
    if (m_arrangement != Arrangement::Compact || !results || !lower || results->isFloating() || lower->isFloating()
        || results->visibleRegion().isEmpty() || results->height() >= kUsefulResultsHeight) {
        return;
    }
    m_window->resizeDocks({results, lower}, {kUsefulResultsHeight, 1}, Qt::Vertical);
}

void DockRegistry::setArrangement(Arrangement arrangement)
{
    if (m_arrangement == arrangement) return;
    m_arrangement = arrangement;
    const QList<QDockWidget*> allDocks = docks();
    QList<QDockWidget*> hidden;
    for (QDockWidget* dock : allDocks) {
        if (dock->isFloating()) continue;
        if (dock->isHidden()) hidden.append(dock);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        m_window->removeDockWidget(dock);
    }
    placeAll();
    for (QDockWidget* dock : allDocks)
        if (!dock->isFloating()) dock->setVisible(!hidden.contains(dock));
    raiseDefaults();
    applyDefaultSizes();
    emit layoutReset();
}

void DockRegistry::raiseDefaults()
{
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (dock && entry.raised) dock->raise();
    }
}

void DockRegistry::resetToDefault()
{
    const QList<QDockWidget*> created = docks();
    // すべてのドックを浮動から戻して外し、表の順に置き直す（固定中のドックも再配置できるよう一時解除）
    for (QDockWidget* dock : created) {
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        dock->setFloating(false);
        m_window->removeDockWidget(dock);
    }
    placeAll();
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (dock) dock->setVisible(entry.defaultVisible);
    }
    raiseDefaults();
    applyDefaultSizes();
    emit layoutReset();
}

void DockRegistry::saveStates() const
{
    for (const DockSpec& entry : specs()) {
        const QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (!dock) continue;
        DockSettings::DockState state;
        state.floating = dock->isFloating();
        state.visible = dock->isVisible();
        state.geometry = dock->saveGeometry();
        DockSettings::setDockState(QString::fromLatin1(entry.settingsGroup), state);
    }
}
