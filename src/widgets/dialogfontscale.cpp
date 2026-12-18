#include "dialogfontscale.h"
#include "fontsizehelper.h"

#include "appsettings.h"
#include "apptheme.h"
#include "dialoglayout.h"
#include "fontsizecontrol.h"

#include <QAbstractItemView>
#include <QBoxLayout>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>

namespace {

void walkDirectChildren(QWidget* root, const std::function<void(QWidget*)>& visitor)
{
    const auto children = root->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget* child : children) {
        if (child->isWindow() && !qobject_cast<QMenu*>(child)) continue;
        if (DialogFontScale::isExcluded(child)) {
            // 除外対象は自身のフォントを明示固定して親からのサイズ継承を止める
            child->setFont(child->font());
            continue;
        }
        visitor(child);
        walkDirectChildren(child, visitor);
    }
}

} // namespace

DialogFontScale* DialogFontScale::install(QDialog* dialog, const Setting<int>& fontSize, const Options& options)
{
    const int baseSize = qMax(8, dialog->font().pointSize());
    // 既定値のある項目はその値、既定値が 0 の項目は未保存ならダイアログの元の大きさから始める
    const int initial = fontSize.defaultValue() > 0 ? fontSize() : fontSize.valueOr(baseSize);
    return new DialogFontScale(dialog, initial, options, [fontSize](int size) { fontSize.set(size); });
}

DialogFontScale* DialogFontScale::install(QDialog* dialog, const BoundedSetting<int>& fontSize, const Options& options)
{
    const int baseSize = qMax(8, dialog->font().pointSize());
    Options boundedOptions = options;
    boundedOptions.minSize = fontSize.minimum();
    boundedOptions.maxSize = fontSize.maximum();
    const int initial = fontSize.defaultValue() > 0 ? fontSize() : fontSize.valueOr(baseSize);
    return new DialogFontScale(dialog, initial, boundedOptions, [fontSize](int size) { fontSize.set(size); });
}

QFont DialogFontScale::messageBoxFont(const QFont& font)
{
    // install() と同じく、ボックスの文字の大きさを既定値として保存済みの大きさを読む
    QFont result = font;
    const Options range;
    result.setPointSize(qBound(range.minSize, AppSettings::messageBoxFontSize.valueOr(qMax(range.minSize, font.pointSize())),
                               range.maxSize));
    return result;
}

