/// @file josekiopeningpresenter.cpp
/// @brief 戦型・囲いの表示の実装

#include "josekiopeningpresenter.h"

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "josekicoursecatalog.h"
#include "josekicoursetext.h"
#include "kifubranchnode.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"

#include <QAction>
#include <QMenu>
#include <QStatusBar>
#include <QToolButton>

#include <algorithm>

JosekiOpeningPresenter::JosekiOpeningPresenter(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_button(new QToolButton(deps.statusBar))
{
    m_button->setObjectName(QStringLiteral("josekiOpeningIndicatorButton"));
    m_button->setAutoRaise(true);
    m_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_button->setCursor(Qt::PointingHandCursor);
    m_button->hide();
    m_deps.statusBar->addPermanentWidget(m_button);

    connect(m_button, &QToolButton::clicked, this, &JosekiOpeningPresenter::onIndicatorClicked);
    connect(m_deps.navState, &KifuNavigationState::changed, this, &JosekiOpeningPresenter::updateIndicator);
    connect(m_deps.activity, &AppActivityState::changed, this, &JosekiOpeningPresenter::updateIndicator);
}

QToolButton* JosekiOpeningPresenter::indicatorButton() const
{
    return m_button;
}

void JosekiOpeningPresenter::ensureDetectorBuilt()
{
    if (m_detectorBuilt) return;
    JosekiCourseCatalog catalog;
    catalog.reload();
    m_detector.buildFromCatalog(catalog);
    m_detectorBuilt = true;
}

void JosekiOpeningPresenter::reloadCourses()
{
    m_detectorBuilt = false;
    updateIndicator();
}

bool JosekiOpeningPresenter::canOpenStudy() const
{
    return m_deps.operationPolicy->capabilities().canOpenJosekiStudy;
}

QStringList JosekiOpeningPresenter::shownPositions() const
{
    const int currentPly = m_deps.navState->currentPly();
    const QList<KifuBranchNode*> path = m_deps.navState->selectedPath();
    QStringList sfens;
    sfens.reserve(qMax(1, currentPly + 1));
    for (const KifuBranchNode* node : path) {
        if (!node || node->isTerminal()) continue;
        if (node->ply() > currentPly) break;
        sfens.append(node->sfen());
    }
    return sfens;
}

void JosekiOpeningPresenter::updateIndicator()
{
    if (!m_button) return;

    m_lastDetection = {};
    // 手の助言になる表示を止めている間（P2P対局など）は、判定もしない
    const QStringList sfens = m_deps.operationPolicy->allowsMoveAdvice() ? shownPositions() : QStringList();
    if (!sfens.isEmpty()) {
        ensureDetectorBuilt();
        m_lastDetection = m_detector.detect(sfens, JosekiCourseText::currentLocaleCode());
    }
    if (m_lastDetection.isEmpty()) {
        m_button->hide();
        return;
    }

    QString label = indicatorText();
    label.replace(QLatin1Char('&'), QStringLiteral("&&"));

    const bool clickable = canOpenStudy();
    m_button->setText(label);
    m_button->setEnabled(clickable);
    m_button->setToolTip(clickable
        ? tr("クリックすると定跡学習で該当コースを開きます。")
        : tr("現在の動作モードでは定跡学習を開けません。"));
    m_button->show();
}

QString JosekiOpeningPresenter::indicatorText() const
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

QList<JosekiOpeningDetector::Match> JosekiOpeningPresenter::detectedCourses() const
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

void JosekiOpeningPresenter::onIndicatorClicked()
{
    if (!canOpenStudy() || m_lastDetection.isEmpty()) return;

    const QList<JosekiOpeningDetector::Match> courses = detectedCourses();
    if (courses.size() > 1) {
        QMenu menu(m_button);
        for (const JosekiOpeningDetector::Match& course : courses) {
            QString text = tr("「%1」を学ぶ…").arg(course.title);
            text.replace(QLatin1Char('&'), QStringLiteral("&&"));
            menu.addAction(text)->setData(course.storageId);
        }
        connect(&menu, &QMenu::triggered, this, &JosekiOpeningPresenter::onCourseActionTriggered);
        menu.exec(m_button->mapToGlobal(QPoint(0, -menu.sizeHint().height())));
        return;
    }
    if (!courses.isEmpty()) emit courseRequested(courses.first().storageId);
}

void JosekiOpeningPresenter::onCourseActionTriggered(QAction* action)
{
    if (!action) return;
    const QString storageId = action->data().toString();
    if (!storageId.isEmpty()) emit courseRequested(storageId);
}
