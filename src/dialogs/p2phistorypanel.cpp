/// @file p2phistorypanel.cpp
/// @brief P2P対局の記録の一覧の実装

#include "p2phistorypanel.h"

#include <QAbstractTableModel>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QTableView>
#include <QVBoxLayout>

#include "boundedfile.h"
#include "dialogutils.h"
#include "networksettings.h"
#include "p2pevidenceverifier.h"
#include "p2pknownpeers.h"
#include "p2precordstore.h"
#include "p2pwindowtext.h"
#include "plaintooltip.h"

namespace {

enum Column { Date, Opponent, Side, Result, Category, ColumnCount };

QString historyTr(const char* text)
{
    return QCoreApplication::translate("P2pHistoryPanel", text);
}

std::optional<P2p::EvidenceReport> verifyFile(const QString& path)
{
    QByteArray bytes;
    if (BoundedFile::read(path, P2p::Evidence::kMaxBytes, bytes) != BoundedFile::Result::Ok) return std::nullopt;
    return P2p::EvidenceVerifier::verify(bytes);
}

struct VerifyRequest {
    QString path;
    qint64 size = -1;
    QDateTime modified;
};

} // namespace

/// P2P対局記録一覧のテーブルモデル（QTableView 用）
class P2pHistoryModel final : public QAbstractTableModel
{
public:
    explicit P2pHistoryModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent)
    {
    }

    void resetRows(QList<P2pHistoryPanel::DisplayRow> rows)
    {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }

    void updateRows(QList<P2pHistoryPanel::DisplayRow> rows)
    {
        if (rows.size() != m_rows.size()) {
            resetRows(std::move(rows));
            return;
        }
        m_rows = std::move(rows);
        if (!m_rows.isEmpty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(m_rows.size()) - 1, ColumnCount - 1));
        }
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : ColumnCount;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
        const P2pHistoryPanel::DisplayRow& row = m_rows.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            switch (index.column()) {
            case Date: return row.dateText;
            case Opponent: return row.opponentText;
            case Side: return row.sideText;
            case Result: return row.resultText;
            case Category: return row.categoryText;
            default: return {};
            }
        case Qt::ToolTipRole:
            if (index.column() == Opponent) return row.opponentToolTip;
            if (index.column() == Result) return row.resultToolTip;
            return {};
        case Qt::UserRole:
            if (index.column() == Date) return row.evidencePath;
            return {};
        case Qt::UserRole + 1:
            if (index.column() == Date) return row.gameId;
            return {};
        default:
            return {};
        }
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case Date: return historyTr("終わった日時");
        case Opponent: return historyTr("相手（表示名）");
        case Side: return historyTr("あなた");
        case Result: return historyTr("あなたの結果");
        case Category: return historyTr("記録の区分");
        default: return {};
        }
    }

    int rowForGameId(const QByteArray& gameId) const
    {
        if (gameId.isEmpty()) return -1;
        for (qsizetype i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).gameId == gameId) return static_cast<int>(i);
        }
        return -1;
    }

private:
    QList<P2pHistoryPanel::DisplayRow> m_rows;
};