DialogFontScale::DialogFontScale(QDialog* dialog, int initialSize, const Options& options, std::function<void(int)> saveFn)
    : QWidget(dialog), m_dialog(dialog), m_baseSize(qMax(8, dialog->font().pointSize())), m_sizeSetting(options.size),
      m_ownButtons(!(options.decrease && options.increase))
{
    m_fontSize = new FontSizeHelper({initialSize, options.minSize, options.maxSize, 1, std::move(saveFn)}, this);
    setObjectName(QStringLiteral("dialogFontScale"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_fontSize, &FontSizeHelper::fontSizeChanged, this, &DialogFontScale::applySize);
    if (m_ownButtons) {
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(6);
        auto* decreaseButton = new QPushButton(this);
        auto* increaseButton = new QPushButton(this);
        decreaseButton->setObjectName(QStringLiteral("fontDecrease"));
        increaseButton->setObjectName(QStringLiteral("fontIncrease"));
        m_sizeLabel = new QLabel(this);
        m_sizeLabel->setObjectName(QStringLiteral("dialogFontSize"));
        m_sizeLabel->setAlignment(Qt::AlignCenter);
        m_sizeLabel->setToolTip(QCoreApplication::translate("DialogFontScale", "この画面の文字サイズ"));
        row->addWidget(decreaseButton);
        row->addWidget(m_sizeLabel);
        row->addWidget(increaseButton);
        row->addStretch();
        m_buttons = new FontSizeControl(decreaseButton, increaseButton, m_fontSize, FontSizeControl::Sizing::Dialog);
    } else {
        // ダイアログが置いた A-/A+ を使う（この部品は表示しない）
        hide();
        m_sizeLabel = options.sizeLabel;
        m_buttons = new FontSizeControl(options.decrease, options.increase, m_fontSize, FontSizeControl::Sizing::Dialog);
        m_hostLayout = dialog->layout();
        m_attached = true;
    }
    if (attachToLayout()) {
        // メッセージボックスは既定のボタンの強調（アプリ共通のスタイル）を残す
        if (!qobject_cast<QMessageBox*>(dialog)) DialogUtils::standardizeDialog(dialog);
        applySize(m_fontSize->fontSize());
    }
    if (m_sizeSetting) DialogUtils::rememberDialogSize(dialog, *m_sizeSetting);
    dialog->installEventFilter(this);
}

bool DialogFontScale::attachToLayout()
{
    if (m_attached) return true;
    const DialogUtils::DialogFooterAttachment result =
        DialogUtils::attachDialogFooter(m_dialog, this, qobject_cast<QMessageBox*>(m_dialog) != nullptr);
    if (!result.attached) return false;
    m_footer = result.footer;
    m_hostLayout = m_dialog->layout();
    m_attached = true;
    return true;
}

void DialogFontScale::prepareFontInheritance()
{
    if (m_fontInheritancePrepared) return;
    m_fontInheritancePrepared = true;
    walkDirectChildren(m_dialog, [this](QWidget* child) {
        if (!child->testAttribute(Qt::WA_SetFont)) return;
        QFont f = child->font();
        const int pt = f.pointSize();
        if (pt > 0 && pt != m_baseSize) {
            m_customSizes.append({child, pt - m_baseSize});
        } else if (f.resolveMask() & QFont::SizeResolved) {
            // 等幅・太字等で既定サイズだけコピーしてしまった部品は SizeResolved を外し、親のフォント継承に乗せる
            f.setResolveMask(f.resolveMask() & ~static_cast<uint>(QFont::SizeResolved));
            child->setFont(f);
        }
    });
}

void DialogFontScale::applySize(int size)
{
    prepareFontInheritance();

    // ダイアログ自身のフォントを変更し、標準ウィジェットは Qt の標準フォント継承に任せる
    QFont dialogFont = m_dialog->font();
    dialogFont.setPointSize(size);
    m_dialog->setFont(dialogFont);

    // 独立ポップアップ（QMenu・QComboBox のドロップダウン）や、styleSheet / プラットフォーム個別フォントにより
    // 親フォントの pointSize を自動継承できなかった部品だけ個別に同期する
    walkDirectChildren(m_dialog, [size](QWidget* child) {
        if (auto* menu = qobject_cast<QMenu*>(child)) {
            QFont f = menu->font();
            f.setPointSize(size);
            menu->setFont(f);
        } else if (auto* combo = qobject_cast<QComboBox*>(child)) {
            QFont f = combo->font();
            f.setPointSize(size);
            combo->view()->setFont(f);
        } else if (child->font().pointSize() != size) {
            QFont f = child->font();
            f.setPointSize(size);
            child->setFont(f);
        }
    });
    const int minPt = qMin(8, m_fontSize->minSize());
    // 独自の相対ポイントサイズを持っていた部品だけ差分を保つ（styleSheet 付き部品の差分も上書き維持）
    for (const CustomSizeEntry& entry : std::as_const(m_customSizes)) {
        if (!entry.widget) continue;
        QFont f = entry.widget->font();
        f.setPointSize(qMax(minPt, size + entry.deltaFromBase));
        entry.widget->setFont(f);
    }

    if (m_sizeLabel) m_sizeLabel->setText(QStringLiteral("%1 pt").arg(size));
    // A-/A+ の寸法は付け替えた文字で決め直してから、操作列の高さを測る
    m_buttons->refresh();
    if (layout()) {
        layout()->invalidate();
        setMinimumHeight(layout()->minimumSize().height());
    }
    if (m_dialog->layout()) {
        m_dialog->layout()->invalidate();
        m_dialog->layout()->activate();
    }
    scheduleLayoutUpdate();
}

void DialogFontScale::exclude(QWidget* widget)
{
    if (widget) widget->setProperty(AppTheme::kFontScaleExcludedProperty, true);
}

bool DialogFontScale::isExcluded(const QWidget* widget)
{
    return widget && widget->property(AppTheme::kFontScaleExcludedProperty).toBool();
}

void DialogFontScale::scheduleLayoutUpdate()
{
    if (m_layoutUpdatePending) return;
    m_layoutUpdatePending = true;
    QTimer::singleShot(0, this, &DialogFontScale::updateLayout);
}

void DialogFontScale::updateLayout()
{
    m_layoutUpdatePending = false;
    // 文や文字の大きさが変わった決定ボタンを切らさない
    DialogUtils::fitButtonBoxes(m_dialog);
    // QMessageBox は文の折り返しと大きさ（固定サイズ）を自分で計算し直す
    if (qobject_cast<QMessageBox*>(m_dialog)) return;
    DialogUtils::fitDialogToContent(m_dialog, m_footer, m_sizeGuard, true);
}

bool DialogFontScale::eventFilter(QObject* watched, QEvent* event)
{
    // QMessageBox はアイコンなどの変更でレイアウトを作り直し、操作列が外れるので入れ直す
    if (watched == m_dialog && m_ownButtons && m_attached && m_hostLayout != m_dialog->layout()
        && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize
            || event->type() == QEvent::Show)) {
        m_attached = false;
        if (attachToLayout()) applySize(m_fontSize->fontSize());
    }
    // QInputDialog は表示時にレイアウトを生成するため、その後で操作列を挿入する。
    if (watched == m_dialog && m_ownButtons && event->type() == QEvent::Show && !m_attached && attachToLayout()) {
        if (!qobject_cast<QMessageBox*>(m_dialog)) DialogUtils::standardizeDialog(m_dialog);
        applySize(m_fontSize->fontSize());
        if (m_sizeSetting) DialogUtils::restoreDialogSize(m_dialog, *m_sizeSetting);
        // 表示時の大きさは操作列を足す前に決まっているので、少なくとも追加後の推奨サイズまで広げる
        m_dialog->resize(m_dialog->size().expandedTo(m_dialog->sizeHint()));
        DialogUtils::fitDialogToContent(m_dialog, m_footer, m_sizeGuard, false);
    }
    // 表示の直前に決定ボタンの幅を決めておくと、表示した最初の大きさから切れない
    if (watched == m_dialog && event->type() == QEvent::Show) DialogUtils::fitButtonBoxes(m_dialog);
    // 折り返すラベルの高さは今の文で決めてあるので、表示・大きさの変更のほか、文が替わったときにも決め直す
    if (watched == m_dialog
        && (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::LayoutRequest))
        scheduleLayoutUpdate();
    return QWidget::eventFilter(watched, event);
}

namespace DialogUtils {

QColorDialog* createFontScaledColorDialog(QWidget* parent, const QString& objectName,
                                          const Setting<int>& fontSetting, const Setting<QSize>& sizeSetting)
{
    auto* picker = new QColorDialog(parent);
    if (!objectName.isEmpty()) picker->setObjectName(objectName);
    picker->setOption(QColorDialog::DontUseNativeDialog);
    picker->setWindowModality(Qt::WindowModal);
    DialogFontScale::Options options;
    options.size = sizeSetting;
    DialogFontScale::install(picker, fontSetting, options);
    return picker;
}

} // namespace DialogUtils
