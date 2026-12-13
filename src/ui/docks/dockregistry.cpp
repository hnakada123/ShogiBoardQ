/// @file dockregistry.cpp
/// @brief メインウィンドウのドックの表と、作成・配置・保存の実装

#include "dockregistry.h"

#include "dialogutils.h"
#include "docksettings.h"

#include <QAction>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDockWidget>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStyle>
#include <QToolButton>
#include <QWindow>

using DockId = DockRegistry::DockId;

namespace {
/// 浮動時も、本体と同じ通常のウィンドウとして前後を切り替えられ、
/// 浮動時専用のタイトルバーに個別の「ドックを固定」チェックボックスを表示するドック。
class DockWidget : public QDockWidget
{
public:
    DockWidget(const QString& title, QWidget* parent)
        : QDockWidget(title, parent)
    {
        connect(this, &QDockWidget::topLevelChanged, this, &DockWidget::onTopLevelChanged);
        connect(this, &QDockWidget::featuresChanged, this, &DockWidget::syncFloatingTitleBar);
        connect(this, &QDockWidget::windowTitleChanged, this, &DockWidget::syncFloatingTitleText);
    }

    QCheckBox* lockCheckBox()
    {
        ensureFloatingTitleBarCreated();
        return m_lockCheckBox;
    }

    void setVisible(bool visible) override
    {
        // Qt は切り離し・レイアウト復元のたびに Qt::Tool を設定する。
        // topLevelChanged だけでは、浮動状態を再適用した場合を拾えないので、表示のたびに直す。
        // QWidget の親は残るので、本体による所有・再ドッキング・レイアウト保存は従来どおり行える。
        if (visible && isFloating()) {
            attachFloatingTitleBar();
            DialogUtils::makeIndependentWindow(this);
        }
        QDockWidget::setVisible(visible);
    }

protected:
    bool event(QEvent* event) override
    {
        const bool lockedFloating = isFloating() && !features().testFlag(QDockWidget::DockWidgetMovable);
        if (!lockedFloating) {
            m_fallbackDragging = false;
            return QDockWidget::event(event);
        }

        // 固定中の浮動ドックは QDockWidget 内部のドラッグ（initDrag → Wayland QDrag → hover → revert）
        // およびダブルクリックによる再結合を通さず、タイトルバーの左ドラッグは通常のウィンドウ移動
        // （startSystemMove、未対応環境では直接 move）として扱う。
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (mouseEvent->button() == Qt::LeftButton
                && titleBarRect().contains(mouseEvent->position().toPoint())) {
                if (QWindow* handle = windowHandle(); handle && handle->startSystemMove()) {
                    m_fallbackDragging = false;
                } else {
                    m_fallbackDragging = true;
                    m_fallbackDragOffset = mouseEvent->globalPosition().toPoint() - pos();
                }
                mouseEvent->accept();
                return true;
            }
            return QWidget::event(event);
        }
        case QEvent::MouseMove:
            if (m_fallbackDragging) {
                auto* mouseEvent = static_cast<QMouseEvent*>(event);
                if (!mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                    m_fallbackDragging = false;
                } else {
                    move(mouseEvent->globalPosition().toPoint() - m_fallbackDragOffset);
                    mouseEvent->accept();
                    return true;
                }
            }
            break;
        case QEvent::MouseButtonRelease:
            if (m_fallbackDragging) {
                m_fallbackDragging = false;
                event->accept();
                return true;
            }
            break;
        case QEvent::Hide:
        case QEvent::WindowDeactivate:
            m_fallbackDragging = false;
            break;
        case QEvent::MouseButtonDblClick:
        case QEvent::NonClientAreaMouseButtonPress:
        case QEvent::NonClientAreaMouseButtonDblClick:
            m_fallbackDragging = false;
            return QWidget::event(event);
        default:
            break;
        }
        return QDockWidget::event(event);
    }

