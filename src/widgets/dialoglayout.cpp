/// @file dialoglayout.cpp
/// @brief ダイアログ・ウィンドウのサイズ復元・フォント適用・レイアウト調整・ラベル生成の実装

#include "dialoglayout.h"
#include "apptheme.h"
#include "wrappedlabel.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QBoxLayout>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGridLayout>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QWindow>

#include <memory>
#include <utility>
#include <vector>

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

/// 幅が足りないと左の操作（A-/A+）と右の決定ボタンを二段にするフッターレイアウト。
/// 横並びの最小幅をウィンドウに強制しないため、縮小後も折り返せる。
class DialogFooterLayout final : public QLayout
{
public:
    DialogFooterLayout() { setContentsMargins(0, 0, 0, 0); setSpacing(10); }
    void setPreferSingleRow(bool prefer) { m_preferSingleRow = prefer; }
    void addItem(QLayoutItem* item) override { m_items.emplace_back(item); }
    int count() const override { return static_cast<int>(m_items.size()); }
    QLayoutItem* itemAt(int index) const override
    {
        return index >= 0 && index < count() ? m_items[static_cast<size_t>(index)].get() : nullptr;
    }
    QLayoutItem* takeAt(int index) override
    {
        if (index < 0 || index >= count()) return nullptr;
        auto item = std::move(m_items[static_cast<size_t>(index)]);
        m_items.erase(m_items.begin() + index);
        return item.release();
    }
    QSize minimumSize() const override
    {
        QSize size;
        for (const auto& item : m_items) size = size.expandedTo(item->minimumSize());
        // QMessageBox は最小の幅で大きさを決めるため、短い文でも一段に並ぶよう一段分の幅を最小にする。
        // 画面の半分を超える大きな文字では二段に折り返す
        if (m_preferSingleRow && count() == 2) {
            const QWidget* widget = parentWidget();
            const QScreen* screen = widget ? widget->screen() : nullptr;
            const int singleRow = sizeHint().width();
            if (screen && singleRow <= screen->availableGeometry().width() / 2)
                size.setWidth(qMax(size.width(), singleRow));
        }
        return size;
    }
    QSize sizeHint() const override
    {
        if (count() != 2) return minimumSize();
        const auto first = itemAt(0)->sizeHint();
        const auto last = itemAt(1)->sizeHint();
        return {first.width() + spacing() + last.width(), qMax(first.height(), last.height())};
    }
    /// 縦には伸びない（余白はこの段ではなく本文側へ配分する）
    Qt::Orientations expandingDirections() const override { return Qt::Horizontal; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override
    {
        if (count() != 2) return minimumSize().height();
        const int first = itemAt(0)->sizeHint().height();
        const int last = itemAt(1)->sizeHint().height();
        return width >= sizeHint().width() ? qMax(first, last) : first + spacing() + last;
    }
    void setGeometry(const QRect& rect) override
    {
        QLayout::setGeometry(rect);
        if (count() != 2) return;
        const auto first = itemAt(0)->sizeHint();
        const auto last = itemAt(1)->sizeHint();
        const bool fits = rect.width() >= sizeHint().width();
        const QRect fontRect(rect.x(), rect.y() + (fits ? (rect.height() - first.height()) / 2 : 0),
                             fits ? first.width() : rect.width(), first.height());
        const QRect actionsRect(fits ? rect.x() + first.width() + spacing() : rect.x(),
            fits ? rect.y() + (rect.height() - last.height()) / 2 : rect.y() + first.height() + spacing(),
            fits ? rect.width() - first.width() - spacing() : rect.width(), last.height());
        const auto direction = parentWidget()->layoutDirection();
        itemAt(0)->setGeometry(QStyle::visualRect(direction, rect, fontRect));
        itemAt(1)->setGeometry(QStyle::visualRect(direction, rect, actionsRect));
    }

private:
    std::vector<std::unique_ptr<QLayoutItem>> m_items;
    bool m_preferSingleRow = false;
};

bool isExcluded(const QWidget* child, const QList<QWidget*>& excluded)
{
    for (const QWidget* root : excluded) {
        if (root && (child == root || root->isAncestorOf(child))) return true;
    }
    return false;
}

/// スクロールの領域の最小の幅を中身の最小の幅に合わせ続ける（fitScrollAreaWidth）。領域の子なので一緒に消える
class ScrollAreaWidthKeeper final : public QObject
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
            const int outside = window->width() - m_area->width();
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
        const bool changed = event->type() == QEvent::LayoutRequest
            || (event->type() == QEvent::Show && watched == m_area->widget());
        if (changed && !m_pending) {
            m_pending = true;
            QTimer::singleShot(0, this, &ScrollAreaWidthKeeper::fit);
        }
        return QObject::eventFilter(watched, event);
    }

