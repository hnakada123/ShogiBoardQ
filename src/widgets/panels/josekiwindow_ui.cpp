/// @file josekiwindow_ui.cpp
/// @brief 定跡ウィンドウのツールバー・情報行・表の UI 構築

#include "josekiwindow.h"

#include "actionbinding.h"
#include "apptheme.h"
#include "automationmeta.h"
#include "columnwidthmemory.h"
#include "elidelabel.h"
#include "flowlayout.h"
#include "fontsizecontrol.h"
#include "josekisettings.h"
#include "josekitablemodel.h"
#include "josekitableview.h"
#include "recentfilesmenu.h"

#include <QAction>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>

namespace {

QPushButton *makeToolButton(const QString &text, const QString &toolTip, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setToolTip(toolTip);
    AppTheme::setRole(button, AppTheme::Role::PanelToolCompact);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return button;
}

QWidget *makeInlineGroup(QWidget *parent, QHBoxLayout **layout)
{
    auto *group = new QWidget(parent);
    *layout = new QHBoxLayout(group);
    (*layout)->setContentsMargins(0, 0, 0, 0);
    (*layout)->setSpacing(3);
    return group;
}

} // namespace

QWidget *JosekiWindow::buildFileGroup()
{
    QHBoxLayout *fileGroupLayout = nullptr;
    QWidget *fileGroup = makeInlineGroup(this, &fileGroupLayout);
    m_newButton = makeToolButton(tr("新規"), tr("新しい空の定跡ファイルを作成"), this);
    m_newButton->setIcon(QIcon(QStringLiteral(":/images/actions/actionNewGame.svg")));
    m_openButton = makeToolButton(tr("開く"), tr("定跡ファイル(.db / .ybb / .sbk / .bin)を開く"), this);
    m_openButton->setIcon(QIcon(QStringLiteral(":/images/actions/actionOpenKifuFile.svg")));
    m_saveButton = makeToolButton(tr("保存"), tr("現在のファイルに上書き保存"), this);
    m_saveButton->setIcon(QIcon(QStringLiteral(":/images/actions/actionSave.svg")));
    m_saveButton->setEnabled(false);
    m_saveAsButton = makeToolButton(tr("別名保存"), tr("別の名前で保存"), this);
    m_saveAsButton->setIcon(QIcon(QStringLiteral(":/images/actions/actionSaveAs.svg")));
    m_recentButton = makeToolButton(tr("履歴"), tr("最近使ったファイルを開く"), this);
    auto *recentMenu = new QMenu(this);
    recentMenu->setObjectName(QStringLiteral("josekiRecentMenu"));
    AutomationMeta::exposeMenu(recentMenu);
    m_recentButton->setMenu(recentMenu);
    m_recentFilesMenu = new RecentFilesMenu(recentMenu);
    for (auto *button : {m_newButton, m_openButton, m_saveButton, m_saveAsButton, m_recentButton})
        fileGroupLayout->addWidget(button);
    connect(m_newButton, &QPushButton::clicked, this, &JosekiWindow::newBookRequested);
    connect(m_openButton, &QPushButton::clicked, this, &JosekiWindow::openBookRequested);
    connect(m_saveButton, &QPushButton::clicked, this, &JosekiWindow::saveBookRequested);
    connect(m_saveAsButton, &QPushButton::clicked, this, &JosekiWindow::saveBookAsRequested);
    return fileGroup;
}

QWidget *JosekiWindow::buildOperationGroup()
{
    QHBoxLayout *operationGroupLayout = nullptr;
    QWidget *operationGroup = makeInlineGroup(this, &operationGroupLayout);
    m_addMoveButton = makeToolButton(tr("＋追加"), tr("現在の局面に定跡手を追加"), this);
    m_undoButton = makeToolButton(tr("元に戻す"), tr("直前の定跡の変更を元に戻す"), this);
    m_undoButton->setObjectName(QStringLiteral("josekiUndo"));
    m_undoButton->setEnabled(false);
    m_undoShortcutAction = new QAction(tr("元に戻す"), this);
    m_undoShortcutAction->setShortcuts(QKeySequence::Undo);
    m_undoShortcutAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_undoShortcutAction->setEnabled(false);
    addAction(m_undoShortcutAction);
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
    connect(mergeMenu, &QMenu::triggered, this, &JosekiWindow::onMergeMenuTriggered);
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
    connect(m_addMoveButton, &QPushButton::clicked, this, &JosekiWindow::onAddMoveButtonClicked);
    connect(m_undoButton, &QPushButton::clicked, this, &JosekiWindow::undoRequested);
    connect(m_undoShortcutAction, &QAction::triggered, this, &JosekiWindow::undoRequested);
    connect(m_expandButton, &QPushButton::clicked, this, &JosekiWindow::onExpandButtonClicked);
    connect(m_treeButton, &QPushButton::clicked, this, &JosekiWindow::treeRequested);
    connect(m_studyButton, &QPushButton::clicked, this, &JosekiWindow::studyRequested);
    ActionBinding::bindCheckable(m_recordBoardMovesCheckBox, m_actions.recordBoardMoves);
    connect(m_actions.recordBoardMoves, &QAction::toggled, this, &JosekiWindow::onSessionStateChanged);
    connect(m_stopButton, &QPushButton::clicked, this, &JosekiWindow::onStopButtonClicked);
    connect(m_actions.display, &QAction::toggled, this, &JosekiWindow::onDisplayToggled);
    return operationGroup;
}