P2pHistoryPanel::P2pHistoryPanel(P2pRecordStore* store, P2pKnownPeers* knownPeers, QWidget* parent)
    : QWidget(parent)
    , m_store(store)
    , m_knownPeers(knownPeers)
{
    m_verifyRunner.connectFinished(this, &P2pHistoryPanel::onVerificationFinished);

    auto* layout = new QVBoxLayout(this);
    auto* note = new QLabel(tr("「記録の区分」は証跡を検証した結果です。双方で確定した記録だけが、双方が同じ結果に同意したことを示します。"
                               "記録は思考時間の正しさ・実際にだれが指したか（人間かエンジンかは双方の申告です）・対局の日時を証明しません。"),
                            this);
    note->setWordWrap(true);
    layout->addWidget(note);
    m_model = new P2pHistoryModel(this);
    m_table = new QTableView(this);
    m_table->setModel(m_model);
    m_table->setObjectName(QStringLiteral("p2pRecordTable"));
    // 結果は自分から見た勝ち負けで出し、結果の決まらなかった対局は終わり方を出す（終わり方は、どの行でもツールチップで読める）
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // 列は中身と見出しが切れない幅に合わせ、最後の列は残りの幅まで伸ばす（resizeColumnsToContents は最後の列の伸びを外す）
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &P2pHistoryPanel::onSelectionChanged);
    layout->addWidget(m_table, 1);
    auto* buttons = new QHBoxLayout;
    m_verify = new QPushButton(tr("検証する"), this);
    m_verify->setObjectName(QStringLiteral("p2pRecordVerify"));
    m_export = new QPushButton(tr("証跡を書き出す…"), this);
    m_export->setObjectName(QStringLiteral("p2pRecordExport"));
    m_remove = new QPushButton(tr("記録を削除"), this);
    m_remove->setObjectName(QStringLiteral("p2pRecordRemove"));
    connect(m_verify, &QPushButton::clicked, this, &P2pHistoryPanel::onVerify);
    connect(m_export, &QPushButton::clicked, this, &P2pHistoryPanel::onExport);
    connect(m_remove, &QPushButton::clicked, this, &P2pHistoryPanel::onRemove);
    buttons->addWidget(m_verify);
    buttons->addWidget(m_export);
    buttons->addStretch();
    buttons->addWidget(m_remove);
    layout->addLayout(buttons);
    onSelectionChanged();
}

P2pHistoryPanel::~P2pHistoryPanel()
{
    m_verifyRunner.cancel();
}

QList<P2pHistoryPanel::DisplayRow> P2pHistoryPanel::buildDisplayRows() const
{
    QList<DisplayRow> rows;
    rows.reserve(m_entries.size());
    for (const P2pRecordStore::Entry& entry : m_entries) {
        DisplayRow row;
        row.dateText = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(entry.info.endedAt))
                           .toString(QStringLiteral("yyyy/MM/dd HH:mm"));
        row.evidencePath = entry.evidencePath;
        row.gameId = entry.gameId;

        const auto cachedIt = m_verified.constFind(entry.evidencePath);
        const bool verifiedKnown = cachedIt != m_verified.cend();
        const std::optional<P2p::EvidenceReport> report = verifiedKnown ? cachedIt->report : std::nullopt;

        QString opponent = entry.info.opponentDisplayName;
        const P2pKnownPeer* known = nullptr;
        if (report && m_knownPeers) {
            const QByteArray key = entry.info.mySide == P2p::kSideBlack ? report->whitePlayerKey : report->blackPlayerKey;
            known = m_knownPeers->find(key);
            if (known && !known->localName.isEmpty()) opponent = tr("%1（手元の名前: %2）").arg(opponent, known->localName);
        }
        // 対局したことのない相手（「相手」タブで記録を削除した相手・証跡を読めない対局）の表示名を出さない設定では、
        // ツールチップにも出さない（条件確認画面と同じ規則）
        const bool hideName = m_hideUnknownNames && !known;
        // エンジンが指した側には印を付ける（双方が開始合意で確定した申告。証跡を読めた記録だけ）
        const bool iAmBlack = entry.info.mySide == P2p::kSideBlack;
        const auto withKind = [&report](const QString& text, bool black) {
            return report && report->rules.kind(black) == P2p::PlayerKind::Engine ? tr("%1（エンジン）").arg(text) : text;
        };
        row.opponentText = withKind(hideName ? tr("名前は非表示") : opponent, !iAmBlack);
        if (!hideName) row.opponentToolTip = plainToolTip(opponent);
        row.sideText = withKind(iAmBlack ? tr("先手") : tr("後手"), iAmBlack);

        const QString ending = P2pWindowText::settlementLabel(entry.info.settlement);
        QString result = ending;
        if (verifiedKnown) {
            if (report) {
                row.categoryText = report->isValid() ? P2pWindowText::categoryText(report->category) : tr("検証に失敗");
                if (report->result) {
                    result = P2pWindowText::myOutcomeText(report->result->outcome, report->result->cause, iAmBlack);
                } else if (report->terminal) {
                    result = P2pWindowText::myOutcomeText(report->terminal->outcome, report->terminal->cause, iAmBlack);
                }
            } else {
                row.categoryText = tr("読めません");
            }
        }
        row.resultText = result;
        row.resultToolTip = plainToolTip(tr("終わり方: %1").arg(ending));
        rows.append(std::move(row));
    }
    return rows;
}