private:
    static constexpr int kScreenMargin = 40;
    QScrollArea* m_area;
    bool m_pending = false;
};

/// root 配下（同一ウィンドウ内）でレイアウトを持つ表示中ウィジェットを親→子（浅い順）で収集する
void collectVisibleLayoutHosts(QWidget* root, QWidget* current, QList<QWidget*>& hosts)
{
    if (!current || (current != root && current->isWindow())) return;
    if (current != root && !current->isVisibleTo(root)) return;
    if (current->layout()) hosts.append(current);
    const auto children = current->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget* child : children) collectVisibleLayoutHosts(root, child, hosts);
}

void invalidateLayoutsBottomUp(const QList<QWidget*>& hosts)
{
    for (qsizetype i = hosts.size() - 1; i >= 0; --i) {
        QWidget* host = hosts.at(i);
        if (QLayout* l = host->layout()) l->invalidate();
        host->updateGeometry();
    }
}

void activateLayoutsTopDown(const QList<QWidget*>& hosts)
{
    for (QWidget* host : hosts) {
        if (QLayout* l = host->layout()) l->activate();
    }
}

bool syncWrappedLabelHeights(QWidget* dialog)
{
    bool needsRelayout = false;
    const auto labels = dialog->findChildren<QLabel*>();
    for (QLabel* label : labels) {
        if (label->window() != dialog || !label->wordWrap() || !label->isVisibleTo(dialog)) continue;
        const int w = label->width();
        if (w <= 0) continue;
        if (qobject_cast<WrappedLabel*>(label)) {
            const int neededHeight = label->heightForWidth(w);
            if (neededHeight > 0 && label->height() < neededHeight) needsRelayout = true;
            continue;
        }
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
    return needsRelayout;
}

bool hasUndersizedScrollArea(QWidget* dialog, const QList<QScrollArea*>& scrollAreas)
{
    for (QScrollArea* area : scrollAreas) {
        if (area->window() != dialog || !area->isVisibleTo(dialog) || !area->widgetResizable()) continue;
        QWidget* content = area->widget();
        if (!content || !content->layout()) continue;
        const int vw = area->viewport()->width();
        if (vw <= 0) continue;
        const int neededH = content->hasHeightForWidth() ? content->heightForWidth(vw) : content->sizeHint().height();
        if (neededH > content->height()) return true;
    }
    return false;
}

void resizeScrollAreaContents(QWidget* dialog, const QList<QScrollArea*>& scrollAreas)
{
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
        if (content->width() != vw || content->height() != neededH) content->resize(vw, neededH);
    }
}

