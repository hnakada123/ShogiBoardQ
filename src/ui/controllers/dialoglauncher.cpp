/// @file dialoglauncher.cpp
/// @brief メニューから開くダイアログの起動の実装

#include "dialoglauncher.h"
#include "dialogutils.h"
#include "notificationpresenter.h"
#include "piecesoundplayer.h"
#include "piecesoundsettingsdialog.h"
#include "byoyomisoundplayer.h"
#include "byoyomisoundsettingsdialog.h"

#include <QAction>
#include <QDesktopServices>
#include <QKeySequence>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QUrl>
#include <utility>

#include "applicationtranslations.h"
#include "boardappearancedialog.h"
#include "shortcutlistdialog.h"
#include "fontsettingsdialog.h"
#include "engineregistrationdialog.h"
#include "evaluationchartsettingsdialog.h"
#include "evaluationchartwidget.h"
#include "shogiview.h"
#include "jishogiscoredialog.h"
#include "shogiboard.h"
#include "tsumeshogigeneratordialog.h"
#include "tsumecollectiondialog.h"
#include "versiondialog.h"
#include "logcategories.h"

namespace {
/// 公開サイトの、表示言語のページの置き場所
QString siteRoot()
{
    const QString root = QStringLiteral("https://hnakada123.github.io/ShogiBoardQ/");
    const QString language = ApplicationTranslations::configuredLanguage();
    if (language == QLatin1String("en")) return root + QStringLiteral("en/");
    if (language == QLatin1String("zh_CN")) return root + QStringLiteral("zh-cn/");
    if (language == QLatin1String("zh_TW")) return root + QStringLiteral("zh-tw/");
    return root;
}
} // namespace

DialogLauncher::DialogLauncher(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
}

void DialogLauncher::displayVersionInformation()
{
    VersionDialog dialog(m_deps.parentWidget);
    dialog.exec();
}

void DialogLauncher::openProjectWebsite()
{
    QDesktopServices::openUrl(QUrl(siteRoot()));
}

void DialogLauncher::openGuide()
{
    QDesktopServices::openUrl(QUrl(siteRoot() + QStringLiteral("guide/")));
}

void DialogLauncher::displayShortcutList()
{
    QList<ShortcutListDialog::Section> sections;
    const auto addRows = [](ShortcutListDialog::Section& section, const QList<QAction*>& actions) {
        for (const QAction* action : actions) {
            if (!action->shortcut().isEmpty())
                section.rows.append({action->text(), action->shortcut().toString(QKeySequence::NativeText)});
        }
    };
    if (const auto* window = qobject_cast<const QMainWindow*>(m_deps.parentWidget)) {
        if (const QMenuBar* menuBar = window->menuBar()) {
            const QList<QAction*> menus = menuBar->actions();
            for (const QAction* menu : menus) {
                if (!menu->menu()) continue;
                ShortcutListDialog::Section section{menu->text(), {}};
                addRows(section, menu->menu()->actions());
                if (!section.rows.isEmpty()) sections.append(section);
            }
        }
        ShortcutListDialog::Section steps{tr("棋譜を移る"), {}};
        addRows(steps, window->actions());
        sections.append(steps);
    }
    // 入力欄やツリーが自分で受け取るキー
    const auto keys = [](const QKeySequence& sequence) { return sequence.toString(QKeySequence::NativeText); };
    sections.append({tr("棋譜コメント・ツリー"),
                     {{tr("コメントを更新する"), keys(Qt::CTRL | Qt::Key_Return)},
                      {tr("分岐ツリー・定跡ツリーで手を選ぶ"), tr("矢印キー")}}});
    ShortcutListDialog dialog(sections, m_deps.parentWidget);
    dialog.exec();
}

void DialogLauncher::displayEngineSettingsDialog()
{
    EngineRegistrationDialog dialog(m_deps.parentWidget);
    dialog.exec();
    emit engineListChanged();
}

