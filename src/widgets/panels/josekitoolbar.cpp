/// @file josekitoolbar.cpp
/// @brief 定跡ウィンドウの操作列の実装

#include "josekitoolbar.h"
#include "themeicons.h"

#include "actionbinding.h"
#include "apptheme.h"
#include "automationmeta.h"
#include "flowlayout.h"
#include "fontsizecontrol.h"
#include "fontsizehelper.h"
#include "josekibooksession.h"
#include "plaintooltip.h"
#include "recentfilesmenu.h"

#include <QAction>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>

namespace {

QPushButton *makeToolButton(const QString &text, const QString &toolTip, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(toolTip);
    AppTheme::setRole(button, AppTheme::Role::PanelToolCompact);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return button;
}

} // namespace

JosekiToolBar::JosekiToolBar(const JosekiBookSession *session, const Actions &actions, FontSizeHelper *fontHelper,
                             QWidget *parent)
    : QWidget(parent)
    , m_session(session)
    , m_actions(actions)
{
    Q_ASSERT(m_session);
    Q_ASSERT(m_actions.display && m_actions.recordBoardMoves && m_actions.boardArrows);
    // 枠付きグループボックスを排し、1段のフラットな操作列にまとめる（狭い幅ではグループ単位で折り返す）
    auto *toolbarLayout = new FlowLayout(this, 0, 8, 4);
    toolbarLayout->addWidget(buildFileGroup());
    toolbarLayout->addWidget(buildOperationGroup());
    toolbarLayout->addWidget(buildDisplayGroup(fontHelper));
}

QWidget *JosekiToolBar::makeGroup(QHBoxLayout **layout)
{
    auto *group = new QWidget(this);
    *layout = new QHBoxLayout(group);
    (*layout)->setContentsMargins(0, 0, 0, 0);
    (*layout)->setSpacing(3);
    return group;
}

QWidget *JosekiToolBar::buildFileGroup()
{
    QHBoxLayout *fileGroupLayout = nullptr;
    QWidget *fileGroup = makeGroup(&fileGroupLayout);
    m_newButton = makeToolButton(tr("新規"), tr("新しい空の定跡ファイルを作成"), this);
    m_newButton->setIcon(AppTheme::icon(QStringLiteral(":/images/actions/actionNewGame.svg")));
    m_openButton = makeToolButton(tr("開く"), tr("定跡ファイル(.db / .ybb / .sbk / .bin)を開く"), this);
    m_openButton->setIcon(AppTheme::icon(QStringLiteral(":/images/actions/actionOpenKifuFile.svg")));
    m_saveButton = makeToolButton(tr("保存"), tr("現在のファイルに上書き保存"), this);
    m_saveButton->setIcon(AppTheme::icon(QStringLiteral(":/images/actions/actionSave.svg")));
    m_saveButton->setEnabled(false);
    m_saveAsButton = makeToolButton(tr("別名保存"), tr("別の名前で保存"), this);
    m_saveAsButton->setIcon(AppTheme::icon(QStringLiteral(":/images/actions/actionSaveAs.svg")));
    m_recentButton = makeToolButton(tr("履歴"), tr("最近使ったファイルを開く"), this);
    auto *recentMenu = new QMenu(this);
    recentMenu->setObjectName(QStringLiteral("josekiRecentMenu"));
    AutomationMeta::exposeMenu(recentMenu);
    m_recentButton->setMenu(recentMenu);
    m_recentFilesMenu = new RecentFilesMenu(recentMenu);
    for (auto *button : {m_newButton, m_openButton, m_saveButton, m_saveAsButton, m_recentButton})
        fileGroupLayout->addWidget(button);
    connect(m_newButton, &QPushButton::clicked, this, &JosekiToolBar::newBookRequested);
    connect(m_openButton, &QPushButton::clicked, this, &JosekiToolBar::openBookRequested);
    connect(m_saveButton, &QPushButton::clicked, this, &JosekiToolBar::saveBookRequested);
    connect(m_saveAsButton, &QPushButton::clicked, this, &JosekiToolBar::saveBookAsRequested);
    connect(m_recentFilesMenu, &RecentFilesMenu::fileTriggered, this, &JosekiToolBar::recentFileRequested);
    connect(m_recentFilesMenu, &RecentFilesMenu::clearTriggered, this, &JosekiToolBar::clearRecentFilesRequested);
    connect(m_session, &JosekiBookSession::recentFilesChanged, this, &JosekiToolBar::onRecentFilesChanged);
    onRecentFilesChanged();
    return fileGroup;
}