void relayoutWrappedLabels(QWidget* dialog, bool resizeWindow)
{
    // 表示前の仮の幅で折り返しを計算すると、不要なサイズ変更が起きる
    if (!dialog || !dialog->isVisible()) return;
    const auto scrollAreas = dialog->findChildren<QScrollArea*>();
    if (!syncWrappedLabelHeights(dialog) && !hasUndersizedScrollArea(dialog, scrollAreas)) return;

    QList<QWidget*> hosts;
    collectVisibleLayoutHosts(dialog, dialog, hosts);
    invalidateLayoutsBottomUp(hosts);
    resizeScrollAreaContents(dialog, scrollAreas);
    activateLayoutsTopDown(hosts);
    if (!resizeWindow || !dialog->layout()) return;

    const QSize target = dialog->size().expandedTo(dialog->minimumSizeHint());
    if (target != dialog->size()) {
        dialog->resize(target);
        activateLayoutsTopDown(hosts);
    }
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

DialogFooterAttachment attachDialogFooter(QDialog* dialog, QWidget* leftWidget, bool preferSingleRow)
{
    if (!dialog || !leftWidget) return {};
    if (auto* box = qobject_cast<QBoxLayout*>(dialog->layout())) {
        auto* last = box->count() ? box->itemAt(box->count() - 1) : nullptr;
        auto* actions = last ? qobject_cast<QDialogButtonBox*>(last->widget()) : nullptr;
        if (actions) {
            box->removeWidget(actions);
            auto* footer = new DialogFooterLayout;
            footer->setPreferSingleRow(preferSingleRow);
            footer->addWidget(leftWidget);
            footer->addWidget(actions);
            box->addLayout(footer);
            return {true, footer};
        }
        if (last && qobject_cast<QHBoxLayout*>(last->layout())) {
            static_cast<QHBoxLayout*>(last->layout())->insertWidget(0, leftWidget);
        } else {
            box->insertWidget(qMax(0, box->count() - 1), leftWidget);
        }
        return {true, nullptr};
    }
    if (auto* grid = qobject_cast<QGridLayout*>(dialog->layout())) {
        // QMessageBox は決定ボタンを最下段に置くので、その位置で補助操作と並べる
        auto* actions = dialog->findChild<QDialogButtonBox*>(QString(), Qt::FindDirectChildrenOnly);
        const int index = actions ? grid->indexOf(actions) : -1;
        if (index >= 0) {
            int row = 0, column = 0, rowSpan = 0, columnSpan = 0;
            grid->getItemPosition(index, &row, &column, &rowSpan, &columnSpan);
            grid->removeWidget(actions);
            auto* footer = new DialogFooterLayout;
            footer->setPreferSingleRow(preferSingleRow);
            footer->addWidget(leftWidget);
            footer->addWidget(actions);
            grid->addLayout(footer, row, column, rowSpan, columnSpan);
            return {true, footer};
        }
        grid->addWidget(leftWidget, grid->rowCount(), 0, 1, grid->columnCount());
        return {true, nullptr};
    }
    return {};
}

void fitDialogToContent(QDialog* dialog, QLayout* footer, DialogSizeGuard& guard, bool fitLabels)
{
    if (!dialog) return;
    if (fitLabels) relayoutWrappedLabels(dialog, false);
    QLayout* layout = dialog->layout();
    if (!layout) return;
    layout->activate();
    const QSize minimum = dialog->minimumSizeHint();
    if (!qobject_cast<QMessageBox*>(dialog)) {
        const QSize current = dialog->minimumSize();
        if (current != guard.appliedMinimum) {
            guard.minimumFloor = QSize(current.width() == minimum.width() ? 0 : current.width(),
                                       current.height() == minimum.height() ? 0 : current.height());
        }
        const QSize wanted = guard.minimumFloor.expandedTo(minimum);
        if (wanted != current) dialog->setMinimumSize(wanted);
        guard.appliedMinimum = dialog->minimumSize();
    }
    QSize size = dialog->size().expandedTo(minimum);
    if (footer && footer->geometry().width() > 0) {
        const int wrapped = footer->heightForWidth(footer->geometry().width()) - footer->minimumSize().height();
        if (wrapped > 0) size.setHeight(qMax(size.height(), minimum.height() + wrapped));
    }
    if (size != dialog->size()) {
        dialog->resize(size);
        if (fitLabels) {
            QList<QWidget*> hosts;
            collectVisibleLayoutHosts(dialog, dialog, hosts);
            activateLayoutsTopDown(hosts);
        }
    }
}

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

void refreshLayouts(QWidget* root)
{
    if (!root) return;
    QList<QWidget*> hosts;
    collectVisibleLayoutHosts(root, root, hosts);
    invalidateLayoutsBottomUp(hosts);
    activateLayoutsTopDown(hosts);
}

void fitWrappedLabels(QWidget* dialog)
{
    relayoutWrappedLabels(dialog, true);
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
