/// @file josekistudyuicontroller.cpp
/// @brief 定跡学習の起動・定跡ファイル暗記・戦型自動判定表示・メイン画面連携・操作可否ガード実装

#include "josekistudyuicontroller.h"

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "appsettings.h"
#include "josekibookdrillsetupdialog.h"
#include "josekibooksession.h"
#include "josekibookstudysource.h"
#include "josekicoursecatalog.h"
#include "josekicoursedialog.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "kifubranchnode.h"
#include "kifufilecontroller.h"
#include "kifunavigationstate.h"
#include "notationstyle.h"
#include "operationpolicy.h"
#include "piecesoundplayer.h"

#include <QAction>
#include <QFileInfo>
#include <QLocale>
#include <QMenu>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>

JosekiStudyUiController::JosekiStudyUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    setupOpeningIndicator();
}

QToolButton* JosekiStudyUiController::openingIndicatorButton() const
{
    return m_openingButton;
}

void JosekiStudyUiController::setupOpeningIndicator()
{
    if (!m_deps.statusBar || !m_deps.navState) return;

    auto* btn = new QToolButton(m_deps.statusBar);
    btn->setObjectName(QStringLiteral("josekiOpeningIndicatorButton"));
    btn->setAutoRaise(true);
    btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    btn->setCursor(Qt::PointingHandCursor);
    btn->hide();
    connect(btn, &QToolButton::clicked, this, &JosekiStudyUiController::onOpeningIndicatorClicked);
    m_deps.statusBar->addPermanentWidget(btn);
    m_openingButton = btn;

    connect(m_deps.navState, &KifuNavigationState::changed,
            this, &JosekiStudyUiController::updateOpeningIndicator);
    if (m_deps.activity) {
        connect(m_deps.activity, &AppActivityState::changed,
                this, &JosekiStudyUiController::updateOpeningIndicator);
    }
}

void JosekiStudyUiController::ensureDetectorBuilt()
{
    if (m_detectorBuilt) return;
    JosekiCourseCatalog catalog;
    catalog.reload();
    m_detector.buildFromCatalog(catalog);
    m_detectorBuilt = true;
}

void JosekiStudyUiController::reloadOpeningDetector()
{
    m_detectorBuilt = false;
    updateOpeningIndicator();
}

void JosekiStudyUiController::setMainWindowHandoffs(std::function<void(Turn)> openShidareMatchFromCurrent,
                                                    std::function<void()> showConsiderationDock)
{
    m_openShidareMatch = std::move(openShidareMatchFromCurrent);
    m_showConsiderationDock = std::move(showConsiderationDock);
}

bool JosekiStudyUiController::canOpenStudy() const
{
    return !m_deps.operationPolicy || m_deps.operationPolicy->capabilities().canOpenJosekiStudy;
}

bool JosekiStudyUiController::allowsOpeningHint() const
{
    return !m_deps.operationPolicy || m_deps.operationPolicy->allowsMoveAdvice();
}

QString JosekiStudyUiController::currentMainSfen() const
{
    return m_deps.navState ? m_deps.navState->currentSfen() : QString();
}

QString JosekiStudyUiController::currentLocaleCode() const
{
    const QStringList sys = QLocale::system().uiLanguages();
    const QString resolved = NotationStyle::resolveLanguage(
        AppSettings::language(), sys.isEmpty() ? QLocale::system().name() : sys.first());
    if (resolved == QLatin1String("ja_JP")) return QStringLiteral("ja");
    if (resolved == QLatin1String("zh_CN")) return QStringLiteral("zh-CN");
    if (resolved == QLatin1String("zh_TW")) return QStringLiteral("zh-TW");
    return QStringLiteral("en");
}

