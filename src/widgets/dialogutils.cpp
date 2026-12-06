#include "dialogutils.h"
#include "buttonstyles.h"
#include <QAbstractButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QLayout>
#include <QLabel>
#include <QPushButton>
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
    if (savedSize.isValid() && savedSize.width() > 100 && savedSize.height() > 100) {
        dialog->resize(savedSize);
    }
}

namespace {
/// 閉じたときに大きさを保存する（ダイアログの子。設定の宣言は実行中ずっとあるので参照で持つ）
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
    const Setting<QSize>& m_setting;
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
        const QString style = button->styleSheet();
        if (style.isEmpty() || style == ButtonStyles::secondaryNeutral()
            || style == ButtonStyles::editOperation() || style == ButtonStyles::undoRedo()
            || style == ButtonStyles::fileOperation() || style == ButtonStyles::wideNavigationButton())
            button->setStyleSheet(ButtonStyles::dialogSecondaryAction());
    }
    const auto boxes = dialog->findChildren<QDialogButtonBox*>();
    for (auto* box : boxes) {
        if (box->window() != dialog->window()) continue;
        const auto boxButtons = box->buttons();
        for (auto* button : boxButtons) {
            if (box->buttonRole(button) == QDialogButtonBox::AcceptRole)
                button->setStyleSheet(ButtonStyles::primaryAction());
        }
    }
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

void fitWrappedLabels(QWidget* dialog)
{
    // 表示前の仮の幅で折り返しを計算すると、不要な最小高さが残る。
    if (!dialog->isVisible()) return;
    // 替わった文の配置を入れ子の囲みまで済ませてから、今の幅で測る
    deliverLayoutRequests();
    if (dialog->layout()) dialog->layout()->activate();
    const auto labels = dialog->findChildren<QLabel*>();
    for (auto* label : labels) {
        if (label->window() != dialog->window() || !label->wordWrap() || !label->isVisibleTo(dialog)) continue;
        label->setMinimumHeight(qMax(0, label->heightForWidth(label->width())));
    }
    // 決めた高さを入れ子の囲みまで伝えてから大きさを決める（伝える前に戻ると、囲みが広がる前の欠けた形を一度描く）
    deliverLayoutRequests();
    if (dialog->layout()) dialog->layout()->activate();
    dialog->resize(dialog->size().expandedTo(dialog->minimumSizeHint()));
}

void deliverLayoutRequests()
{
    // 1回の配送の中で新しく出た知らせは、次の回に届く
    constexpr int kMaxNesting = 8;
    for (int level = 0; level < kMaxNesting; ++level) QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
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
