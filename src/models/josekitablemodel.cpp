/// @file josekitablemodel.cpp
/// @brief 定跡ウィンドウの表の実装

#include "josekitablemodel.h"

#include "kifupresentation.h"
#include "plaintooltip.h"
#include "shogiposition.h"

#include <QColor>
#include <QLocale>

namespace {
constexpr qsizetype kMaxMoveDisplayChars = 64;

QString clipDisplay(const QString &text, qsizetype maxChars)
{
    if (text.size() <= maxChars) return text;
    qsizetype end = maxChars;
    if (end > 0 && text.at(end - 1).isHighSurrogate()) --end;
    return text.left(end) + QChar(u'…');
}
} // namespace

JosekiTableModel::JosekiTableModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

QString JosekiTableModel::moveText(const QString &usiMove, const QString &sfen)
{
    if (usiMove.isEmpty()) return QString();
    return KifuPresentation::move(sfen, usiMove, KifuPresentation::options());
}

QString JosekiTableModel::moveText(const Position &before, const UsiMove &move)
{
    return KifuPresentation::move(before, move, KifuPresentation::options());
}

bool JosekiTableModel::hasNoReply(const JosekiMove &move)
{
    return !move.nextMove.has_value();
}

QString JosekiTableModel::derivedReplyText(const QString &moveText)
{
    return tr("（%1）").arg(moveText);
}

void JosekiTableModel::setMoves(const QString &sfen, const QList<JosekiMove> &moves, bool humanCanPlay,
                                const LeadingMove &leadingMoveAt)
{
    const int oldRows = static_cast<int>(m_moves.size());
    const int newRows = static_cast<int>(moves.size());
    const qint64 nextFrequencyTotal = frequencyTotal(moves);
    // 定跡手を指した後の局面（予想応手の表記と導いた応手に使う。表示のたびに指し直さない）。
    // beginRemoveRows / beginInsertRows の前にメンバを書き換えると、削除・挿入通知中の data() が不整合を起こすため、
    // ローカルで組み立てて通知区間の中で原子的に差し替える
    QList<RowMeta> nextMeta;
    nextMeta.reserve(moves.size());
    const std::optional<Position> basePosition = Position::fromSfen(sfen);
    for (const JosekiMove &move : moves) {
        QString after;
        if (basePosition) {
            if (const std::optional<UsiMove> parsed = UsiMove::parse(move.move)) {
                Position nextPos = *basePosition;
                if (nextPos.apply(*parsed, Position::DropRule::Lenient)) {
                    after = nextPos.toSfen();
                }
            }
        }
        const QString derived = leadingMoveAt && hasNoReply(move) ? leadingMoveAt(after) : QString();
        nextMeta.append(RowMeta{after, derived, {}});
    }
    const auto commitState = [&]() {
        m_sfen = sfen;
        m_humanCanPlay = humanCanPlay;
        m_frequencyTotal = nextFrequencyTotal;
        m_moves = moves;
        m_rowMeta = std::move(nextMeta);
    };
    // 行の数だけを増減させ、残る行は中身を差し替える（列幅と表示位置は保つ）
    if (newRows < oldRows) {
        beginRemoveRows(QModelIndex(), newRows, oldRows - 1);
        commitState();
        endRemoveRows();
    } else if (newRows > oldRows) {
        beginInsertRows(QModelIndex(), oldRows, newRows - 1);
        commitState();
        endInsertRows();
    } else {
        commitState();
    }
    const int kept = qMin(oldRows, newRows);
    if (kept > 0) emit dataChanged(index(0, 0), index(kept - 1, ColumnCount - 1));
}

void JosekiTableModel::setEditable(bool editable)
{
    if (m_editable == editable) return;
    m_editable = editable;
    if (!m_moves.isEmpty()) {
        emit dataChanged(index(0, Edit), index(static_cast<int>(m_moves.size()) - 1, Delete), {Qt::DisplayRole});
    }
}

int JosekiTableModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_moves.size());
}

int JosekiTableModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant JosekiTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_moves.size()) return {};
    const JosekiMove &move = m_moves.at(index.row());
    const int column = index.column();
    // 予想応手が「なし」で、次の局面の定跡から応手を導けた行
    const RowMeta &meta = m_rowMeta.at(index.row());
    const QString &derivedReply = meta.derivedReply;

    if (role == Qt::TextAlignmentRole) {
        switch (column) {
        case Value: case Depth: case Frequency: case Ratio: return int(Qt::AlignRight | Qt::AlignVCenter);
        case Comment: return int(Qt::AlignLeft | Qt::AlignVCenter);
        default: return int(Qt::AlignCenter);
        }
    }
    if (role == Qt::ToolTipRole) {
        switch (column) {
        case Move: return plainToolTip(m_humanCanPlay ? move.move + QLatin1Char('\n') + tr("ダブルクリックで着手") : move.move);
        case NextMove:
            if (derivedReply.isEmpty()) return plainToolTip(move.nextMove.value_or(QString()));
            return plainToolTip(tr("予想応手は「なし」です。\n次の局面の定跡手で出現頻度（同じなら評価値）が最も高い手を表示しています。\n"
                                   "やねうら王はこの手を先読みに使います。") + QLatin1Char('\n') + derivedReply);
        case Comment: return plainToolTip(move.comment);
        default: return {};
        }
    }
    if (role == Qt::ForegroundRole) {
        if (column == NextMove && !derivedReply.isEmpty()) return QColor(Qt::darkGray);
        return {};
    }
    if (role != Qt::DisplayRole) return {};

    switch (column) {
    case No: return index.row() + 1;
    case Play: return m_humanCanPlay ? tr("着手") : QString();
    case Move:
        return meta.texts.text(MoveDisplay, false, [this, &move] {
            return clipDisplay(moveText(move.move, m_sfen), kMaxMoveDisplayChars);
        });
    case NextMove: {
        if (!derivedReply.isEmpty() || move.nextMove) {
            return meta.texts.text(NextMoveDisplay, false, [&meta, &move, &derivedReply] {
                if (!derivedReply.isEmpty()) {
                    return clipDisplay(derivedReplyText(moveText(derivedReply, meta.afterSfen)), kMaxMoveDisplayChars);
                }
                return clipDisplay(moveText(*move.nextMove, meta.afterSfen), kMaxMoveDisplayChars);
            });
        }
        return tr("なし");
    }
    case Edit: return m_editable ? tr("編集") : QString();
    case Delete: return m_editable ? tr("削除") : QString();
    case Value: {
        QLocale locale = QLocale::system();
        locale.setNumberOptions(QLocale::DefaultNumberOptions);
        return locale.toString(move.value);
    }
    case Depth: {
        QLocale locale = QLocale::system();
        locale.setNumberOptions(QLocale::DefaultNumberOptions);
        return locale.toString(move.depth);
    }
    case Frequency: {
        QLocale locale = QLocale::system();
        locale.setNumberOptions(QLocale::DefaultNumberOptions);
        return locale.toString(move.frequency);
    }
    case Ratio: {
        const std::optional<double> ratio = frequencyRatioPercent(move, m_frequencyTotal);
        if (!ratio) return QString();
        QLocale locale = QLocale::system();
        locale.setNumberOptions(QLocale::DefaultNumberOptions);
        return locale.toString(*ratio, 'f', 1) + QLatin1Char('%');
    }
    case Comment: {
        constexpr qsizetype kMaxDisplayCommentChars = 2000;
        return move.comment.size() > kMaxDisplayCommentChars
            ? move.comment.left(kMaxDisplayCommentChars)
            : move.comment;
    }
    default: return {};
    }
}

QVariant JosekiTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) return {};
    if (role == Qt::ToolTipRole && section == Ratio) return tr("この局面の定跡手の出現頻度の合計に対する割合");
    if (role != Qt::DisplayRole) return {};
    switch (section) {
    case No: return tr("No.");
    case Play: return tr("着手");
    case Move: return tr("定跡手");
    case NextMove: return tr("予想応手");
    case Edit: return m_editable ? tr("編集") : QString();
    case Delete: return m_editable ? tr("削除") : QString();
    case Value: return tr("評価値");
    case Depth: return tr("深さ");
    case Frequency: return tr("出現頻度");
    case Ratio: return tr("比率");
    case Comment: return tr("コメント");
    default: return {};
    }
}
