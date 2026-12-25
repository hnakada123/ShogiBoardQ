/// @file josekistudydialog_ui.cpp
/// @brief 定跡学習ダイアログの UI 構築・サイズ計算

#include "josekistudydialog.h"

#include "apptheme.h"
#include "boardinteractioncontroller.h"
#include "boardviewerwidget.h"
#include "contentheightlistwidget.h"
#include "dialogfontscale.h"
#include "dialoglayout.h"
#include "fontsizehelper.h"
#include "josekidrillstrip.h"
#include "josekisettings.h"
#include "promotedialog.h"
#include "pvmovestrip.h"
#include "shogiview.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <functional>

void JosekiStudyDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();
    root->addWidget(buildTopBar());

    auto* body = new QHBoxLayout();
    body->setSpacing(12);

    m_viewer = new BoardViewerWidget(BoardViewerWidget::ZoomToolbar | BoardViewerWidget::ScrollArea
                                         | BoardViewerWidget::FitWindowOnZoom,
                                     BoardViewerWidget::ButtonLabels::Symbols, nullptr, this);
    m_viewer->view()->setObjectName(QStringLiteral("josekiStudyBoardView"));
    m_viewer->view()->setSquareSize(JosekiSettings::josekiStudyBoardSquareSize());
    // 盤の大きさを確定する。ウィンドウは表示時にビューアが盤に合わせて自動調整する
    m_viewer->fitToBoard();
    m_interaction = new BoardInteractionController(
        m_viewer->view(), m_viewer->board(), std::bind(&PromoteDialog::ask, this), this);
    m_interaction->setInputRoute(this);

    connect(m_viewer->view(), &ShogiView::clicked, m_interaction, &BoardInteractionController::onLeftClick);
    connect(m_viewer->view(), &ShogiView::rightClicked, m_interaction, &BoardInteractionController::onRightClick);
    connect(m_viewer->view(), &ShogiView::fieldSizeChanged, this, &JosekiStudyDialog::onBoardSizeChanged);
    connect(m_viewer, &BoardViewerWidget::boardTransformed, this, &JosekiStudyDialog::onBoardTransformed);

    body->addWidget(m_viewer, 1);
    body->addWidget(buildSidePanel(), 0);
    root->addLayout(body, 1);

    auto* footer = new QHBoxLayout();
    auto* btnDecrease = new QPushButton(QStringLiteral("A-"), this);
    auto* btnIncrease = new QPushButton(QStringLiteral("A+"), this);
    btnDecrease->setObjectName(QStringLiteral("josekiStudyFontDecrease"));
    btnIncrease->setObjectName(QStringLiteral("josekiStudyFontIncrease"));

    m_playFromHereBtn = new QPushButton(tr("この局面から対局…"), this);
    m_playFromHereBtn->setObjectName(QStringLiteral("josekiStudyPlayFromHereBtn"));
    m_playFromHereBtn->setToolTip(tr("現在の局面をメイン画面へ移し、対局開始ダイアログを開きます。"));
    AppTheme::setRole(m_playFromHereBtn, AppTheme::Role::SecondaryAction);
    connect(m_playFromHereBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onPlayFromHereClicked);
    m_playFromHereBtn->hide();

    m_considerFromHereBtn = new QPushButton(tr("メイン画面で検討"), this);
    m_considerFromHereBtn->setObjectName(QStringLiteral("josekiStudyConsiderFromHereBtn"));
    m_considerFromHereBtn->setToolTip(tr("現在の局面をメイン画面へ移し、検討タブを表示します。"));
    AppTheme::setRole(m_considerFromHereBtn, AppTheme::Role::SecondaryAction);
    connect(m_considerFromHereBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onConsiderFromHereClicked);
    m_considerFromHereBtn->hide();

    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    footer->addWidget(btnDecrease);
    footer->addWidget(btnIncrease);
    footer->addSpacing(8);
    footer->addWidget(m_playFromHereBtn);
    footer->addWidget(m_considerFromHereBtn);
    footer->addStretch();
    footer->addWidget(buttonBox);
    root->addLayout(footer);

    // ウィンドウは開くたびに盤（保存したマスの大きさ）に合わせるので、ウィンドウの大きさは保存しない
    DialogFontScale::exclude(m_viewer);
    DialogFontScale::Options fontOpts;
    fontOpts.decrease = btnDecrease;
    fontOpts.increase = btnIncrease;
    if (DialogFontScale* scale = setupFontScale(JosekiSettings::josekiStudyFontSize, fontOpts)) {
        connect(scale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &JosekiStudyDialog::onFontSizeChanged);
    }
    buildShortcuts();
    standardizeAppearance();
    fitSidePanelMetrics();
}