QWidget *JosekiToolBar::buildOperationGroup()
{
    QHBoxLayout *operationGroupLayout = nullptr;
    QWidget *operationGroup = makeGroup(&operationGroupLayout);
    m_addMoveButton = makeToolButton(tr("＋追加"), tr("現在の局面に定跡手を追加"), this);
    m_undoButton = makeToolButton(tr("元に戻す"), tr("直前の定跡の変更を元に戻す"), this);
    m_undoButton->setObjectName(QStringLiteral("josekiUndo"));
    m_undoButton->setEnabled(false);
    m_mergeButton = new QToolButton(this);
    m_mergeButton->setText(tr("マージ ▼"));
    m_mergeButton->setToolTip(tr("棋譜や別の定跡ファイルから定跡に登録（棋譜ファイル・フォルダはウィンドウへのドロップでも登録できる）"));
    m_mergeButton->setPopupMode(QToolButton::InstantPopup);
    // 表示文字に ▼ を含むので、Qt のメニュー矢印は重ねて描かない
    AppTheme::setRole(m_mergeButton, AppTheme::Role::PanelToolMenu);
    auto *mergeMenu = new QMenu(this);
    mergeMenu->setObjectName(QStringLiteral("josekiMergeMenu"));
    AutomationMeta::exposeMenu(mergeMenu);
    mergeMenu->addAction(tr("現在の棋譜から"))->setData(QVariant::fromValue(MergeSource::CurrentKifu));
    mergeMenu->addAction(tr("棋譜ファイルから"))->setData(QVariant::fromValue(MergeSource::KifuFile));
    mergeMenu->addSeparator();
    mergeMenu->addAction(tr("複数の棋譜から..."))->setData(QVariant::fromValue(MergeSource::KifuFiles));
    mergeMenu->addAction(tr("定跡ファイルから..."))->setData(QVariant::fromValue(MergeSource::BookFile));
    m_mergeButton->setMenu(mergeMenu);
    connect(mergeMenu, &QMenu::triggered, this, &JosekiToolBar::onMergeMenuTriggered);
    m_expandButton = makeToolButton(tr("棋譜に展開..."), tr("表示中の局面から定跡手をたどり、棋譜の変化として足す"), this);
    m_expandButton->setObjectName(QStringLiteral("josekiExpand"));
    m_treeButton = makeToolButton(tr("定跡ツリー"), tr("定跡ツリードックを表示する"), this);
    m_treeButton->setObjectName(QStringLiteral("josekiTree"));
    m_studyButton = makeToolButton(tr("定跡学習…"), tr("有名な定跡や囲いを解説とドリルで学ぶ"), this);
    m_studyButton->setObjectName(QStringLiteral("josekiStudy"));
    m_recordBoardMovesCheckBox = new QCheckBox(tr("盤の手を登録"), this);
    m_recordBoardMovesCheckBox->setObjectName(QStringLiteral("josekiRecordBoardMoves"));
    m_recordBoardMovesCheckBox->setToolTip(tr("盤で指した手と対局で指された手（人間・エンジンとも）を、指す前の局面の定跡手として"
                                              "登録する（登録済みの手は変えない。局面編集の手は登録しない。"
                                              "アプリを起動し直すとオフに戻る）"));
    m_stopButton = makeToolButton(tr("■ 停止"), tr("定跡表示を停止/再開"), this);
    m_stopButton->setCheckable(true);
    operationGroupLayout->addWidget(m_addMoveButton);
    operationGroupLayout->addWidget(m_undoButton);
    operationGroupLayout->addWidget(m_mergeButton);
    operationGroupLayout->addWidget(m_expandButton);
    operationGroupLayout->addWidget(m_treeButton);
    operationGroupLayout->addWidget(m_studyButton);
    operationGroupLayout->addWidget(m_recordBoardMovesCheckBox);
    operationGroupLayout->addWidget(m_stopButton);
    connect(m_addMoveButton, &QPushButton::clicked, this, &JosekiToolBar::addMoveRequested);
    connect(m_undoButton, &QPushButton::clicked, this, &JosekiToolBar::undoRequested);
    connect(m_expandButton, &QPushButton::clicked, this, &JosekiToolBar::expandRequested);
    connect(m_treeButton, &QPushButton::clicked, this, &JosekiToolBar::treeRequested);
    connect(m_studyButton, &QPushButton::clicked, this, &JosekiToolBar::studyRequested);
    ActionBinding::bindCheckable(m_recordBoardMovesCheckBox, m_actions.recordBoardMoves);
    connect(m_stopButton, &QPushButton::clicked, this, &JosekiToolBar::onStopButtonClicked);
    return operationGroup;
}

