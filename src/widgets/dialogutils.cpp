#include "dialogutils.h"
#include "appnotice.h"
#include "appsettings.h"
#include "apptheme.h"
#include "dialogfontscale.h"
#include "wrappedlabel.h"
#include <QAbstractButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QCoreApplication>
#include <QComboBox>
#include <QMenu>
#include <QAbstractItemView>
#include <QMimeData>
#include <QUrl>
#include <QWindow>
#include <utility>

namespace DialogUtils {

void restoreDialogSize(QWidget* dialog, const QSize& savedSize)
{
    if (savedSize.isValid() && savedSize.width() > 100 && savedSize.height() > 100
        && savedSize.width() >= dialog->minimumWidth() && savedSize.height() >= dialog->minimumHeight()) {
        dialog->resize(savedSize);
    }
}

namespace {
/// 閉じたときに大きさを保存する（ダイアログの子。設定は値コピーで保持する）
class DialogSizeKeeper final : public QObject
{
public:
    DialogSizeKeeper(QDialog* dialog, const Setting<QSize>& setting) : QObject(dialog), m_setting(setting)
    {
        dialog->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Hide) m_setting.set(static_cast<QWidget*>(watched)->size());
        return QObject::eventFilter(watched, event);
    }

private:
    Setting<QSize> m_setting;
};
} // namespace

void rememberDialogSize(QDialog* dialog, const Setting<QSize>& setting)
{
    restoreDialogSize(dialog, setting);
    new DialogSizeKeeper(dialog, setting);
}

void saveDialogSize(const QWidget* dialog, const std::function<void(const QSize&)>& setter)
{
    setter(dialog->size());
}

namespace {
bool isExcluded(const QWidget* child, const QList<QWidget*>& excluded)
{
    for (const QWidget* root : excluded) {
        if (root && (child == root || root->isAncestorOf(child))) return true;
    }
    return false;
}
} // namespace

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

void fitButtonBoxes(QWidget* dialog)
{
    if (!dialog) return;
    const auto boxes = dialog->findChildren<QDialogButtonBox*>();
    for (auto* box : boxes) {
        if (box->window() != dialog->window()) continue;
        const auto buttons = box->buttons();
        for (QAbstractButton* button : buttons) {
            const int needed = button->sizeHint().width();
            if (button->minimumWidth() != needed) button->setMinimumWidth(needed);
        }
    }
}

namespace {
/// スクロールの領域の最小の幅を中身の最小の幅に合わせ続ける（fitScrollAreaWidth）。領域の子なので一緒に消える
class ScrollAreaWidthKeeper : public QObject
{
public:
    explicit ScrollAreaWidthKeeper(QScrollArea* area)
        : QObject(area)
        , m_area(area)
    {
        area->viewport()->installEventFilter(this);
        if (area->widget()) area->widget()->installEventFilter(this);
    }