QWidget* JosekiStudyDialog::buildTopBar()
{
    auto* bar = new QWidget(this);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_courseLabel = new QLabel(bar);
    m_courseLabel->setTextFormat(Qt::PlainText);
    QFont bold = m_courseLabel->font();
    bold.setBold(true);
    m_courseLabel->setFont(bold);

    m_lessonCombo = new QComboBox(bar);
    m_lessonCombo->setObjectName(QStringLiteral("josekiStudyLessonCombo"));
    m_lessonCombo->setAccessibleName(tr("レッスン選択"));
    connect(m_lessonCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyDialog::onLessonComboChanged);

    m_guidedBtn = new QPushButton(tr("解説モード"), bar);
    m_guidedBtn->setObjectName(QStringLiteral("josekiStudyGuidedBtn"));
    m_guidedBtn->setCheckable(true);
    m_guidedBtn->setChecked(true);
    AppTheme::setRole(m_guidedBtn, AppTheme::Role::PanelToolPadded);
    connect(m_guidedBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGuidedModeClicked);

    m_drillBtn = new QPushButton(tr("ドリルモード"), bar);
    m_drillBtn->setObjectName(QStringLiteral("josekiStudyDrillBtn"));
    m_drillBtn->setCheckable(true);
    AppTheme::setRole(m_drillBtn, AppTheme::Role::PanelToolPadded);
    connect(m_drillBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onDrillModeClicked);

    m_replyModeCombo = new QComboBox(bar);
    m_replyModeCombo->setObjectName(QStringLiteral("josekiStudyReplyModeCombo"));
    m_replyModeCombo->setAccessibleName(tr("相手の応手"));
    m_replyModeCombo->addItems({tr("応手: 本筋"), tr("応手: ランダム"), tr("応手: 未習得優先")});
    connect(m_replyModeCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyDialog::onReplyModeChanged);

    row->addWidget(m_courseLabel);
    row->addWidget(m_lessonCombo, 1);
    row->addWidget(m_guidedBtn);
    row->addWidget(m_drillBtn);
    row->addWidget(m_replyModeCombo);
    return bar;
}

