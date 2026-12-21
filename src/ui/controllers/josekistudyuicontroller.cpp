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

#include <algorithm>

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

    QString label = openingIndicatorText();
    label.replace(QLatin1Char('&'), QStringLiteral("&&"));

    const bool clickable = canOpenStudy();
    m_openingButton->setText(label);
    m_openingButton->setEnabled(clickable);
    m_openingButton->setToolTip(clickable
        ? tr("クリックすると定跡学習で該当コースを開きます。")
        : tr("現在の動作モードでは定跡学習を開けません。"));
    m_openingButton->show();
}

QString JosekiStudyUiController::openingIndicatorText() const
{
    const auto sideText = [](const JosekiOpeningDetector::SideResult& side) {
        if (side.opening && side.castle) return tr("%1・%2", "戦法と囲い").arg(side.opening->title, side.castle->title);
        return side.opening ? side.opening->title : side.castle ? side.castle->title : QString();
    };
    const auto courseId = [](const std::optional<JosekiOpeningDetector::Match>& match) {
        return match ? match->storageId : QString();
    };

    const JosekiOpeningDetector::SideResult& black = m_lastDetection.black;
    const JosekiOpeningDetector::SideResult& white = m_lastDetection.white;
    QString text;
    if (!black.isEmpty() && !white.isEmpty() && courseId(black.opening) == courseId(white.opening)
        && courseId(black.castle) == courseId(white.castle)) {
        // 相居飛車の対称な局面など、両者が同じ戦法・囲いなら印を付けずに 1 つ
        text = sideText(black);
    } else {
        QStringList parts;
        if (!black.isEmpty()) parts.append(QStringLiteral("▲") + sideText(black));
        if (!white.isEmpty()) parts.append(QStringLiteral("△") + sideText(white));
        text = parts.size() == 2 ? tr("%1　%2", "先手と後手の戦型").arg(parts.at(0), parts.at(1)) : parts.value(0);
    }
    const bool hasOpening = black.opening.has_value() || white.opening.has_value();
    return hasOpening ? tr("戦型: %1").arg(text) : tr("囲い: %1").arg(text);
}

QList<JosekiOpeningDetector::Match> JosekiStudyUiController::detectedCourses() const
{
    QList<JosekiOpeningDetector::Match> courses;
    const auto add = [&courses](const std::optional<JosekiOpeningDetector::Match>& match) {
        if (!match) return;
        const bool known = std::any_of(courses.cbegin(), courses.cend(), [&match](const JosekiOpeningDetector::Match& m) {
            return m.storageId == match->storageId;
        });
        if (!known) courses.append(*match);
    };
    for (const Turn side : {Turn::Black, Turn::White}) {
        add(m_lastDetection.side(side).opening);
        add(m_lastDetection.side(side).castle);
    }
    return courses;
}

void JosekiStudyUiController::onOpeningIndicatorClicked()
{
    if (!canOpenStudy() || m_lastDetection.isEmpty()) return;

    const QList<JosekiOpeningDetector::Match> courses = detectedCourses();
    if (courses.size() > 1) {
        QMenu menu(m_openingButton);
        for (const JosekiOpeningDetector::Match& course : courses) {
            QString text = tr("「%1」を学ぶ…").arg(course.title);
            text.replace(QLatin1Char('&'), QStringLiteral("&&"));
            menu.addAction(text)->setData(course.storageId);
        }
        connect(&menu, &QMenu::triggered, this, &JosekiStudyUiController::onOpeningMenuActionTriggered);
        menu.exec(m_openingButton->mapToGlobal(QPoint(0, -menu.sizeHint().height())));
        return;
    }
    if (!courses.isEmpty()) openCourseDialogForCourse(courses.first().storageId);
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
