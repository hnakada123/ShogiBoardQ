#include "dialogutils.h"
#include "apptheme.h"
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
        if (m_area->minimumWidth() != needed) m_area->setMinimumWidth(needed);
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
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QLabel* headingLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    QFont bold = label->font();
    bold.setBold(true);
    label->setFont(bold);
    return label;
}

void setWrappedText(QLabel* label, const QString& text)
{
    if (label->text() == text) return;
    label->setMinimumHeight(0);
    label->setText(text);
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

/// 変更された子から root までの全祖先（QTabWidget など独自レイアウト処理を持つコンテナを含む）を下から上へ集める
QList<QWidget*> collectAncestorsBottomUp(QWidget* root, const QList<QWidget*>& sources)
{
    QList<QWidget*> ancestors;
    for (QWidget* src : sources) {
        for (QWidget* p = src->parentWidget(); p; p = p->parentWidget()) {
            if (!ancestors.contains(p)) ancestors.append(p);
            if (p == root) break;
        }
    }
    return ancestors;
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
        // 親のレイアウトが覚えている、この部品の大きさの覚えも捨てる。捨てないと、親から子の順に配置をやり直すときに
        // 親は子の前の高さで場所を割り当てる（ウィンドウが広がらないときは、後で直る機会もない。下で知らせを消すため）
        host->updateGeometry();
        if (QWidget* parent = host->parentWidget(); parent && !parent->layout() && parent->window() == root->window()) {
            QCoreApplication::sendPostedEvents(parent, QEvent::LayoutRequest);
        }
    }
    activateLayoutsTopDown(hosts);
    for (QWidget* host : hosts) QCoreApplication::removePostedEvents(host, QEvent::LayoutRequest);
}

namespace {
/// fitWrappedLabels が最小の高さを決めたときのラベルの幅
constexpr const char* kFittedWidthProperty = "sbqFittedWidth";

/// 今の幅で文に要る高さ。QLabel::heightForWidth は最小の高さより低い値を返さないので、前に最小の高さを
/// 決めたときから幅が変わったラベルは、決めた最小の高さをいったん外して測る（広げたときに、狭い幅で
/// 増えた行の分の高さが残らない）。ほかで最小の高さを決めたラベルは外さない
int wrappedHeightForWidth(QLabel* label)
{
    const QVariant fittedWidth = label->property(kFittedWidthProperty);
    if (label->minimumHeight() > 0 && fittedWidth.isValid() && fittedWidth.toInt() != label->width())
        label->setMinimumHeight(0);
    return qMax(0, label->heightForWidth(label->width()));
}
} // namespace

void fitWrappedLabels(QWidget* dialog)
{
    // 表示前の仮の幅で折り返しを計算すると、不要な最小高さが残る。
    if (!dialog || !dialog->isVisible()) return;
    QList<QWidget*> hosts;
    collectVisibleLayoutHosts(dialog, dialog, hosts);
    // すでに変更された配下レイアウトだけ確定させて最新の幅を得る（無関係なレイアウトは無効化しない）
    activateLayoutsTopDown(hosts);
    QList<QWidget*> changedLabels;
    const auto labels = dialog->findChildren<QLabel*>();
    for (auto* label : labels) {
        if (label->window() != dialog->window() || !label->wordWrap() || !label->isVisibleTo(dialog)) continue;
        const int previous = label->minimumHeight();
        const int needed = wrappedHeightForWidth(label);
        label->setProperty(kFittedWidthProperty, label->width());
        if (needed == previous) {
            if (label->minimumHeight() != previous) label->setMinimumHeight(previous);   // 測るために外した高さを戻す
            continue;
        }
        label->setMinimumHeight(needed);
        changedLabels.append(label);
    }
    if (changedLabels.isEmpty()) return;
    // 高さが変わったラベルの祖先を子→親で同期更新し（QTabWidget 等の独自コンテナも含む）、最小サイズを確定する
    const QList<QWidget*> ancestors = collectAncestorsBottomUp(dialog, changedLabels);
    for (QWidget* ancestor : ancestors) {
        if (QLayout* l = ancestor->layout()) l->invalidate();
        else QCoreApplication::sendPostedEvents(ancestor, QEvent::LayoutRequest);
    }
    if (dialog->layout()) dialog->layout()->activate();
    dialog->resize(dialog->size().expandedTo(dialog->minimumSizeHint()));
    // 広げたサイズで配下レイアウトを即時確定し、重複 LayoutRequest を取り除く
    for (qsizetype i = ancestors.size() - 1; i >= 0; --i) {
        QWidget* ancestor = ancestors.at(i);
        if (QLayout* l = ancestor->layout()) l->activate();
        else QCoreApplication::sendPostedEvents(ancestor, QEvent::LayoutRequest);
    }
    activateLayoutsTopDown(hosts);
    for (QWidget* ancestor : ancestors) QCoreApplication::removePostedEvents(ancestor, QEvent::LayoutRequest);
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

namespace {
void showPlainBox(QWidget* parent, QMessageBox::Icon icon, const QString& title, const QString& text)
{
    QMessageBox box(icon, title, text, QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}
} // namespace

void warning(QWidget* parent, const QString& title, const QString& text)
{
    showPlainBox(parent, QMessageBox::Warning, title, text);
}

void critical(QWidget* parent, const QString& title, const QString& text)
{
    showPlainBox(parent, QMessageBox::Critical, title, text);
}

void information(QWidget* parent, const QString& title, const QString& text)
{
    showPlainBox(parent, QMessageBox::Information, title, text);
}

QMessageBox* createNoticeBox(QWidget* parent, QMessageBox::Icon icon, const QString& title, const QString& text)
{
    auto* box = new QMessageBox(icon, title, text, QMessageBox::Ok, parent);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    return box;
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