QWidget* JosekiStudyDialog::buildSidePanel()
{
    m_sidePanel = new QWidget(this);
    m_sidePanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto* layout = new QVBoxLayout(m_sidePanel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    m_goalLabel = DialogUtils::wrappedLabel(QString(), m_sidePanel);
    m_goalLabel->setObjectName(QStringLiteral("josekiStudyGoalLabel"));
    layout->addWidget(m_goalLabel);

    m_bannerFrame = new QFrame(m_sidePanel);
    m_bannerFrame->setObjectName(QStringLiteral("josekiStudyBanner"));
    m_bannerFrame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
    auto* bannerLayout = new QVBoxLayout(m_bannerFrame);
    bannerLayout->setContentsMargins(10, 6, 10, 6);
    m_bannerLabel = DialogUtils::wrappedLabel(QString(), m_bannerFrame);
    m_bannerLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    bannerLayout->addWidget(m_bannerLabel);
    layout->addWidget(m_bannerFrame);

    // 操作ボタンは解説文・反撃手順・変化リストより上に固定配置し、局面送り中に位置が動かないようにする
    buildGuidedControls(layout);
    buildDrillControls(layout);

    m_retryMissedBtn = new QPushButton(m_sidePanel);
    m_retryMissedBtn->setObjectName(QStringLiteral("josekiStudyRetryMissedBtn"));
    m_retryMissedBtn->setToolTip(tr("間違えた局面とヒントを使った局面だけを、もう一度出題します。"));
    AppTheme::setRole(m_retryMissedBtn, AppTheme::Role::SecondaryAction);
    connect(m_retryMissedBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRetryMissedClicked);

    m_nextQuestionBtn = new QPushButton(tr("次の問題へ ▶"), m_sidePanel);
    m_nextQuestionBtn->setObjectName(QStringLiteral("josekiStudyNextQuestionBtn"));
    m_nextQuestionBtn->setToolTip(tr("次の問題へ進みます（→ キー）。"));
    AppTheme::setRole(m_nextQuestionBtn, AppTheme::Role::PrimaryAction);
    connect(m_nextQuestionBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onNextQuestionClicked);

    m_leaveReviewBtn = new QPushButton(tr("レッスンに戻る"), m_sidePanel);
    m_leaveReviewBtn->setObjectName(QStringLiteral("josekiStudyLeaveReviewBtn"));
    AppTheme::setRole(m_leaveReviewBtn, AppTheme::Role::SecondaryAction);
    connect(m_leaveReviewBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onLeaveReviewClicked);
    for (auto* b : {m_nextQuestionBtn, m_retryMissedBtn, m_leaveReviewBtn}) {
        b->hide();
        layout->addWidget(b);
    }

    m_startDrillBtn = new QPushButton(tr("盤で練習する ▶"), m_sidePanel);
    m_startDrillBtn->setObjectName(QStringLiteral("josekiStudyStartDrillBtn"));
    m_startDrillBtn->setToolTip(tr("解説で見た手順を、ドリルモードで実際に指して練習します。"));
    AppTheme::setRole(m_startDrillBtn, AppTheme::Role::PrimaryAction);
    connect(m_startDrillBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onDrillModeClicked);
    m_startDrillBtn->hide();
    layout->addWidget(m_startDrillBtn);

    m_nextLessonBtn = new QPushButton(tr("次のレッスンへ ▶"), m_sidePanel);
    m_nextLessonBtn->setObjectName(QStringLiteral("josekiStudyNextLessonBtn"));
    AppTheme::setRole(m_nextLessonBtn, AppTheme::Role::PrimaryAction);
    connect(m_nextLessonBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onNextLessonClicked);
    m_nextLessonBtn->hide();
    layout->addWidget(m_nextLessonBtn);

    auto* noteBox = new QFrame(m_sidePanel);
    noteBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    AppTheme::setRole(noteBox, AppTheme::Role::PlainBox);
    auto* noteLayout = new QVBoxLayout(noteBox);
    noteLayout->setContentsMargins(10, 8, 10, 8);
    m_noteLabel = DialogUtils::wrappedLabel(QString(), noteBox);
    m_noteLabel->setObjectName(QStringLiteral("josekiStudyNoteLabel"));
    m_noteLabel->setMinimumHeight(64);
    m_noteLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    noteLayout->addWidget(m_noteLabel);
    layout->addWidget(noteBox);

    m_revealBestBtn = new QPushButton(tr("おすすめの手を見る"), m_sidePanel);
    m_revealBestBtn->setObjectName(QStringLiteral("josekiStudyRevealBestBtn"));
    AppTheme::setRole(m_revealBestBtn, AppTheme::Role::SecondaryAction);
    connect(m_revealBestBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRevealBestClicked);
    m_revealBestBtn->hide();
    layout->addWidget(m_revealBestBtn);

    buildRefutationBar(layout);
    buildDetourControls(layout);
    layout->addStretch(1);
    return m_sidePanel;
}

void JosekiStudyDialog::buildGuidedControls(QVBoxLayout* layout)
{
    m_guidedBox = new QWidget(this);
    m_guidedBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* boxLayout = new QVBoxLayout(m_guidedBox);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(8);

    m_moveStrip = new PvMoveStripArea(m_guidedBox);
    m_moveStrip->setObjectName(QStringLiteral("josekiStudyMoveStrip"));
    m_moveStrip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_moveStrip->strip(), &PvMoveStrip::positionRequested, this, &JosekiStudyDialog::onMoveStripRequested);
    boxLayout->addWidget(m_moveStrip);

    auto* navRow = new QHBoxLayout();
    m_firstBtn = new QPushButton(tr("最初"), m_guidedBox);
    m_prevBtn = new QPushButton(tr("前へ"), m_guidedBox);
    m_nextBtn = new QPushButton(tr("次へ"), m_guidedBox);
    m_lastBtn = new QPushButton(tr("最後"), m_guidedBox);
    m_firstBtn->setObjectName(QStringLiteral("josekiStudyFirstBtn"));
    m_prevBtn->setObjectName(QStringLiteral("josekiStudyPrevBtn"));
    m_nextBtn->setObjectName(QStringLiteral("josekiStudyNextBtn"));
    m_lastBtn->setObjectName(QStringLiteral("josekiStudyLastBtn"));
    for (auto* b : {m_firstBtn, m_prevBtn, m_nextBtn, m_lastBtn}) {
        AppTheme::setRole(b, AppTheme::Role::SecondaryAction);
        navRow->addWidget(b);
    }
    m_firstBtn->setToolTip(tr("開始局面へ戻ります（Home キー）。"));
    m_prevBtn->setToolTip(tr("1手戻ります（← キー）。"));
    m_nextBtn->setToolTip(tr("1手進めます（→ キー）。"));
    m_lastBtn->setToolTip(tr("最後の局面へ進みます（End キー）。"));
    connect(m_firstBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoFirst);
    connect(m_prevBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoPrevious);
    connect(m_nextBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoNext);
    connect(m_lastBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onGoLast);
    boxLayout->addLayout(navRow);

    layout->addWidget(m_guidedBox);
}