QWidget *JosekiWindow::buildDisplayGroup()
{
    QHBoxLayout *displayGroupLayout = nullptr;
    QWidget *displayGroup = makeInlineGroup(this, &displayGroupLayout);
    m_fontDecreaseButton = new QPushButton(this);
    m_fontDecreaseButton->setObjectName(QStringLiteral("josekiFontDecrease"));
    m_fontIncreaseButton = new QPushButton(this);
    m_fontIncreaseButton->setObjectName(QStringLiteral("josekiFontIncrease"));
    // 定跡ウィンドウの操作の列は大きめのボタンなので、ダイアログと同じ大きさにする
    new FontSizeControl(m_fontDecreaseButton, m_fontIncreaseButton, &m_fontHelper, FontSizeControl::Sizing::Dialog);
    for (auto *button : {m_fontDecreaseButton, m_fontIncreaseButton})
        AppTheme::setRole(button, AppTheme::Role::PanelToolCompact);
    m_autoLoadCheckBox = new QCheckBox(tr("自動読込"), this);
    m_autoLoadCheckBox->setToolTip(tr("定跡ウィンドウ表示時に前回のファイルを自動で読み込む"));
    m_autoLoadCheckBox->setChecked(true);
    m_boardArrowsCheckBox = new QCheckBox(tr("盤に矢印"), this);
    m_boardArrowsCheckBox->setObjectName(QStringLiteral("josekiBoardArrows"));
    m_boardArrowsCheckBox->setToolTip(tr("表示中の局面の定跡手を盤に矢印で表示する（「表示」メニューの「盤に定跡手を表示」と同じ）"));
    displayGroupLayout->addWidget(m_fontDecreaseButton);
    displayGroupLayout->addWidget(m_fontIncreaseButton);
    displayGroupLayout->addWidget(m_autoLoadCheckBox);
    displayGroupLayout->addWidget(m_boardArrowsCheckBox);
    connect(&m_fontHelper, &FontSizeHelper::fontSizeChanged, this, &JosekiWindow::applyFontSize);
    connect(m_autoLoadCheckBox, &QCheckBox::toggled, this, &JosekiWindow::onAutoLoadToggled);
    ActionBinding::bindCheckable(m_boardArrowsCheckBox, m_actions.boardArrows);
    return displayGroup;
}

QWidget *JosekiWindow::buildToolbar()
{
    auto *toolbar = new QWidget(this);
    // 枠付きグループボックスを排し、1段のフラットな操作列にまとめる（狭い幅ではグループ単位で折り返す）
    auto *toolbarLayout = new FlowLayout(toolbar, 0, 8, 4);
    toolbarLayout->addWidget(buildFileGroup());
    toolbarLayout->addWidget(buildOperationGroup());
    toolbarLayout->addWidget(buildDisplayGroup());
    return toolbar;
}