void JosekiStudyUiController::updateOpeningIndicator()
{
    if (!m_openingButton || !m_deps.navState) return;

    if (!allowsOpeningHint()) {
        m_lastDetection = {};
        m_openingButton->hide();
        return;
    }

    const int currentPly = m_deps.navState->currentPly();
    const QList<KifuBranchNode*> path = m_deps.navState->selectedPath();
    QStringList sfens;
    sfens.reserve(qMax(1, currentPly + 1));
    for (const KifuBranchNode* node : path) {
        if (!node || node->isTerminal()) continue;
        if (node->ply() > currentPly) break;
        sfens.append(node->sfen());
    }
    if (sfens.isEmpty()) {
        m_lastDetection = {};
        m_openingButton->hide();
        return;
    }

    ensureDetectorBuilt();
    m_lastDetection = m_detector.detect(sfens, currentLocaleCode());
    if (m_lastDetection.isEmpty()) {
        m_openingButton->hide();
        return;
    }

    QString label;
    if (m_lastDetection.opening && m_lastDetection.castle) {
        label = tr("戦型: %1・%2").arg(m_lastDetection.opening->title, m_lastDetection.castle->title);
    } else if (m_lastDetection.opening) {
        label = tr("戦型: %1").arg(m_lastDetection.opening->title);
    } else if (m_lastDetection.castle) {
        label = tr("囲い: %1").arg(m_lastDetection.castle->title);
    }
    label.replace(QLatin1Char('&'), QStringLiteral("&&"));

    const bool clickable = canOpenStudy();
    m_openingButton->setText(label);
    m_openingButton->setEnabled(clickable);
    m_openingButton->setToolTip(clickable
        ? tr("クリックすると定跡学習で該当コースを開きます。")
        : tr("現在の動作モードでは定跡学習を開けません。"));
    m_openingButton->show();
}

void JosekiStudyUiController::onOpeningIndicatorClicked()
{
    if (!canOpenStudy() || m_lastDetection.isEmpty()) return;

    if (m_lastDetection.opening && m_lastDetection.castle) {
        QMenu menu(m_openingButton);
        QString openLabel = tr("「%1」を学ぶ…").arg(m_lastDetection.opening->title);
        openLabel.replace(QLatin1Char('&'), QStringLiteral("&&"));
        QAction* actOpen = menu.addAction(openLabel);
        actOpen->setData(m_lastDetection.opening->storageId);
        QString castleLabel = tr("「%1」を学ぶ…").arg(m_lastDetection.castle->title);
        castleLabel.replace(QLatin1Char('&'), QStringLiteral("&&"));
        QAction* actCastle = menu.addAction(castleLabel);
        actCastle->setData(m_lastDetection.castle->storageId);
        connect(&menu, &QMenu::triggered, this, &JosekiStudyUiController::onOpeningMenuActionTriggered);
        menu.exec(m_openingButton->mapToGlobal(QPoint(0, -menu.sizeHint().height())));
        return;
    }

    const QString targetId = m_lastDetection.opening
        ? m_lastDetection.opening->storageId
        : m_lastDetection.castle->storageId;
    openCourseDialogForCourse(targetId);
}

void JosekiStudyUiController::onOpeningMenuActionTriggered(QAction* action)
{
    if (!action) return;
    const QString storageId = action->data().toString();
    if (!storageId.isEmpty()) openCourseDialogForCourse(storageId);
}

JosekiStudyDialog::MainWindowHandoff JosekiStudyUiController::buildHandoff()
{
    JosekiStudyDialog::MainWindowHandoff handoff;
    if (m_deps.kifuFileController && m_openShidareMatch) {
        handoff.playFromPosition = [this](const QString& sfen, Turn side) {
            return requestPlayFromPosition(sfen, side);
        };
    }
    if (m_deps.kifuFileController && m_showConsiderationDock) {
        handoff.considerPosition = [this](const QString& sfen) {
            return requestConsiderPosition(sfen);
        };
    }
    return handoff;
}

