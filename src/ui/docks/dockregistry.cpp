/// @file dockregistry.cpp
/// @brief メインウィンドウのドックの表と、作成・配置・保存の実装

#include "dockregistry.h"

#include "dialogutils.h"
#include "dockdragtracker.h"
#include "docksettings.h"
#include "layoutboundarywidget.h"
#include "opaquebackground.h"

#include <QAction>
#include <QCoreApplication>
#include <QDockWidget>
#include <QEvent>
#include <QMainWindow>
#include <QMenu>
#include <QPalette>

using DockId = DockRegistry::DockId;

namespace {
/// 浮動時も、本体と同じ通常のウィンドウとして前後を切り替えられるドック。
class DockWidget : public QDockWidget
{
public:
    DockWidget(const QString& title, QWidget* parent, DockDragTracker* dragTracker)
        : QDockWidget(title, parent)
        , m_dragTracker(dragTracker)
    {
    }

    void setVisible(bool visible) override
    {
        // Qt は切り離し・レイアウト復元のたびに Qt::Tool を設定する。
        // topLevelChanged だけでは、浮動状態を再適用した場合を拾えないので、表示のたびに直す。
        // QWidget の親は残るので、本体による所有・再ドッキング・レイアウト保存は従来どおり行える。
        if (visible && isFloating()) DialogUtils::makeIndependentWindow(this);
        QDockWidget::setVisible(visible);
    }

protected:
    // ウィンドウが前面になる・後ろに回ると、Qt はタイトルの範囲を描き直す（ダイアログを開く・閉じるたびに、
    // 見えているドックの全部で起きる）。収まっているドックのタイトルは文字だけで、前面と後ろでパレットが
    // 同じなら見た目は変わらないので、描き直しを頼ませない（Qt の処理は描き直しを頼むだけ）
    bool event(QEvent* event) override
    {
        const QEvent::Type type = event->type();
        if ((type == QEvent::WindowActivate || type == QEvent::WindowDeactivate) && !isFloating()
            && palette().isEqual(QPalette::Active, QPalette::Inactive))
            return QWidget::event(event);
        // タイトルバーをつかんだドラッグの始まりと終わりを知らせる（QDockWidget は知らせない）
        // （浮動のドックのタイトルバーを OS が描く Windows・macOS では、ウィンドウの枠のマウスのイベントで届く）
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease
            && type != QEvent::NonClientAreaMouseButtonPress && type != QEvent::NonClientAreaMouseMove
            && type != QEvent::NonClientAreaMouseButtonRelease)
            return QDockWidget::event(event);
        m_dragTracker->beforeEvent(this, event);
        const bool handled = QDockWidget::event(event);
        m_dragTracker->afterEvent(this, event);
        return handled;
    }

private:
    DockDragTracker* const m_dragTracker;
};

constexpr Qt::DockWidgetArea kRight = Qt::RightDockWidgetArea;
constexpr Qt::DockWidgetArea kBottom = Qt::BottomDockWidgetArea;

std::size_t indexOf(DockId id)
{
    return static_cast<std::size_t>(id);
}
} // namespace