    void fit()
    {
        m_pending = false;
        const QWidget* content = m_area->widget();
        if (!content) return;
        int needed = content->minimumSizeHint().expandedTo(content->minimumSize()).width() + 2 * m_area->frameWidth();
        if (m_area->verticalScrollBarPolicy() != Qt::ScrollBarAlwaysOff)
            needed += m_area->verticalScrollBar()->sizeHint().width();
        // 大きな文字で中身が画面より広くなったら、ウィンドウを画面からはみ出させず、横にスクロールさせる
        QWidget* window = m_area->window();
        if (const QScreen* screen = window->screen()) {
            const int outside = window->width() - m_area->width();   // ウィンドウのうちスクロールの領域の外の幅
            needed = qMin(needed, qMax(0, screen->availableGeometry().width() - outside - kScreenMargin));
        }
        if (m_area->minimumWidth() != needed) {
            m_area->setMinimumWidth(needed);
            if (window->isVisible() && window->layout()) {
                window->layout()->invalidate();
                window->layout()->activate();
                const QSize minHint = window->minimumSizeHint();
                if (window->width() < minHint.width()) {
                    window->resize(minHint.width(), window->height());
                }
            }
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        // 表示するときはスタイルが部品の大きさを決め直すが、配置は知らせを通さずに決まるので、中身の表示でも測る
        const bool changed = event->type() == QEvent::LayoutRequest
            || (event->type() == QEvent::Show && watched == m_area->widget());
        if (changed && !m_pending) {
            m_pending = true;
            QTimer::singleShot(0, this, &ScrollAreaWidthKeeper::fit);
        }
        return QObject::eventFilter(watched, event);
    }

private:
    static constexpr int kScreenMargin = 40;   ///< ウィンドウの枠と、画面の端との間に残す幅
    QScrollArea* m_area;
    bool m_pending = false;
};
} // namespace

void fitScrollAreaWidth(QScrollArea* area)
{
    if (!area) return;
    auto* keeper = new ScrollAreaWidthKeeper(area);
    keeper->fit();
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

namespace {
/// root 配下（同一ウィンドウ内）でレイアウトを持つ表示中ウィジェットを親→子（浅い順）で収集する
void collectVisibleLayoutHosts(QWidget* root, QWidget* current, QList<QWidget*>& hosts)
{
    if (!current || (current != root && current->isWindow())) return;
    if (current != root && !current->isVisibleTo(root)) return;
    if (current->layout()) hosts.append(current);
    const auto children = current->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget* child : children) collectVisibleLayoutHosts(root, child, hosts);
}

void activateLayoutsTopDown(const QList<QWidget*>& hosts)
{
    for (QWidget* host : hosts) {
        if (QLayout* l = host->layout()) l->activate();
    }
}
} // namespace

void refreshLayouts(QWidget* root)
{
    if (!root) return;
    QList<QWidget*> hosts;
    collectVisibleLayoutHosts(root, root, hosts);
    for (qsizetype i = hosts.size() - 1; i >= 0; --i) {
        QWidget* host = hosts.at(i);
        if (QLayout* l = host->layout()) l->invalidate();
        host->updateGeometry();
    }
    activateLayoutsTopDown(hosts);
}

void fitWrappedLabels(QWidget* dialog)
{
    // 表示前の仮の幅で折り返しを計算すると、不要なサイズ変更が起きる
    if (!dialog || !dialog->isVisible()) return;
    bool needsRelayout = false;
    const auto labels = dialog->findChildren<QLabel*>();
    for (QLabel* label : labels) {
        if (label->window() != dialog || !label->wordWrap() || !label->isVisibleTo(dialog)) continue;
        const int w = label->width();
        if (w <= 0) continue;
        if (qobject_cast<WrappedLabel*>(label)) {
            const int neededHeight = label->heightForWidth(w);
            if (neededHeight > 0 && label->height() < neededHeight) {
                needsRelayout = true;
            }
        } else {
            // WrappedLabel 以外の標準 QLabel (wordWrap=true) は minimumSizeHint が 1 行高のままになるため補正する
            constexpr const char* kPlainFittedWidthProp = "sbqPlainWrappedWidth";
            const QVariant prevW = label->property(kPlainFittedWidthProp);
            if (label->minimumHeight() > 0 && prevW.isValid() && prevW.toInt() != w) {
                label->setMinimumHeight(0);
            }
            const int neededHeight = qMax(0, label->heightForWidth(w));
            if (neededHeight != label->minimumHeight()) {
                label->setProperty(kPlainFittedWidthProp, w);
                label->setMinimumHeight(neededHeight);
                needsRelayout = true;
            } else if (neededHeight > 0 && label->height() < neededHeight) {
                needsRelayout = true;
            }
        }
    }
    const auto scrollAreas = dialog->findChildren<QScrollArea*>();
    if (!needsRelayout) {
        for (QScrollArea* area : scrollAreas) {
            if (area->window() != dialog || !area->isVisibleTo(dialog) || !area->widgetResizable()) continue;
            QWidget* content = area->widget();
            if (!content || !content->layout()) continue;
            const int vw = area->viewport()->width();
            if (vw <= 0) continue;
            const int neededH = content->hasHeightForWidth()
                ? content->heightForWidth(vw)
                : content->sizeHint().height();
            if (neededH > content->height()) {
                needsRelayout = true;
                break;
            }
        }
    }
    if (!needsRelayout) return;

    QList<QWidget*> hosts;
    collectVisibleLayoutHosts(dialog, dialog, hosts);
    for (qsizetype i = hosts.size() - 1; i >= 0; --i) {
        QWidget* host = hosts.at(i);
        if (QLayout* l = host->layout()) l->invalidate();
        host->updateGeometry();
    }
    for (QScrollArea* area : scrollAreas) {
        if (area->window() != dialog || !area->isVisibleTo(dialog) || !area->widgetResizable()) continue;
        QWidget* content = area->widget();
        if (!content || !content->layout()) continue;
        const int vw = area->viewport()->width();
        if (vw <= 0) continue;
        content->layout()->invalidate();
        const int neededH = qMax(area->viewport()->height(),
                                 qMax(content->minimumSizeHint().height(),
                                      content->hasHeightForWidth() ? content->heightForWidth(vw)
                                                                   : content->sizeHint().height()));
        if (content->width() != vw || content->height() != neededH) {
            content->resize(vw, neededH);
        }
    }
    activateLayoutsTopDown(hosts);
    QLayout* rootLayout = dialog->layout();
    if (!rootLayout) return;
    const QSize needed = dialog->minimumSizeHint();
    const QSize target = dialog->size().expandedTo(needed);
    if (target != dialog->size()) {
        dialog->resize(target);
        activateLayoutsTopDown(hosts);
    }
}

namespace {
/// 確認の問いの箱の形（操作名のボタンとキャンセル。既定と Esc はキャンセル）
void setUpConfirmBox(QMessageBox& box, const QString& actionText)
{
    box.setOption(QMessageBox::Option::DontUseNativeDialog);
    box.setTextFormat(Qt::PlainText);   // 文には棋譜や定跡の文字列が入るので HTML として読まない
    box.button(QMessageBox::Yes)->setText(actionText);
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);
    DialogFontScale::install(&box, AppSettings::messageBoxFontSize);
}
} // namespace