QWidget *JosekiToolBar::buildDisplayGroup(FontSizeHelper *fontHelper)
{
    QHBoxLayout *displayGroupLayout = nullptr;
    QWidget *displayGroup = makeGroup(&displayGroupLayout);
    m_fontDecreaseButton = new QPushButton(this);
    m_fontDecreaseButton->setObjectName(QStringLiteral("josekiFontDecrease"));
    m_fontIncreaseButton = new QPushButton(this);
    m_fontIncreaseButton->setObjectName(QStringLiteral("josekiFontIncrease"));
    // 定跡ウィンドウの操作の列は大きめのボタンなので、ダイアログと同じ大きさにする
    new FontSizeControl(m_fontDecreaseButton, m_fontIncreaseButton, fontHelper, FontSizeControl::Sizing::Dialog);
    for (auto *button : {m_fontDecreaseButton, m_fontIncreaseButton})
        AppTheme::setRole(button, AppTheme::Role::PanelToolCompact);
    m_autoLoadCheckBox = new QCheckBox(tr("自動読込"), this);
    m_autoLoadCheckBox->setToolTip(tr("定跡ウィンドウ表示時に前回のファイルを自動で読み込む"));
    m_autoLoadCheckBox->setChecked(m_session->autoLoadEnabled());
    m_boardArrowsCheckBox = new QCheckBox(tr("盤に矢印"), this);
    m_boardArrowsCheckBox->setObjectName(QStringLiteral("josekiBoardArrows"));
    m_boardArrowsCheckBox->setToolTip(tr("表示中の局面の定跡手を盤に矢印で表示する（「表示」メニューの「盤に定跡手を表示」と同じ）"));
    displayGroupLayout->addWidget(m_fontDecreaseButton);
    displayGroupLayout->addWidget(m_fontIncreaseButton);
    displayGroupLayout->addWidget(m_autoLoadCheckBox);
    displayGroupLayout->addWidget(m_boardArrowsCheckBox);
    connect(m_autoLoadCheckBox, &QCheckBox::toggled, this, &JosekiToolBar::autoLoadToggled);
    ActionBinding::bindCheckable(m_boardArrowsCheckBox, m_actions.boardArrows);
    return displayGroup;
}

void JosekiToolBar::sync(const View &view)
{
    const bool busy = m_session->isBusy();
    const bool readOnly = m_session->isReadOnly();
    const bool canEdit = m_session->canEdit();
    const bool displayed = m_actions.display->isChecked();

    m_openButton->setEnabled(!busy);
    m_newButton->setEnabled(!busy);
    m_saveButton->setEnabled(!busy && !readOnly && m_session->isModified());
    m_saveAsButton->setEnabled(!busy && !readOnly);
    m_recentButton->setEnabled(!busy);
    m_mergeButton->setEnabled(canEdit);
    m_addMoveButton->setEnabled(canEdit && view.hasPosition);
    m_expandButton->setEnabled(view.canExpand);
    syncUndo();

    // 空の定跡でも、停止していれば再開できるように出しておく
    m_stopButton->setVisible(!m_session->isEmpty() || !displayed);
    m_stopButton->setChecked(!displayed);
    m_stopButton->setText(displayed ? tr("■ 停止") : tr("▶ 再開"));
}

void JosekiToolBar::syncUndo()
{
    m_undoButton->setEnabled(m_session->canUndo());
    const QString desc = m_session->undoText();
    const QString shortcut = QKeySequence(QKeySequence::Undo).toString(QKeySequence::NativeText);
    const QString tip = desc.isEmpty()
        ? (shortcut.isEmpty() ? tr("直前の定跡の変更を元に戻す") : tr("直前の定跡の変更を元に戻す (%1)").arg(shortcut))
        : (shortcut.isEmpty() ? tr("元に戻す: %1").arg(desc) : tr("元に戻す: %1 (%2)").arg(desc, shortcut));
    m_undoButton->setToolTip(plainToolTip(tip));
}

void JosekiToolBar::fitButtonHeights()
{
    const QList<QAbstractButton *> buttons = {m_newButton, m_openButton, m_saveButton, m_saveAsButton,
        m_recentButton, m_addMoveButton, m_undoButton, m_mergeButton, m_expandButton, m_treeButton, m_studyButton,
        m_stopButton, m_fontDecreaseButton, m_fontIncreaseButton};
    int height = qMax(28, m_newButton->fontMetrics().height() + 8);
    for (QAbstractButton *button : buttons) height = qMax(height, button->sizeHint().height());
    for (QAbstractButton *button : buttons) button->setFixedHeight(height);
}

void JosekiToolBar::onRecentFilesChanged() { m_recentFilesMenu->setFiles(m_session->recentFiles()); }

void JosekiToolBar::onMergeMenuTriggered(QAction *action)
{
    emit mergeRequested(action->data().value<MergeSource>());
}

void JosekiToolBar::onStopButtonClicked(bool stopped) { m_actions.display->setChecked(!stopped); }