const std::array<DockRegistry::DockSpec, DockRegistry::kDockCount>& DockRegistry::specs()
{
    // 右: 棋譜（メニューは棋譜のタブに重ねて非表示）。下: 対局情報から棋譜解析までを1つのタブにまとめる。
    // 思考・ログなど頻繁に更新する下段のパネルは、描き直しをドックのタイトルとウィンドウまで広げない
    static const std::array<DockSpec, kDockCount> table = {{
        {DockId::Record, "RecordPaneDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜"), kRight,
         true, true, false, true, 0, 350, "RecordPaneDock"},
        {DockId::GameInfo, "GameInfoDock", QT_TRANSLATE_NOOP("DockRegistry", "対局情報"), kBottom,
         true, false, false, true, 100, 0, "GameInfoDock"},
        {DockId::Thinking, "ThinkingDock", QT_TRANSLATE_NOOP("DockRegistry", "思考"), kBottom,
         true, true, true, true, 100, 0, "ThinkingDock"},
        {DockId::Consideration, "ConsiderationDock", QT_TRANSLATE_NOOP("DockRegistry", "検討"), kBottom,
         true, false, true, true, 100, 0, "ConsiderationDock"},
        {DockId::UsiLog, "UsiLogDock", QT_TRANSLATE_NOOP("DockRegistry", "USI通信ログ"), kBottom,
         true, false, false, true, 100, 0, "UsiLogDock"},
        {DockId::CsaLog, "CsaLogDock", QT_TRANSLATE_NOOP("DockRegistry", "CSA通信ログ"), kBottom,
         true, false, false, true, 100, 0, "CsaLogDock"},
        {DockId::Comment, "CommentDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜コメント"), kBottom,
         true, false, false, true, 100, 0, "CommentDock"},
        {DockId::BranchTree, "BranchTreeDock", QT_TRANSLATE_NOOP("DockRegistry", "分岐ツリー"), kBottom,
         true, false, false, true, 100, 0, "BranchTreeDock"},
        {DockId::EvalChart, "EvalChartDock", QT_TRANSLATE_NOOP("DockRegistry", "評価値グラフ"), kBottom,
         true, false, false, false, 0, 0, "EvalChartDock"},
        {DockId::Menu, "MenuWindowDock", QT_TRANSLATE_NOOP("DockRegistry", "メニュー"), kRight,
         false, false, false, false, 0, 0, "MenuWindowDock"},
        // 定跡ウィンドウは1手ごとに表と局面のラベルが変わる
        {DockId::Joseki, "JosekiWindowDock", QT_TRANSLATE_NOOP("DockRegistry", "定跡"), kBottom,
         false, false, true, true, 0, 0, "JosekiWindowDock"},
        // 定跡ツリー（独立ドック。初期は非表示、前面に出ている間だけ非同期更新）
        {DockId::JosekiTree, "JosekiTreeDock", QT_TRANSLATE_NOOP("DockRegistry", "定跡ツリー"), kBottom,
         false, false, true, true, 120, 0, "JosekiTreeDock"},
        // 棋譜解析の結果は1局面ごとに表・進み具合・状況の文が変わる
        {DockId::AnalysisResults, "AnalysisResultsDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜解析"), kBottom,
         false, false, true, true, 0, 0, "KifuAnalysisResultsDock"},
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
    , m_dragTracker(new DockDragTracker(this))
{
    Q_ASSERT(m_window);
    connect(m_dragTracker, &DockDragTracker::dragStarted, this, &DockRegistry::dockDragStarted);
    connect(m_dragTracker, &DockDragTracker::dragFinished, this, &DockRegistry::dockDragFinished);
    m_window->setStyleSheet(m_window->styleSheet() + QStringLiteral(
        "QMainWindow > QTabBar::tab { background: #edf0f3; color: #596571;"
        " border: none; border-bottom: 2px solid transparent; padding: 6px 12px; }"
        "QMainWindow > QTabBar::tab:hover { background: #e7edf3; color: #243b53; }"
        "QMainWindow > QTabBar::tab:selected { background: #ffffff; color: #243b53;"
        " border-bottom-color: #52799c; }"));
}

void DockRegistry::createAll(const Contents& contents)
{
    for (const DockSpec& entry : specs()) {
        QWidget* content = contents.at(indexOf(entry.id));
        if (!content) continue;
        const QString dockTitle = title(entry.id);
        auto* dock = new DockWidget(dockTitle, m_window, m_dragTracker);
        dock->setObjectName(QString::fromLatin1(entry.objectName));
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable
                          | QDockWidget::DockWidgetClosable);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        // タイトルバーの高さと色を設定（ドラッグ領域を認識しやすくする）
        dock->setStyleSheet(QStringLiteral("QDockWidget::title { padding: 6px 8px; background-color: #edf0f3; }"));
        // 中身の大きさが頻繁に変わるドックは、ドックの大きさの条件が変わらない限り、
        // メインウィンドウの配置（すべてのドックのタイトルの大きさの計算を含む）をやり直さない
        dock->setWidget(entry.layoutBoundary ? new LayoutBoundaryWidget(content, dock) : content);
        // 頻繁に更新する中身の描き直しを、ドックのタイトル（Fusion のアイコンの読み込みを含む）と
        // メインウィンドウまで広げない
        if (entry.opaqueContent) OpaqueBackground::keep(content);
        if (entry.minimumHeight > 0) {
            dock->setMinimumWidth(0);
            dock->setMinimumHeight(entry.minimumHeight);
        }
        if (m_displayMenu) {
            QAction* toggle = dock->toggleViewAction();
            toggle->setText(dockTitle);
            m_displayMenu->addAction(toggle);
        }
        m_docks.at(indexOf(entry.id)) = dock;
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

QList<QDockWidget*> DockRegistry::docks() const
{
    QList<QDockWidget*> result;
    for (const DockSpec& entry : specs())
        if (QDockWidget* created = m_docks.at(indexOf(entry.id))) result.append(created);
    return result;
}

void DockRegistry::placeAll()
{
    QDockWidget* lastRight = nullptr;
    QDockWidget* lastBottom = nullptr;
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (!dock) continue;
        QDockWidget*& last = entry.area == kRight ? lastRight : lastBottom;
        if (last) {
            m_window->tabifyDockWidget(last, dock);
        } else {
            m_window->addDockWidget(entry.area, dock);
        }
        last = dock;
    }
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
    // すべてのドックを浮動から戻して外し、表の順に置き直す
    for (QDockWidget* dock : created) {
        dock->setFloating(false);
        m_window->removeDockWidget(dock);
    }
    placeAll();
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (dock) dock->setVisible(entry.defaultVisible);
    }
    raiseDefaults();
    for (const DockSpec& entry : specs()) {
        QDockWidget* dock = m_docks.at(indexOf(entry.id));
        if (dock && entry.defaultWidth > 0) m_window->resizeDocks({dock}, {entry.defaultWidth}, Qt::Horizontal);
    }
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