void JosekiStudyDialog::buildDetourControls(QVBoxLayout* layout)
{
    m_detourBox = new QWidget(this);
    m_detourBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto* boxLayout = new QVBoxLayout(m_detourBox);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(6);

    m_detourHeader = new QLabel(tr("この局面の変化・よくあるワナ"), m_detourBox);
    m_detourHeader->setTextFormat(Qt::PlainText);
    boxLayout->addWidget(m_detourHeader);

    m_detourList = new ContentHeightListWidget(m_detourBox);
    m_detourList->setObjectName(QStringLiteral("josekiStudyDetourList"));
    // 行の数だけの高さにし、多いときだけ一覧の中でスクロールする
    m_detourList->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // 文の長さで側面を広げない
    m_detourList->setMinimumHeight(60);
    m_detourList->setMaximumHeight(260);
    m_detourList->setSpacing(2);
    // 項目ごとのスクロールでは、1項目が一覧より高いときに続きを読めない
    m_detourList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_detourList->setWordWrap(true);
    m_detourList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_detourList, &QListWidget::itemClicked, this, &JosekiStudyDialog::onDetourItemActivated);
    boxLayout->addWidget(m_detourList);

    m_leaveDetourBtn = new QPushButton(tr("本筋へ戻る"), m_detourBox);
    m_leaveDetourBtn->setObjectName(QStringLiteral("josekiStudyLeaveDetourBtn"));
    AppTheme::setRole(m_leaveDetourBtn, AppTheme::Role::SecondaryAction);
    connect(m_leaveDetourBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onLeaveDetourClicked);
    boxLayout->addWidget(m_leaveDetourBtn);

    m_detourBox->hide();
    layout->addWidget(m_detourBox);
}

