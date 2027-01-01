/// @file dialoglayout.cpp
/// @brief ダイアログ・ウィンドウのサイズ復元・フォント適用・標準化・ラベル生成の実装

#include "dialoglayout.h"
#include "apptheme.h"
#include "wrappedlabel.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QSizePolicy>
#include <QUrl>
#include <QWindow>

#include <utility>

namespace DialogUtils {

namespace {

/// 閉じたときに大きさを保存する（ダイアログの子。設定は値コピーで保持する）
class DialogSizeKeeper final : public QObject
{
public:
    DialogSizeKeeper(QDialog* dialog, const Setting<QSize>& setting)
        : QObject(dialog)
        , m_setting(setting)
    {
        setObjectName(QStringLiteral("_sbqDialogSizeKeeper"));
        dialog->installEventFilter(this);
    }

    void setSetting(const Setting<QSize>& setting) { m_setting = setting; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Hide) m_setting.set(static_cast<QWidget*>(watched)->size());
        return QObject::eventFilter(watched, event);
    }

private:
    Setting<QSize> m_setting;
};

bool isExcluded(const QWidget* child, const QList<QWidget*>& excluded)
{
    for (const QWidget* root : excluded) {
        if (root && (child == root || root->isAncestorOf(child))) return true;
    }
    return false;
}

} // namespace

void restoreDialogSize(QWidget* dialog, const QSize& savedSize)
{
    if (savedSize.isValid() && savedSize.width() > 100 && savedSize.height() > 100
        && savedSize.width() >= dialog->minimumWidth() && savedSize.height() >= dialog->minimumHeight()) {
        dialog->resize(savedSize);
    }
}

void rememberDialogSize(QDialog* dialog, const Setting<QSize>& setting)
{
    if (!dialog) return;
    restoreDialogSize(dialog, setting);
    if (auto* existing = dynamic_cast<DialogSizeKeeper*>(
            dialog->findChild<QObject*>(QStringLiteral("_sbqDialogSizeKeeper"), Qt::FindDirectChildrenOnly))) {
        existing->setSetting(setting);
        return;
    }
    new DialogSizeKeeper(dialog, setting);
}

void saveDialogSize(const QWidget* dialog, const std::function<void(const QSize&)>& setter)
{
    setter(dialog->size());
}

void applyFontToAllChildren(QWidget* widget, const QFont& font, const QList<QWidget*>& excluded)
{
    widget->setFont(font);
    const auto children = widget->findChildren<QWidget*>();
    for (QWidget* child : std::as_const(children)) {
        // 別ウィンドウ（子ダイアログなど）には伝えない。ダイアログのボタンから開くメニューは同じ文字で出す
        const QWidget* owner = qobject_cast<QMenu*>(child) ? child->parentWidget() : child;
        if (!owner || owner->window() != widget->window()) continue;
        if (isExcluded(child, excluded)) continue;
        child->setFont(font);
        if (auto* combo = qobject_cast<QComboBox*>(child)) combo->view()->setFont(font);
    }
}

void standardizeDialog(QWidget* dialog)
{
    if (dialog->layout()) {
        dialog->layout()->setContentsMargins(16, 16, 16, 16);
        dialog->layout()->setSpacing(10);
    }
    const auto buttons = dialog->findChildren<QPushButton*>();
    for (auto* button : buttons) {
        if (button->window() != dialog->window()) continue;
        if (button->maximumHeight() >= 32)
            button->setMinimumHeight(qMax(32, button->minimumHeight()));
        if (!AppTheme::hasRole(button) && button->styleSheet().isEmpty())
            AppTheme::setRole(button, AppTheme::Role::SecondaryAction);
    }
    const auto boxes = dialog->findChildren<QDialogButtonBox*>();
    for (auto* box : boxes) {
        if (box->window() != dialog->window()) continue;
        const auto boxButtons = box->buttons();
        for (auto* button : boxButtons) {
            if (box->buttonRole(button) == QDialogButtonBox::AcceptRole
                && (!AppTheme::hasRole(button) || AppTheme::roleOf(button) == AppTheme::Role::SecondaryAction)
                && button->styleSheet().isEmpty())
                AppTheme::setRole(button, AppTheme::Role::PrimaryAction);
        }
    }
}

QLabel* wrappedLabel(const QString& text, QWidget* parent)
{
    return new WrappedLabel(text, parent);
}

QLabel* headingLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    QFont bold;
    bold.setBold(true);
    label->setFont(bold);
    return label;
}

void setWrappedText(QLabel* label, const QString& text)
{
    if (label->text() == text) return;
    label->setText(text);
    label->updateGeometry();
}

void configureCompactCombo(QComboBox* combo, int minContentsLength)
{
    if (!combo) return;
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(minContentsLength);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void showWindow(QWidget* window)
{
    if (!window) return;
    window->show();
    // 表示で予約された描き直し（ウィンドウと中の部品の UpdateLater）を、最初の描画より前に済ませる
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateLater);
}

void makeIndependentWindow(QWidget* window)
{
    if (!window) return;
    // ダイアログ・ツールの型のままだと、親を外しても X11 ではアプリのウィンドウの組の前面に置かれる
    const Qt::WindowFlags flags = (window->windowFlags() & ~Qt::WindowType_Mask) | Qt::Window;
    if (window->windowFlags() != flags) {
        const QRect previousGeometry = window->geometry();
        window->setWindowFlags(flags);
        window->setGeometry(previousGeometry);
    }
    // 親のウィンドウを閉じたとき、開いたままでもアプリの終了を止めない
    window->setAttribute(Qt::WA_QuitOnClose, false);
    // Qt はウィンドウを作るたびに、親のウィンドウを OS の親にする。作った後で外す。
    window->createWinId();
    if (QWindow* handle = window->windowHandle()) handle->setTransientParent(nullptr);
}

void bringToFront(QWidget* window)
{
    if (!window) return;
    // 最小化だけを解き、最大化などほかの状態は変えない。Wayland は最小化をアプリに知らせない（isMinimized が
    // false のまま）が、手前に出す要求で戻る
    if (window->isMinimized()) window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
    showWindow(window);
    window->raise();
    window->activateWindow();
}

QStringList localPaths(const QMimeData* mimeData)
{
    QStringList paths;
    if (!mimeData || !mimeData->hasUrls()) return paths;
    const QList<QUrl> urls = mimeData->urls();
    for (const QUrl& url : urls) {
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    }
    return paths;
}

} // namespace DialogUtils
