/// @file engineoptionrow.cpp
/// @brief エンジン設定ダイアログのオプション1行の実装

#include "engineoptionrow.h"

#include "apptheme.h"
#include "dialogutils.h"
#include "elidelabel.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

/// 右の列（入力欄）の最小の幅。左の列の説明が長くても入力欄が細くなりすぎない
constexpr int kEditorMinWidth = 200;

QString badgeText(EngineOptionRow::ChangeOrigin origin)
{
    switch (origin) {
    case EngineOptionRow::ChangeOrigin::Recommended:
        return EngineOptionRow::tr("おすすめで変更");
    case EngineOptionRow::ChangeOrigin::Defaults:
        return EngineOptionRow::tr("既定値に戻した");
    case EngineOptionRow::ChangeOrigin::Manual:
        return EngineOptionRow::tr("手入力で変更");
    case EngineOptionRow::ChangeOrigin::None:
    default:
        return {};
    }
}

} // namespace

EngineOptionRow::EngineOptionRow(const QString& optionName, QWidget* parent)
    : QFrame(parent)
    , m_optionName(optionName)
    , m_title(DialogUtils::wrappedLabel(QString(), this))
    , m_badge(new QLabel(this))
    , m_description(DialogUtils::wrappedLabel(QString(), this))
    , m_hint(DialogUtils::wrappedLabel(QString(), this))
{
    setObjectName(optionName + QStringLiteral("_row"));
    AppTheme::setRole(this, AppTheme::Role::OptionRow);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(12, 10, 12, 10);
    outer->setSpacing(6);

    // 左の列: 名前と変わった理由の札・説明・範囲
    auto* left = new QVBoxLayout;
    left->setSpacing(2);
    auto* titleLine = new QHBoxLayout;
    titleLine->setSpacing(8);
    AppTheme::setRole(m_title, AppTheme::Role::BoldText);
    m_badge->setObjectName(optionName + QStringLiteral("_changeBadge"));
    m_badge->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_badge, AppTheme::Role::ChangeBadge);
    if (QFont small = m_badge->font(); small.pointSize() > 9) {
        small.setPointSize(small.pointSize() - 1);
        m_badge->setFont(small);
    }
    m_badge->setVisible(false);
    titleLine->addWidget(m_title, 0);
    titleLine->addWidget(m_badge, 0, Qt::AlignVCenter);
    titleLine->addStretch(1);
    left->addLayout(titleLine);
    m_description->setVisible(false);
    left->addWidget(m_description);
    AppTheme::setRole(m_hint, AppTheme::Role::MutedText);
    m_hint->setVisible(false);
    left->addWidget(m_hint);
    left->addStretch(1);

    // 右の列: 入力欄と、変わったときの「変更前: …」「元に戻す」
    auto* editorPane = new QWidget(this);
    editorPane->setMinimumWidth(kEditorMinWidth);
    m_editorColumn = new QVBoxLayout(editorPane);
    m_editorColumn->setContentsMargins(0, 0, 0, 0);
    m_editorColumn->setSpacing(6);

    m_changeLine = new QWidget(editorPane);
    auto* changeLayout = new QHBoxLayout(m_changeLine);
    changeLayout->setContentsMargins(0, 0, 0, 0);
    changeLayout->setSpacing(6);
    m_previous = new ElideLabel(m_changeLine);
    m_previous->setObjectName(optionName + QStringLiteral("_previousValue"));
    m_previous->setElideMode(Qt::ElideMiddle);
    AppTheme::setRole(m_previous, AppTheme::Role::AccentText);
    m_revert = new QPushButton(tr("元に戻す"), m_changeLine);
    m_revert->setObjectName(optionName + QStringLiteral("_revertButton"));
    m_revert->setAccessibleName(tr("%1 を変更前の値に戻す").arg(optionName));
    m_revert->setAutoDefault(false);
    AppTheme::setRole(m_revert, AppTheme::Role::PanelToolPadded);
    changeLayout->addWidget(m_previous, 1);
    changeLayout->addWidget(m_revert, 0);
    m_changeLine->setVisible(false);
    m_editorColumn->addWidget(m_changeLine);

    auto* columns = new QHBoxLayout;
    columns->setSpacing(16);
    columns->addLayout(left, 3);
    columns->addWidget(editorPane, 2, Qt::AlignTop);
    outer->addLayout(columns);

    // 行の下: PC の上限に関わる注意・危険
    m_warning = DialogUtils::wrappedLabel(QString(), this);
    m_warning->setObjectName(optionName + QStringLiteral("_warningLabel"));
    // 初回ポリッシュ時にバナーの padding を確定させるため、非表示のうちに役割を付けておく
    AppTheme::setRole(m_warning, AppTheme::Role::WarningBanner);
    m_warning->setVisible(false);
    outer->addWidget(m_warning);

    connect(m_revert, &QPushButton::clicked, this, &EngineOptionRow::onRevertClicked);
}