void JosekiStudyDialog::buildDrillControls(QVBoxLayout* layout)
{
    m_drillBox = new QWidget(this);
    m_drillBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* boxLayout = new QVBoxLayout(m_drillBox);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(8);

    m_drillStatsLabel = new QLabel(m_drillBox);
    m_drillStatsLabel->setObjectName(QStringLiteral("josekiStudyDrillStats"));
    m_drillStatsLabel->setTextFormat(Qt::PlainText);
    boxLayout->addWidget(m_drillStatsLabel);

    m_drillStrip = new JosekiDrillStrip(m_drillBox);
    m_drillStrip->setObjectName(QStringLiteral("josekiStudyDrillStrip"));
    boxLayout->addWidget(m_drillStrip);

    auto* actionRow = new QHBoxLayout();
    m_hintBtn = new QPushButton(tr("ヒント"), m_drillBox);
    m_hintBtn->setObjectName(QStringLiteral("josekiStudyHintBtn"));
    AppTheme::setRole(m_hintBtn, AppTheme::Role::SecondaryAction);
    connect(m_hintBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onHintClicked);

    m_restartBtn = new QPushButton(tr("最初から"), m_drillBox);
    m_restartBtn->setObjectName(QStringLiteral("josekiStudyRestartBtn"));
    AppTheme::setRole(m_restartBtn, AppTheme::Role::DangerAction);
    connect(m_restartBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRestartClicked);

    actionRow->addWidget(m_hintBtn);
    actionRow->addWidget(m_restartBtn);
    boxLayout->addLayout(actionRow);

    auto* analyzeRow = new QHBoxLayout();
    analyzeRow->setSpacing(8);
    m_analyzeOffBookBtn = new QPushButton(tr("Shidare で調べる"), m_drillBox);
    m_analyzeOffBookBtn->setObjectName(QStringLiteral("josekiStudyAnalyzeBtn"));
    m_analyzeOffBookBtn->setToolTip(tr("定跡外の手の評価値差と相手からの反撃読み筋を内蔵 Shidare で調べます。"));
    AppTheme::setRole(m_analyzeOffBookBtn, AppTheme::Role::SecondaryAction);
    connect(m_analyzeOffBookBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onAnalyzeOffBookClicked);

    m_autoAnalyzeCheck = new QCheckBox(tr("自動解析"), m_drillBox);
    m_autoAnalyzeCheck->setObjectName(QStringLiteral("josekiStudyAutoAnalyzeCheck"));
    m_autoAnalyzeCheck->setToolTip(tr("定跡外の手を指したときに自動で Shidare 解析を行います。"));
    m_autoAnalyzeCheck->setChecked(JosekiSettings::josekiStudyAutoAnalyzeDeviation());
    connect(m_autoAnalyzeCheck, &QCheckBox::toggled, this, &JosekiStudyDialog::onAutoAnalyzeToggled);

    analyzeRow->addWidget(m_analyzeOffBookBtn);
    analyzeRow->addWidget(m_autoAnalyzeCheck);
    analyzeRow->addStretch();
    boxLayout->addLayout(analyzeRow);

    layout->addWidget(m_drillBox);
}

