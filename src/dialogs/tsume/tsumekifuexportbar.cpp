/// @file tsumekifuexportbar.cpp
/// @brief 詰将棋の棋譜のコピーと保存の実装

#include "tsumekifuexportbar.h"

#include "dialogutils.h"
#include "kifusavedialogs.h"
#include "tsumelinereplay.h"
#include "tsumeplaycoordinator.h"
#include "tsumereplaypresenter.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QHBoxLayout>
#include <QPushButton>

#include <functional>

TsumeKifuExportBar::TsumeKifuExportBar(const TsumePlayCoordinator* coordinator, const TsumeReplayPresenter* presenter,
                                       QWidget* parent)
    : QWidget(parent)
    , m_coordinator(coordinator)
    , m_presenter(presenter)
    , m_copy(new QPushButton(tr("棋譜をコピー"), this))
    , m_save(new QPushButton(tr("棋譜を保存…"), this))
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    m_copy->setObjectName(QStringLiteral("tsumeCopyKifu"));
    m_copy->setToolTip(
        tr("表示している手順と、この問題で調べた変化を、変化付きの棋譜（KIF 形式）としてコピーします。"
           "本体の「棋譜貼り付け…」で開くと、変化をたどったり検討したりできます。"));
    m_save->setObjectName(QStringLiteral("tsumeSaveKifu"));
    m_save->setToolTip(
        tr("同じ棋譜を、詰将棋の画面を閉じずにファイルに保存します。形式は本体の「名前を付けて保存」と同じく、"
           "ファイルの種類（拡張子）で選べます。"));
    for (QPushButton* button : {m_copy, m_save}) {
        button->setAutoDefault(false);
        button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        row->addWidget(button);
    }
    connect(m_copy, &QPushButton::clicked, this, &TsumeKifuExportBar::copyKifu);
    connect(m_save, &QPushButton::clicked, this, &TsumeKifuExportBar::saveKifu);
}

void TsumeKifuExportBar::setExportEnabled(bool enabled)
{
    m_copy->setEnabled(enabled);
    m_save->setEnabled(enabled);
}

std::optional<TsumeKifuExport::Record> TsumeKifuExportBar::record() const
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    if (!m_coordinator->reviewing() || !replay->available()) return std::nullopt;
    return m_presenter->buildExaminedRecord(m_coordinator->problem().sfen, m_coordinator->problemNumber(),
                                            m_coordinator->totalPlies(), m_coordinator->session()->attackerIsBlack(),
                                            *replay);
}

void TsumeKifuExportBar::copyKifu()
{
    const std::optional<TsumeKifuExport::Record> kifu = record();
    if (!kifu) return;
    QApplication::clipboard()->setText(kifu->lines(KifuFormat::Kif).join(QLatin1Char('\n')));
    emit notice(tr("棋譜をコピーしました（調べた変化: %1）。詰将棋の画面と問題一覧を閉じてから、"
                   "本体の「編集」→「棋譜貼り付け…」で開けます。")
                    .arg(m_coordinator->replay()->examinedLines().size()));
}

void TsumeKifuExportBar::saveKifu()
{
    const std::optional<TsumeKifuExport::Record> kifu = record();
    if (!kifu) return;
    // 保存のダイアログを開いている間に手順が替わっても、開いたときの棋譜を保存する
    const qsizetype examined = m_coordinator->replay()->examinedLines().size();
    QString error;
    const QString path = KifuSaveDialogs::saveViaDialog(
        window(), std::bind(&TsumeKifuExport::Record::lines, &*kifu, std::placeholders::_1, std::placeholders::_2),
        tr("詰将棋_第%1問_%2手詰").arg(m_coordinator->problemNumber()).arg(m_coordinator->totalPlies())
            + QStringLiteral(".kifu"),
        std::bind(&TsumeKifuExport::Record::lossIn, &*kifu, std::placeholders::_1), &error);
    if (!error.isEmpty()) DialogUtils::warning(window(), tr("棋譜の保存"), error);
    if (path.isEmpty()) return;
    emit notice(tr("棋譜を保存しました（調べた変化: %1）: %2").arg(examined).arg(QDir::toNativeSeparators(path)));
    emit kifuSaved(path);
}