QLabel* EngineOptionRow::setTitle(const QString& text)
{
    m_title->setText(text);
    return m_title;
}

void EngineOptionRow::setDescription(const QString& text)
{
    m_description->setText(text);
    m_description->setVisible(!text.isEmpty());
}

void EngineOptionRow::setHint(const QString& text)
{
    m_hint->setText(text);
    m_hint->setVisible(!text.isEmpty());
}

void EngineOptionRow::addEditor(QWidget* editor)
{
    if (!editor) return;
    // 「変更前: …」の行はいつも最後に置く
    m_editorColumn->insertWidget(m_editorColumn->indexOf(m_changeLine), editor);
    if (!m_firstEditor) m_firstEditor = editor;
}

void EngineOptionRow::focusEditor()
{
    if (m_firstEditor) m_firstEditor->setFocus(Qt::OtherFocusReason);
}

bool EngineOptionRow::setChange(ChangeOrigin origin, const QString& previousText)
{
    const QString previous = origin == ChangeOrigin::None ? QString() : previousText;
    if (origin == m_origin && previous == m_previousText) return false;
    m_origin = origin;
    m_previousText = previous;

    const bool changed = origin != ChangeOrigin::None;
    AppTheme::setRole(this, changed ? AppTheme::Role::OptionRowChanged : AppTheme::Role::OptionRow);
    if (changed) {
        // 役割（余白の付いた札の形）を先に決めてから文を入れる。QLabel は文を入れたときに大きさを覚え、
        // 後から付けたスタイルシートの余白では大きさを測り直さない（札ごとに文が違うので必ず測り直される）
        AppTheme::setRole(m_badge, origin == ChangeOrigin::Recommended ? AppTheme::Role::ChangeBadge
                                                                       : AppTheme::Role::ChangeBadgeOutline);
        m_badge->setText(badgeText(origin));
        m_previous->setFullText(tr("変更前: %1").arg(previous));
    }
    m_badge->setVisible(changed);
    m_changeLine->setVisible(changed);
    return true;
}

bool EngineOptionRow::setWarning(ResourceSeverity severity, const QString& message)
{
    const bool show = severity != ResourceSeverity::Ok && !message.isEmpty();
    bool changed = false;
    if (show) {
        const bool danger = severity == ResourceSeverity::Danger;
        const AppTheme::Role role = danger ? AppTheme::Role::ErrorBanner : AppTheme::Role::WarningBanner;
        if (AppTheme::roleOf(m_warning) != role) {
            AppTheme::setRole(m_warning, role);
            changed = true;
        }
        const QString text = danger ? tr("危険: %1").arg(message) : tr("注意: %1").arg(message);
        if (m_warning->text() != text) {
            DialogUtils::setWrappedText(m_warning, text);
            changed = true;
        }
    } else if (!m_warning->text().isEmpty()) {
        DialogUtils::setWrappedText(m_warning, QString());
        changed = true;
    }
    if (m_warning->isVisibleTo(this) != show) {
        m_warning->setVisible(show);
        changed = true;
    }
    return changed;
}

void EngineOptionRow::onRevertClicked()
{
    emit revertRequested(m_optionName);
}