void JosekiWindow::setupUi()
{
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 4, 6, 4);
    mainLayout->setSpacing(4);
    mainLayout->addWidget(buildToolbar());

    // --- 局面情報（1行コンパクト表示。ファイルパス・読込状態は下端ステータスバーへ集約する） ---
    auto *positionInfoLayout = new QHBoxLayout();
    positionInfoLayout->setContentsMargins(2, 0, 2, 0);
    positionInfoLayout->setSpacing(6);
    positionInfoLayout->addWidget(new QLabel(tr("局面:"), this));
    m_positionSummaryLabel = new QLabel(tr("(未設定)"), this);
    AppTheme::setRole(m_positionSummaryLabel, AppTheme::Role::AccentBoldText);
    positionInfoLayout->addWidget(m_positionSummaryLabel);
    // SFEN は局面の行の中に置き、表の位置を動かさない。行が足りなければ SFEN から省略する
    m_sfenLabel = new ElideLabel(this);
    m_sfenLabel->setObjectName(QStringLiteral("josekiSfen"));
    AppTheme::setRole(m_sfenLabel, AppTheme::Role::MutedText);
    positionInfoLayout->addWidget(m_sfenLabel, 1);
    m_copySfenButton = makeToolButton(tr("コピー"), tr("局面のSFENをコピー"), this);
    m_copySfenButton->setObjectName(QStringLiteral("josekiCopySfen"));
    m_copySfenButton->setEnabled(false);
    positionInfoLayout->addWidget(m_copySfenButton);
    m_registeredPliesLabel = new QLabel(this);
    m_registeredPliesLabel->setObjectName(QStringLiteral("josekiRegisteredPlies"));
    m_registeredPliesLabel->setVisible(false);
    positionInfoLayout->addWidget(m_registeredPliesLabel);
    m_deviationButton = new QPushButton(this);
    m_deviationButton->setObjectName(QStringLiteral("josekiDeviation"));
    m_deviationButton->setFlat(true);
    m_deviationButton->setCursor(Qt::PointingHandCursor);
    m_deviationButton->setStyleSheet(QStringLiteral("QPushButton { color: #cc6600; text-align: left; border: none; }"
                                                    "QPushButton:disabled { color: #228b22; }"));
    m_deviationButton->setVisible(false);
    positionInfoLayout->addWidget(m_deviationButton);
    positionInfoLayout->addStretch();
    mainLayout->addLayout(positionInfoLayout);

    // --- 定跡手の表（ボタンの列・右クリックの操作は rowActionRequested で受ける） ---
    m_tableView = new JosekiTableView(m_model, this);
    m_tableView->setActionAvailability(std::bind(&JosekiWindow::isRowActionAvailable, this,
                                                 std::placeholders::_1, std::placeholders::_2));
    mainLayout->addWidget(m_tableView, 1);
    // 列幅は利用者がドラッグした列だけ保存する（文字の大きさに合わせた幅は保存しない。最後の列は残りの幅に伸ばす）
    QHeaderView *header = m_tableView->horizontalHeader();
    m_columnWidths = new ColumnWidthMemory(header, JosekiSettings::josekiWindowColumnWidths(), JosekiTableModel::ColumnCount);

    // --- 状態表示（ファイルパス・件数サマリ・読込/未保存バッジを1行に集約） ---
    auto *statusFrame = new QFrame(this);
    statusFrame->setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
    auto *statusLayout = new QHBoxLayout(statusFrame);
    statusLayout->setContentsMargins(8, 2, 8, 2);
    statusLayout->setSpacing(8);
    statusLayout->addWidget(new QLabel(tr("ファイル:"), statusFrame));
    m_filePathLabel = new QLabel(tr("未選択"), statusFrame);
    AppTheme::setRole(m_filePathLabel, AppTheme::Role::MutedText);
    m_filePathLabel->setTextFormat(Qt::PlainText);
    m_filePathLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_filePathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusLayout->addWidget(m_filePathLabel, 1);
    auto *sep = new QLabel(QStringLiteral("|"), statusFrame);
    AppTheme::setRole(sep, AppTheme::Role::MutedText);
    statusLayout->addWidget(sep);
    m_statusLabel = new QLabel(statusFrame);
    m_statusLabel->setTextFormat(Qt::PlainText);  // 局面数・定跡件数・処理状態
    statusLayout->addWidget(m_statusLabel);
    m_fileStatusLabel = new QLabel(statusFrame);
    m_fileStatusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusLayout->addWidget(m_fileStatusLabel);
    mainLayout->addWidget(statusFrame);

    m_noticeLabel = new QLabel(tr("※ 追加・編集・削除後は「保存」ボタンで定跡ファイルに保存してください"), this);
    AppTheme::setRole(m_noticeLabel, AppTheme::Role::WarningText);
    mainLayout->addWidget(m_noticeLabel);

    connect(m_copySfenButton, &QPushButton::clicked, this, &JosekiWindow::onCopySfenClicked);
    connect(m_deviationButton, &QPushButton::clicked, this, &JosekiWindow::onDeviationClicked);
    connect(m_tableView, &JosekiTableView::rowActionRequested, this, &JosekiWindow::onRowActionRequested);

    updateRecentFilesMenu();
    syncUiState();
}