void DialogLauncher::displayJishogiScoreDialog()
{
    auto* sv = m_deps.shogiView;
    if (!sv || !sv->board()) {
        NotificationPresenter::warning(m_deps.parentWidget, tr("エラー"), tr("盤面データがありません。"));
        return;
    }

    JishogiScoreDialog::showFor(sv->board()->position(), m_deps.parentWidget);
}

void DialogLauncher::displayTsumePlayDialog()
{
    TsumeCollectionDialog dialog(m_deps.parentWidget);
    // 詰将棋対局の指し手でも、本譜の対局と同じ駒音を鳴らす（オフなら PieceSoundPlayer 側で鳴らない）
    if (auto* player = m_deps.pieceSoundPlayer)
        connect(&dialog, &TsumeCollectionDialog::movePlayed, player, &PieceSoundPlayer::playMoveSound);
    connect(&dialog, &TsumeCollectionDialog::kifuSaved, this, &DialogLauncher::kifuSaved);
    dialog.exec();
}

void DialogLauncher::displayTsumeshogiGeneratorDialog()
{
    TsumeshogiGeneratorDialog dialog(m_deps.parentWidget);
    dialog.exec();
}

void DialogLauncher::displayPieceSoundSettingsDialog()
{
    auto* player = m_deps.pieceSoundPlayer;
    if (!player) return;

    // 変えた値はすぐに駒音に反映して試聴する（キャンセルでは開いたときの値が届く）
    PieceSoundSettingsDialog dialog(player->volume(), player->tone(), m_deps.parentWidget);
    connect(&dialog, &PieceSoundSettingsDialog::volumeChanged, player, &PieceSoundPlayer::setVolume);
    connect(&dialog, &PieceSoundSettingsDialog::toneChanged, player, &PieceSoundPlayer::setTone);
    connect(&dialog, &PieceSoundSettingsDialog::previewRequested, player, &PieceSoundPlayer::preview);
    dialog.exec();
}

void DialogLauncher::displayByoyomiSoundSettingsDialog()
{
    auto* player = m_deps.byoyomiSoundPlayer;
    if (!player) return;

    // 変えた値はすぐに秒読み音声に反映する（キャンセルでは開いたときの値が届く）
    ByoyomiSoundSettingsDialog dialog(player->volume(), player->equalizer(), player->voiceDirectory(),
                                      m_deps.parentWidget);
    connect(&dialog, &ByoyomiSoundSettingsDialog::volumeChanged, player, &ByoyomiSoundPlayer::setVolume);
    connect(&dialog, &ByoyomiSoundSettingsDialog::equalizerChanged, player, &ByoyomiSoundPlayer::setEqualizer);
    connect(&dialog, &ByoyomiSoundSettingsDialog::voiceDirectoryChanged, player, &ByoyomiSoundPlayer::setVoiceDirectory);
    connect(&dialog, &ByoyomiSoundSettingsDialog::previewRequested, player, &ByoyomiSoundPlayer::preview);
    dialog.exec();
}

void DialogLauncher::displayBoardAppearanceDialog()
{
    if (!m_appearanceDialog) {
        m_appearanceDialog = new BoardAppearanceDialog(m_deps.parentWidget);
        m_appearanceDialog->setAttribute(Qt::WA_DeleteOnClose);
    }
    DialogUtils::showWindow(m_appearanceDialog);
    m_appearanceDialog->raise();
    m_appearanceDialog->activateWindow();
}

void DialogLauncher::displayFontSettingsDialog()
{
    FontSettingsDialog dialog(m_deps.parentWidget);
    dialog.exec();
}

void DialogLauncher::displayEvaluationChartSettings()
{
    EvaluationChartWidget* chart = m_deps.evalChart;
    if (!chart) return;
    EvaluationChartSettingsDialog dialog(chart->chartSettings(), chart->axes(), chart);
    if (dialog.exec() == QDialog::Accepted) chart->setChartSettings(dialog.settings());
}