bool JosekiStudyUiController::applyPositionToMainWindow(const QString& sfen)
{
    if (sfen.isEmpty() || !m_deps.kifuFileController) return false;
    if (m_deps.operationPolicy && !m_deps.operationPolicy->capabilities().canReplaceRecord) return false;
    if (!m_deps.kifuFileController->canReplaceRecord()) return false;
    if (!m_deps.kifuFileController->confirmDiscardUnsaved()) return false;
    return m_deps.kifuFileController->applySfenPosition(sfen);
}

bool JosekiStudyUiController::requestPlayFromPosition(const QString& sfen, Turn learnerSide)
{
    if (!applyPositionToMainWindow(sfen)) return false;
    m_pendingHandoff = PendingHandoff::PlayShidare;
    m_pendingHumanSide = learnerSide;
    QTimer::singleShot(0, this, &JosekiStudyUiController::dispatchPendingHandoff);
    return true;
}

bool JosekiStudyUiController::requestConsiderPosition(const QString& sfen)
{
    if (!applyPositionToMainWindow(sfen)) return false;
    m_pendingHandoff = PendingHandoff::Consider;
    QTimer::singleShot(0, this, &JosekiStudyUiController::dispatchPendingHandoff);
    return true;
}

void JosekiStudyUiController::dispatchPendingHandoff()
{
    const PendingHandoff kind = m_pendingHandoff;
    m_pendingHandoff = PendingHandoff::None;
    if (kind == PendingHandoff::PlayShidare && m_openShidareMatch) {
        m_openShidareMatch(m_pendingHumanSide);
    } else if (kind == PendingHandoff::Consider && m_showConsiderationDock) {
        m_showConsiderationDock();
    }
}

void JosekiStudyUiController::openCourseDialog()
{
    openCourseDialogForCourse({});
}

void JosekiStudyUiController::openCourseDialogForCourse(const QString& storageId)
{
    if (!canOpenStudy()) return;

    JosekiCourseDialog dialog(m_deps.parentWidget);
    dialog.setBookDrillContext(m_deps.josekiBook, [this]() { return currentMainSfen(); });
    dialog.setMainWindowHandoff(buildHandoff());
    if (!storageId.isEmpty()) dialog.selectCourseByStorageId(storageId);
    if (auto* player = m_deps.pieceSoundPlayer) {
        connect(&dialog, &JosekiCourseDialog::movePlayed, player, &PieceSoundPlayer::playMoveSound);
    }
    connect(&dialog, &JosekiCourseDialog::catalogChanged,
            this, &JosekiStudyUiController::reloadOpeningDetector);
    dialog.exec();
}

void JosekiStudyUiController::openBookDrillFromPosition(const QString& startSfen)
{
    if (!canOpenStudy() || !m_deps.josekiBook || m_deps.josekiBook->isEmpty()) return;

    const QString path = m_deps.josekiBook->filePath();
    const QString title = path.isEmpty() ? tr("開いている定跡") : QFileInfo(path).fileName();
    const QString effectiveStart = startSfen.isEmpty() ? currentMainSfen() : startSfen;

    const JosekiBookView snapshot = m_deps.josekiBook->snapshot();
    JosekiBookDrillSetupDialog setup(snapshot, title, effectiveStart, m_deps.parentWidget);
    if (setup.exec() != QDialog::Accepted) return;

    JosekiStudyProgressRepository progressRepo;
    progressRepo.open();

    JosekiStudyDialog studyDialog(m_deps.parentWidget);
    studyDialog.setMainWindowHandoff(buildHandoff());
    if (auto* player = m_deps.pieceSoundPlayer) {
        connect(&studyDialog, &JosekiStudyDialog::movePlayed, player, &PieceSoundPlayer::playMoveSound);
    }
    auto source = std::make_unique<JosekiBookStudySource>(snapshot, setup.selectedOptions());
    studyDialog.setCustomSource(std::move(source), &progressRepo,
                                JosekiStudySession::Mode::Drill, setup.selectedReplyMode());
    studyDialog.exec();
}