bool confirmAction(QWidget* parent, const QString& title, const QString& text,
                   const QString& actionText, QMessageBox::Icon icon)
{
    QMessageBox box(icon, title, text, QMessageBox::Yes | QMessageBox::Cancel, parent);
    setUpConfirmBox(box, actionText);
    return box.exec() == QMessageBox::Yes;
}

QMessageBox* createConfirmBox(QWidget* parent, const QString& title, const QString& text,
                              const QString& actionText, QMessageBox::Icon icon)
{
    auto* box = new QMessageBox(icon, title, text, QMessageBox::Yes | QMessageBox::Cancel, parent);
    setUpConfirmBox(*box, actionText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    return box;
}

void warning(QWidget* parent, const QString& title, const QString& text)
{
    AppNotice::show(parent, AppNotice::Kind::Warning, title, text);
}

void critical(QWidget* parent, const QString& title, const QString& text)
{
    AppNotice::show(parent, AppNotice::Kind::Critical, title, text);
}

void information(QWidget* parent, const QString& title, const QString& text)
{
    AppNotice::show(parent, AppNotice::Kind::Information, title, text);
}

QMessageBox* createNoticeBox(QWidget* parent, QMessageBox::Icon icon, const QString& title, const QString& text)
{
    return AppNotice::createModeless(parent, icon, title, text);
}

} // namespace DialogUtils

void DialogUtils::showWindow(QWidget* window)
{
    if (!window) return;
    window->show();
    // 表示で予約された描き直し（ウィンドウと中の部品の UpdateLater）を、最初の描画より前に済ませる
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateLater);
}

void DialogUtils::makeIndependentWindow(QWidget* window)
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
    // winId() では作らない: 部品を WA_NativeWindow にし、Qt が親（本体）の子の部品（盤・ドック・ツールバー）も
    // すべて OS の子ウィンドウに作り替える（最初に開いたときに盤が一瞬小さく描かれ、その後の描画も重くなる）
    window->createWinId();
    if (QWindow* handle = window->windowHandle()) handle->setTransientParent(nullptr);
}

QStringList DialogUtils::localPaths(const QMimeData* mimeData)
{
    QStringList paths;
    if (!mimeData || !mimeData->hasUrls()) return paths;
    const QList<QUrl> urls = mimeData->urls();
    for (const QUrl& url : urls) {
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    }
    return paths;
}