void JosekiStudyDialog::buildRefutationBar(QVBoxLayout* layout)
{
    m_refutationBox = new QFrame(this);
    m_refutationBox->setObjectName(QStringLiteral("josekiStudyRefutationBox"));
    m_refutationBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    AppTheme::setRole(m_refutationBox, AppTheme::Role::WarningBanner);
    auto* boxLayout = new QVBoxLayout(m_refutationBox);
    boxLayout->setContentsMargins(8, 6, 8, 6);
    boxLayout->setSpacing(6);

    m_refutationLabel = DialogUtils::wrappedLabel(QString(), m_refutationBox);
    boxLayout->addWidget(m_refutationLabel);

    auto* row = new QHBoxLayout();
    m_refutationPlayBtn = new QPushButton(tr("反撃手順を盤で見る"), m_refutationBox);
    m_refutationPrevBtn = new QPushButton(tr("◀ 戻す"), m_refutationBox);
    m_refutationNextBtn = new QPushButton(tr("次へ ▶"), m_refutationBox);
    m_refutationExitBtn = new QPushButton(tr("元の局面へ"), m_refutationBox);
    for (auto* b : {m_refutationPlayBtn, m_refutationPrevBtn, m_refutationNextBtn, m_refutationExitBtn}) {
        AppTheme::setRole(b, AppTheme::Role::SecondaryAction);
        row->addWidget(b);
    }
    connect(m_refutationPlayBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onPlayRefutationClicked);
    connect(m_refutationPrevBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRefutationPrevClicked);
    connect(m_refutationNextBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onRefutationNextClicked);
    connect(m_refutationExitBtn, &QPushButton::clicked, this, &JosekiStudyDialog::onExitRefutationClicked);
    boxLayout->addLayout(row);

    m_refutationBox->hide();
    layout->addWidget(m_refutationBox);
}

void JosekiStudyDialog::buildShortcuts()
{
    // 一覧やボタンにフォーカスがあっても手順を送れるように、部品のキー処理より先に受ける
    m_firstKey = new QShortcut(QKeySequence(Qt::Key_Home), this);
    m_prevKey = new QShortcut(QKeySequence(Qt::Key_Left), this);
    m_nextKey = new QShortcut(QKeySequence(Qt::Key_Right), this);
    m_lastKey = new QShortcut(QKeySequence(Qt::Key_End), this);
    connect(m_firstKey, &QShortcut::activated, this, &JosekiStudyDialog::onGoFirst);
    connect(m_prevKey, &QShortcut::activated, this, &JosekiStudyDialog::onPreviousKey);
    connect(m_nextKey, &QShortcut::activated, this, &JosekiStudyDialog::onNextKey);
    connect(m_lastKey, &QShortcut::activated, this, &JosekiStudyDialog::onGoLast);
}

void JosekiStudyDialog::fitSidePanelMetrics()
{
    const QFontMetrics metrics(font());
    if (m_bannerLabel) m_bannerLabel->setMinimumHeight(metrics.lineSpacing() * 2);
    if (m_noteLabel) m_noteLabel->setMinimumHeight(qMax(64, metrics.lineSpacing() * 3));
    if (m_moveStrip) m_moveStrip->setFixedHeight(m_moveStrip->heightForRows(3));
    updateSidePanelWidth();
}

void JosekiStudyDialog::updateSidePanelWidth()
{
    if (!m_sidePanel) return;
    const int guidedBtnsW = m_firstBtn->sizeHint().width() + m_prevBtn->sizeHint().width()
        + m_nextBtn->sizeHint().width() + m_lastBtn->sizeHint().width() + 3 * 6;
    const int drillBtnsW = m_hintBtn->sizeHint().width() + m_restartBtn->sizeHint().width() + 6;
    const int analyzeRowW = m_analyzeOffBookBtn->sizeHint().width() + m_autoAnalyzeCheck->sizeHint().width() + 12;
    const int refutationBtnsW = m_refutationPrevBtn->sizeHint().width()
        + m_refutationNextBtn->sizeHint().width() + m_refutationExitBtn->sizeHint().width() + 2 * 6 + 16;
    const int minW = qMax(320, qMax(qMax(guidedBtnsW, drillBtnsW), qMax(analyzeRowW, refutationBtnsW)));
    m_sidePanel->setMinimumWidth(minW);
    m_sidePanel->setMaximumWidth(qMax(380, minW));
}