void P2pHistoryPanel::reload()
{
    m_verifyRunner.cancel();
    const QByteArray selected = selectedGameId();
    m_entries = m_store ? m_store->history() : QList<P2pRecordStore::Entry>{};

    // 証跡の検証は重いので、前に検証したときから変わった記録だけを別スレッドで検証し直す
    QHash<QString, VerifiedFile> seen;
    QList<VerifyRequest> pending;
    for (const P2pRecordStore::Entry& entry : std::as_const(m_entries)) {
        const QFileInfo file(entry.evidencePath);
        const qint64 size = file.size();
        const QDateTime modified = file.lastModified();
        const auto it = m_verified.constFind(entry.evidencePath);
        if (it != m_verified.cend() && it->size == size && it->modified == modified) {
            seen.insert(entry.evidencePath, *it);
        } else {
            pending.append(VerifyRequest{entry.evidencePath, size, modified});
        }
    }
    m_verified = std::move(seen);

    m_model->resetRows(buildDisplayRows());
    const int selectedRow = m_model->rowForGameId(selected);
    if (selectedRow >= 0) {
        m_table->selectRow(selectedRow);
        m_table->selectionModel()->setCurrentIndex(m_model->index(selectedRow, Date), QItemSelectionModel::NoUpdate);
    }
    onSelectionChanged();

    if (pending.isEmpty()) return;
    m_verifyRunner.start(
        [pending = std::move(pending)](const CancelFlag& cancel) {
            QList<VerifyBatchItem> results;
            results.reserve(pending.size());
            for (const VerifyRequest& req : pending) {
                if (isCanceled(cancel)) break;
                results.append(VerifyBatchItem{req.path, VerifiedFile{req.size, req.modified, verifyFile(req.path)}});
            }
            return results;
        },
        []() { return QList<VerifyBatchItem>{}; });
}

void P2pHistoryPanel::onVerificationFinished()
{
    const std::optional<QList<VerifyBatchItem>> batch = m_verifyRunner.takeResult();
    if (!batch || batch->isEmpty()) return;
    for (const VerifyBatchItem& item : *batch) {
        m_verified.insert(item.path, item.verified);
    }
    m_model->updateRows(buildDisplayRows());
    onSelectionChanged();
}

QString P2pHistoryPanel::selectedPath() const
{
    if (!m_table || !m_table->selectionModel()) return QString();
    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty()) return m_model->index(rows.constFirst().row(), Date).data(Qt::UserRole).toString();
    const QModelIndex idx = m_table->currentIndex();
    return idx.isValid() && m_table->selectionModel()->isRowSelected(idx.row())
        ? m_model->index(idx.row(), Date).data(Qt::UserRole).toString()
        : QString();
}

QByteArray P2pHistoryPanel::selectedGameId() const
{
    if (!m_table || !m_table->selectionModel()) return QByteArray();
    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (!rows.isEmpty()) return m_model->index(rows.constFirst().row(), Date).data(Qt::UserRole + 1).toByteArray();
    const QModelIndex idx = m_table->currentIndex();
    return idx.isValid() && m_table->selectionModel()->isRowSelected(idx.row())
        ? m_model->index(idx.row(), Date).data(Qt::UserRole + 1).toByteArray()
        : QByteArray();
}

void P2pHistoryPanel::onSelectionChanged()
{
    const bool selected = !selectedPath().isEmpty();
    for (QPushButton* b : {m_verify, m_export, m_remove}) b->setEnabled(selected);
}