private:
    void ensureFloatingTitleBarCreated()
    {
        if (m_floatingTitleBar) return;

        m_floatingTitleBar = new QWidget(this);
        m_floatingTitleBar->setObjectName(QStringLiteral("FloatingDockTitleBar"));
        m_floatingTitleBar->setAttribute(Qt::WA_StyledBackground, true);
        m_floatingTitleBar->setStyleSheet(QStringLiteral(
            "#FloatingDockTitleBar { background-color: #edf0f3; }"));

        auto* layout = new QHBoxLayout(m_floatingTitleBar);
        layout->setContentsMargins(8, 4, 6, 4);
        layout->setSpacing(6);

        m_titleLabel = new QLabel(windowTitle(), m_floatingTitleBar);
        m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        layout->addWidget(m_titleLabel, 1);

        m_lockCheckBox = new QCheckBox(DockRegistry::tr("ドックを固定"), m_floatingTitleBar);
        m_lockCheckBox->setObjectName(QStringLiteral("dockLockCheckBox"));
        m_lockCheckBox->setFocusPolicy(Qt::NoFocus);
        layout->addWidget(m_lockCheckBox);

        m_floatButton = new QToolButton(m_floatingTitleBar);
        m_floatButton->setObjectName(QStringLiteral("dockFloatButton"));
        m_floatButton->setAutoRaise(true);
        m_floatButton->setFocusPolicy(Qt::NoFocus);
        m_floatButton->setIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton, nullptr, m_floatButton));
        m_floatButton->setIconSize(QSize(14, 14));
        // 固定時にボタンを非表示にしても幅を保持し、「ドックを固定」チェックボックスが左右に揺れないようにする
        QSizePolicy floatButtonPolicy = m_floatButton->sizePolicy();
        floatButtonPolicy.setRetainSizeWhenHidden(true);
        m_floatButton->setSizePolicy(floatButtonPolicy);
        connect(m_floatButton, &QAbstractButton::clicked, this, &DockWidget::redockToMainWindow);
        layout->addWidget(m_floatButton);

        m_closeButton = new QToolButton(m_floatingTitleBar);
        m_closeButton->setObjectName(QStringLiteral("dockCloseButton"));
        m_closeButton->setAutoRaise(true);
        m_closeButton->setFocusPolicy(Qt::NoFocus);
        m_closeButton->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton, nullptr, m_closeButton));
        m_closeButton->setIconSize(QSize(14, 14));
        connect(m_closeButton, &QAbstractButton::clicked, this, &QWidget::close);
        layout->addWidget(m_closeButton);

        m_floatingTitleBar->hide();
        syncFloatingTitleBar(features());
    }

    void attachFloatingTitleBar()
    {
        ensureFloatingTitleBarCreated();
        syncFloatingTitleBar(features());
        if (titleBarWidget() != m_floatingTitleBar) {
            m_floatingTitleBar->show();
            setTitleBarWidget(m_floatingTitleBar);
        }
    }

    void detachFloatingTitleBar()
    {
        if (m_floatingTitleBar && titleBarWidget() == m_floatingTitleBar) {
            setTitleBarWidget(nullptr);
            m_floatingTitleBar->hide();
        }
    }

    void onTopLevelChanged(bool floating)
    {
        if (floating) {
            attachFloatingTitleBar();
        } else {
            detachFloatingTitleBar();
        }
    }

    void redockToMainWindow()
    {
        setFloating(false);
    }

    void syncFloatingTitleText(const QString& title)
    {
        if (m_titleLabel) m_titleLabel->setText(title);
    }

    void syncFloatingTitleBar(QDockWidget::DockWidgetFeatures currentFeatures)
    {
        if (!m_floatingTitleBar) return;
        const bool locked = !currentFeatures.testFlag(QDockWidget::DockWidgetMovable);
        if (m_lockCheckBox && m_lockCheckBox->isChecked() != locked) {
            const QSignalBlocker blocker(m_lockCheckBox);
            m_lockCheckBox->setChecked(locked);
        }
        if (m_floatButton) {
            m_floatButton->setVisible(currentFeatures.testFlag(QDockWidget::DockWidgetFloatable));
        }
        if (m_closeButton) {
            m_closeButton->setVisible(currentFeatures.testFlag(QDockWidget::DockWidgetClosable));
        }
    }

    QRect titleBarRect() const
    {
        if (QWidget* custom = titleBarWidget(); custom && custom->isVisible()) {
            return custom->geometry();
        }
        const QWidget* content = widget();
        if (!content) return rect();
        const QRect contentGeom = content->geometry();
        if (features().testFlag(QDockWidget::DockWidgetVerticalTitleBar)) {
            return QRect(0, 0, qMax(0, contentGeom.left()), height());
        }
        return QRect(0, 0, width(), qMax(0, contentGeom.top()));
    }

    QWidget* m_floatingTitleBar = nullptr;
    QLabel* m_titleLabel = nullptr;
    QCheckBox* m_lockCheckBox = nullptr;
    QToolButton* m_floatButton = nullptr;
    QToolButton* m_closeButton = nullptr;
    bool m_fallbackDragging = false;
    QPoint m_fallbackDragOffset;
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
         true, true, 0, 350, "RecordPaneDock"},
        {DockId::GameInfo, "GameInfoDock", QT_TRANSLATE_NOOP("DockRegistry", "対局情報"), kBottom,
         true, false, 100, 0, "GameInfoDock"},
        {DockId::Thinking, "ThinkingDock", QT_TRANSLATE_NOOP("DockRegistry", "思考"), kBottom,
         true, true, 100, 0, "ThinkingDock"},
        {DockId::Consideration, "ConsiderationDock", QT_TRANSLATE_NOOP("DockRegistry", "検討"), kBottom,
         true, false, 100, 0, "ConsiderationDock"},
        {DockId::UsiLog, "UsiLogDock", QT_TRANSLATE_NOOP("DockRegistry", "USI通信ログ"), kBottom,
         true, false, 100, 0, "UsiLogDock"},
        {DockId::CsaLog, "CsaLogDock", QT_TRANSLATE_NOOP("DockRegistry", "CSA通信ログ"), kBottom,
         true, false, 100, 0, "CsaLogDock"},
        {DockId::Comment, "CommentDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜コメント"), kBottom,
         true, false, 100, 0, "CommentDock"},
        {DockId::BranchTree, "BranchTreeDock", QT_TRANSLATE_NOOP("DockRegistry", "分岐ツリー"), kBottom,
         true, false, 100, 0, "BranchTreeDock"},
        {DockId::EvalChart, "EvalChartDock", QT_TRANSLATE_NOOP("DockRegistry", "評価値グラフ"), kBottom,
         true, false, 0, 0, "EvalChartDock"},
        {DockId::Menu, "MenuWindowDock", QT_TRANSLATE_NOOP("DockRegistry", "メニュー"), kRight,
         false, false, 0, 0, "MenuWindowDock"},
        // 定跡ウィンドウは1手ごとに表と局面のラベルが変わる
        {DockId::Joseki, "JosekiWindowDock", QT_TRANSLATE_NOOP("DockRegistry", "定跡"), kBottom,
         false, false, 0, 0, "JosekiWindowDock"},
        // 定跡ツリー（独立ドック。初期は非表示、前面に出ている間だけ非同期更新）
        {DockId::JosekiTree, "JosekiTreeDock", QT_TRANSLATE_NOOP("DockRegistry", "定跡ツリー"), kBottom,
         false, false, 120, 0, "JosekiTreeDock"},
        // 棋譜解析の結果は1局面ごとに表・進み具合・状況の文が変わる
        {DockId::AnalysisResults, "AnalysisResultsDock", QT_TRANSLATE_NOOP("DockRegistry", "棋譜解析"), kBottom,
         false, false, 0, 0, "KifuAnalysisResultsDock"},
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
        auto* dock = new DockWidget(dockTitle, m_window);
        dock->setObjectName(QString::fromLatin1(entry.objectName));
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable
                          | QDockWidget::DockWidgetClosable);
        dock->setAllowedAreas(Qt::AllDockWidgetAreas);
        // タイトルバーの高さと色を設定（ドラッグ領域を認識しやすくする）
        dock->setStyleSheet(QStringLiteral("QDockWidget::title { padding: 6px 8px; background-color: #edf0f3; }"));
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
        connect(dock->lockCheckBox(), &QCheckBox::toggled, this, &DockRegistry::onDockLockCheckBoxToggled);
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

void DockRegistry::onDockLockCheckBoxToggled(bool locked)
{
    auto* checkBox = qobject_cast<QWidget*>(sender());
    for (QWidget* w = checkBox ? checkBox->parentWidget() : nullptr; w; w = w->parentWidget()) {
        if (auto* dock = qobject_cast<QDockWidget*>(w)) {
            emit dockLockRequested(dock, locked);
            return;
        }
    }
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
        state.locked = !dock->features().testFlag(QDockWidget::DockWidgetMovable);
        DockSettings::setDockState(QString::fromLatin1(entry.settingsGroup), state);
    }
}
