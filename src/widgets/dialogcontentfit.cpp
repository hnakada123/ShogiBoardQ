/// @file dialogcontentfit.cpp
/// @brief ダイアログ内の折り返しラベル再計測・レイアウト再活性化・コンテンツ適合リサイズの実装

#include "dialogcontentfit.h"
#include "wrappedlabel.h"

#include <QAbstractButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QLabel>
#include <QLayout>
#include <QList>
#include <QMessageBox>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVariant>
#include <QWidget>

namespace DialogUtils {

namespace {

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

} // namespace DialogUtils