void P2pHistoryPanel::onVerify()
{
    const std::optional<P2p::EvidenceReport> report = verifyFile(selectedPath());
    if (!report) {
        DialogUtils::warning(this, tr("検証"), tr("証跡ファイルを読めません。"));
        return;
    }
    const auto yesNo = [](bool ok) { return ok ? tr("はい") : tr("いいえ"); };
    QStringList lines;
    lines << tr("対局ID: %1").arg(QString::fromLatin1(report->gameId.toHex()));
    lines << tr("先手のプレイヤーID: %1").arg(P2pWindowText::playerIdText(report->blackPlayerKey));
    lines << tr("後手のプレイヤーID: %1").arg(P2pWindowText::playerIdText(report->whitePlayerKey));
    lines << tr("対局者（双方の申告）: %1").arg(P2pWindowText::playerKindsText(report->rules));
    lines << tr("プレイヤー鍵による確定が正しい: %1").arg(yesNo(report->signaturesValid && report->blackStartSigned && report->whiteStartSigned));
    lines << tr("棋譜がルールに適合: %1").arg(yesNo(report->recordLegal));
    lines << tr("自己申告時間の計算が一致: %1").arg(yesNo(report->clockArithmeticValid));
    lines << tr("結果が棋譜から決まる: %1").arg(report->terminal ? P2pWindowText::outcomeText(report->terminal->outcome, report->terminal->cause)
                                                                 : tr("いいえ"));
    lines << tr("記録の区分: %1").arg(P2pWindowText::categoryText(report->category));
    if (report->result) lines << tr("結果の識別子: %1").arg(QString::fromLatin1(report->resultDigest.toHex()));
    if (report->resultConflictsWithRecord) lines << tr("確定した結果が、棋譜から決まる結果と食い違っています。");
    if (!report->error.isEmpty()) lines << tr("問題: %1").arg(report->error);
    lines << tr("実際の思考時間・実際にだれが指したか・対局の日時は、この記録からは確かめられません。");
    DialogUtils::information(this, tr("検証"), lines.join(QLatin1Char('\n')));
}

void P2pHistoryPanel::onExport()
{
    const QString source = selectedPath();
    if (source.isEmpty()) return;
    // 証跡には双方のプレイヤーID と、対局を始めたおおよその日時が入る。人に渡すと、それがその人に伝わる
    if (!DialogUtils::confirmAction(this, tr("証跡を書き出す"),
                                    tr("証跡には、あなたと相手のプレイヤーIDと、対局を始めたおおよその日時が入っています。証跡を人に"
                                       "渡すと、それがその人に伝わります。書き出しますか？"),
                                    tr("書き出す"))) {
        return;
    }
    const QString dir = NetworkSettings::p2pExportDirectory().isEmpty() ? QDir::homePath() : NetworkSettings::p2pExportDirectory();
    const QString target = QFileDialog::getSaveFileName(this, tr("証跡を書き出す"), QDir(dir).filePath(QFileInfo(source).fileName()),
                                                        tr("ShogiBoardQ の証跡 (*.sbqmatch)"));
    if (target.isEmpty()) return;
    NetworkSettings::p2pExportDirectory.set(QFileInfo(target).absolutePath());
    // 書き出し先が元の証跡そのものなら、何もしない（消してから写すと、証跡を失う）
    const QFileInfo targetInfo(target);
    if (targetInfo.exists() && targetInfo.canonicalFilePath() == QFileInfo(source).canonicalFilePath()) return;
    // 一時ファイルに書いてから置き換える（失敗しても、書き出し先にあったファイルを壊さない）
    QFile in(source);
    QSaveFile out(target);
    const bool ok = in.open(QIODevice::ReadOnly) && out.open(QIODevice::WriteOnly)
        && out.write(in.readAll()) == in.size() && out.commit();
    if (!ok) DialogUtils::warning(this, tr("証跡を書き出す"), tr("書き出せませんでした。"));
}

void P2pHistoryPanel::onRemove()
{
    const QByteArray gameId = selectedGameId();
    if (gameId.isEmpty() || !m_store) return;
    if (!DialogUtils::confirmAction(this, tr("記録を削除"),
                                    tr("この対局の証跡と記録を削除しますか？ 削除した記録は戻せません。"), tr("削除"),
                                    QMessageBox::Warning)) {
        return;
    }
    if (!m_store->removeRecord(gameId)) DialogUtils::warning(this, tr("記録を削除"), tr("削除できないファイルがありました。"));
    reload();
}
