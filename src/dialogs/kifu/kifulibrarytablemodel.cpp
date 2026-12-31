/// @file kifulibrarytablemodel.cpp
/// @brief 棋譜ライブラリ一覧テーブルのモデル実装

#include "kifulibrarytablemodel.h"

#include "plaintooltip.h"
#include "terminaltype.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <utility>

KifuLibraryTableModel::KifuLibraryTableModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void KifuLibraryTableModel::setOpeningTitles(QHash<QString, QString> titles)
{
    m_openingTitles = std::move(titles);
    if (!m_records.isEmpty()) {
        emit dataChanged(index(0, OpeningColumn),
                         index(static_cast<int>(m_records.size()) - 1, OpeningColumn));
    }
}

void KifuLibraryTableModel::setRecords(QList<KifuLibraryRecord> records)
{
    beginResetModel();
    m_records = std::move(records);
    endResetModel();
}

const KifuLibraryRecord* KifuLibraryTableModel::recordAt(int row) const
{
    if (row < 0 || row >= m_records.size()) return nullptr;
    return &m_records.at(row);
}

int KifuLibraryTableModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_records.size());
}

int KifuLibraryTableModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QString KifuLibraryTableModel::sideOpeningText(const QString& prefix, const QString& openingId,
                                               const QString& castleId) const
{
    const QString opening = m_openingTitles.value(openingId, openingId);
    const QString castle = m_openingTitles.value(castleId, castleId);
    if (!opening.isEmpty() && !castle.isEmpty()) {
        return tr("%1%2（%3）").arg(prefix, opening, castle);
    }
    if (!opening.isEmpty()) return prefix + opening;
    if (!castle.isEmpty()) return prefix + castle;
    return {};
}

QString KifuLibraryTableModel::formatOpeningSummary(const KifuLibraryRecord& record) const
{
    const QString black = sideOpeningText(QStringLiteral("▲"), record.blackOpeningId, record.blackCastleId);
    const QString white = sideOpeningText(QStringLiteral("△"), record.whiteOpeningId, record.whiteCastleId);
    if (!black.isEmpty() && !white.isEmpty()) {
        return QStringLiteral("%1 / %2").arg(black, white);
    }
    if (!black.isEmpty()) return black;
    if (!white.isEmpty()) return white;
    return record.headerOpening.isEmpty() ? QStringLiteral("-") : record.headerOpening;
}

QString KifuLibraryTableModel::formatResultText(const KifuLibraryRecord& record)
{
    QString termDisplay = record.terminalCode;
    if (!record.terminalCode.isEmpty()) {
        const TerminalType parsed = TerminalTypes::fromWord(record.terminalCode);
        if (parsed != TerminalType::None) {
            termDisplay = TerminalTypes::displayLabel(parsed);
        }
    }
    if (record.winnerCode == KifuLibraryWinner::kBlack) {
        return termDisplay.isEmpty() ? tr("▲勝ち") : tr("▲勝ち（%1）").arg(termDisplay);
    }
    if (record.winnerCode == KifuLibraryWinner::kWhite) {
        return termDisplay.isEmpty() ? tr("△勝ち") : tr("△勝ち（%1）").arg(termDisplay);
    }
    return termDisplay.isEmpty() ? QStringLiteral("-") : termDisplay;
}

QVariant KifuLibraryTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_records.size()) return {};
    const KifuLibraryRecord& r = m_records.at(index.row());

    if (role == Qt::TextAlignmentRole) {
        if (index.column() == MovesColumn) {
            return int(Qt::AlignRight | Qt::AlignVCenter);
        }
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    }
    if (role == Qt::ToolTipRole) {
        // フォルダ・ファイルの名前の HTML らしい文字列も、文字のまま出す
        return plainToolTip(r.filePath);
    }
    if (role != Qt::DisplayRole) return {};

    switch (index.column()) {
    case DateColumn:
        return r.gameDate.isEmpty() ? QStringLiteral("-") : r.gameDate;
    case BlackColumn:
        return r.blackPlayer.isEmpty() ? QStringLiteral("-") : r.blackPlayer;
    case WhiteColumn:
        return r.whitePlayer.isEmpty() ? QStringLiteral("-") : r.whitePlayer;
    case OpeningColumn:
        return formatOpeningSummary(r);
    case HandicapColumn:
        return r.handicap.isEmpty()
            ? QStringLiteral("-")
            : QCoreApplication::translate("KifuPresentation", r.handicap.toUtf8().constData());
    case MovesColumn:
        return r.moveCount;
    case ResultColumn:
        return formatResultText(r);
    case EventFileColumn: {
        const QString baseName = QFileInfo(r.filePath).fileName();
        return r.event.isEmpty() ? baseName : QStringLiteral("%1 (%2)").arg(r.event, baseName);
    }
    default:
        return {};
    }
}

QVariant KifuLibraryTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case DateColumn:      return tr("対局日");
    case BlackColumn:     return tr("先手／下手");
    case WhiteColumn:     return tr("後手／上手");
    case OpeningColumn:   return tr("戦型・囲い");
    case HandicapColumn:  return tr("手合割");
    case MovesColumn:     return tr("手数");
    case ResultColumn:    return tr("結果");
    case EventFileColumn: return tr("棋戦・ファイル");
    default:              return {};
    }
}

QString KifuLibraryTableModel::sampleText(int column)
{
    switch (column) {
    case DateColumn:      return QStringLiteral("2026-12-30");
    case BlackColumn:     return QStringLiteral("Shidare 1.0.6");
    case WhiteColumn:     return QStringLiteral("Shidare 1.0.6");
    case OpeningColumn:   return QStringLiteral("▲四間飛車（美濃囲い） / △原始棒銀");
    case HandicapColumn:  return QStringLiteral("二枚落ち");
    case MovesColumn:     return QStringLiteral("999");
    case ResultColumn:    return QStringLiteral("▲勝ち（入玉宣言）");
    case EventFileColumn: return QStringLiteral("sample_game.kifu");
    default:              return {};
    }
}
