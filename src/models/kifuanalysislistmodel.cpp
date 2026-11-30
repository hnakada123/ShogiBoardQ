/// @file kifuanalysislistmodel.cpp
/// @brief 棋譜解析の結果の表のモデルの実装

#include "kifuanalysislistmodel.h"
#include "plaintooltip.h"
#include "movefont.h"
#include "applicationfonts.h"
#include "kifupresentation.h"
#include "scoretext.h"
#include <QColor>
#include <QFont>
#include <QLocale>
#include <algorithm>
#include <cmath>

KifuAnalysisListModel::KifuAnalysisListModel(QObject *parent) : QAbstractTableModel(parent)
{
}

int KifuAnalysisListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int KifuAnalysisListModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return ColumnCount;
}

const KifuAnalysisRow* KifuAnalysisListModel::row(int row) const
{
    if (row < 0 || row >= m_rows.size()) return nullptr;
    return &m_rows.at(row).row;
}

void KifuAnalysisListModel::appendRow(const KifuAnalysisRow& row)
{
    const int position = static_cast<int>(m_rows.size());
    beginInsertRows(QModelIndex(), position, position);
    m_rows.append(Entry{row, {}});
    endInsertRows();
}

void KifuAnalysisListModel::clear()
{
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

// 表の描画と列幅の計算のたびに呼ばれる。表記の設定が前と同じなら、前に作った文字列を返す
QString KifuAnalysisListModel::display(const Entry& entry, DisplayKind kind, bool full) const
{
    const KifuAnalysisRow& r = entry.row;
    return entry.texts.text(kind, full, [&r, kind, full] {
        switch (kind) {
        case MoveDisplay:
            return r.ply == 0 ? tr("=== 開始局面 ===")
                              : KifuPresentation::numberedLabel(
                                    r.ply, KifuPresentation::moveLabel(r.move, r.beforeSfen, r.lastUsiMove, full), r.branch);
        case PlainMoveDisplay:
            return r.ply <= 0 ? QString() : KifuPresentation::moveLabel(r.move, r.beforeSfen, r.lastUsiMove, full);
        case CandidateDisplay: return KifuPresentation::moveLabel(r.candidateMove, r.candidateSfen, r.candidateUsi, full);
        case PvDisplay: return r.book ? KifuPresentation::bookLabel() : KifuPresentation::pv(r.pv, full);
        case DisplayKindCount: break;
        }
        return QString();
    });
}

QString KifuAnalysisListModel::moveText(int row) const
{
    return row >= 0 && row < m_rows.size() ? display(m_rows.at(row), PlainMoveDisplay) : QString();
}

QString KifuAnalysisListModel::candidateText(int row) const
{
    return row >= 0 && row < m_rows.size() ? display(m_rows.at(row), CandidateDisplay) : QString();
}

QString KifuAnalysisListModel::pvText(int row) const
{
    return row >= 0 && row < m_rows.size() ? display(m_rows.at(row), PvDisplay) : QString();
}

// 先手から見た評価値の表示（符号付きの3桁区切り。詰みは思考の表と同じ「3手詰」。勝ち負けは形勢の言葉で示す）
QString KifuAnalysisListModel::evaluationText(const UsiScore& score)
{
    if (score.isMate()) return ScoreText::mate(score);
    if (!score.isCp()) return QStringLiteral("-");
    static const QLocale grouping(QLocale::English, QLocale::UnitedStates);
    const QString digits = grouping.toString(std::abs(static_cast<qint64>(score.value)));
    if (score.value > 0) return QLatin1Char('+') + digits;
    if (score.value < 0) return QLatin1Char('-') + digits;
    return digits;
}

QString KifuAnalysisListModel::advantageName(int level)
{
    switch (level) {
    case 0: return tr("互角");
    case 1: return tr("やや有利");
    case 2: return tr("有利");
    case 3: return tr("優勢");
    default: return tr("勝勢");
    }
}

// 先手から見た評価値を形勢（互角・やや有利・有利・優勢・勝勢）にする
QString KifuAnalysisListModel::judgementText(const UsiScore& score)
{
    if (score.isMate()) return score.mateSign() > 0 ? tr("先手勝ち") : tr("後手勝ち");
    if (!score.isCp()) return QString();

    const qint64 absScore = std::abs(static_cast<qint64>(score.value));
    int level = 0;
    while (level < kAdvantageLevels - 1 && absScore > kAdvantageLimits[level]) ++level;
    // 互角のときは「互角」だけ、それ以外は「先手/後手：形勢」
    if (level == 0) return advantageName(0);
    const QString side = score.value > 0 ? tr("先手") : tr("後手");
    return tr("%1：%2").arg(side, advantageName(level));
}

std::optional<double> KifuAnalysisListModel::balance(const UsiScore& score)
{
    if (score.isMate()) return score.mateSign() > 0 ? 1.0 : -1.0;
    if (!score.isCp()) return std::nullopt;
    return std::clamp(static_cast<double>(score.value) / kBalanceFullScale, -1.0, 1.0);
}

QString KifuAnalysisListModel::verdictName(KifuAnalysisRow::Verdict verdict)
{
    switch (verdict) {
    case KifuAnalysisRow::Verdict::Blunder: return tr("悪手");
    case KifuAnalysisRow::Verdict::Mistake: return tr("疑問手");
    case KifuAnalysisRow::Verdict::Inaccuracy: return tr("緩手");
    case KifuAnalysisRow::Verdict::Best: return tr("最善手");
    case KifuAnalysisRow::Verdict::Book: return tr("定跡");
    case KifuAnalysisRow::Verdict::None: break;
    }
    return QString();
}

QString KifuAnalysisListModel::qualityName(KifuAnalysisRow::MoveQuality quality)
{
    switch (quality) {
    case KifuAnalysisRow::MoveQuality::Blunder: return verdictName(KifuAnalysisRow::Verdict::Blunder);
    case KifuAnalysisRow::MoveQuality::Mistake: return verdictName(KifuAnalysisRow::Verdict::Mistake);
    case KifuAnalysisRow::MoveQuality::Inaccuracy: return verdictName(KifuAnalysisRow::Verdict::Inaccuracy);
    case KifuAnalysisRow::MoveQuality::None: break;
    }
    return QString();
}

QString KifuAnalysisListModel::verdictCriterion(KifuAnalysisRow::Verdict verdict)
{
    switch (verdict) {
    case KifuAnalysisRow::Verdict::Blunder:
        return tr("損失 %1 点以上、または詰みを逃した・詰まされる局面にした").arg(KifuAnalysisRow::kBlunderLoss);
    case KifuAnalysisRow::Verdict::Mistake:
        return tr("損失 %1〜%2 点").arg(KifuAnalysisRow::kMistakeLoss).arg(KifuAnalysisRow::kBlunderLoss - 1);
    case KifuAnalysisRow::Verdict::Inaccuracy:
        return tr("損失 %1〜%2 点").arg(KifuAnalysisRow::kInaccuracyLoss).arg(KifuAnalysisRow::kMistakeLoss - 1);
    case KifuAnalysisRow::Verdict::Best:
        return tr("エンジンの最善手と同じ手");
    case KifuAnalysisRow::Verdict::Book:
        return tr("定跡の手は判定しません");
    case KifuAnalysisRow::Verdict::None:
        break;
    }
    return QString();
}

QString KifuAnalysisListModel::mateSwingName(KifuAnalysisRow::MateSwing swing)
{
    switch (swing) {
    case KifuAnalysisRow::MateSwing::MissedMate: return tr("詰み逃し");
    case KifuAnalysisRow::MateSwing::AllowedMate: return tr("詰まされる");
    case KifuAnalysisRow::MateSwing::None: break;
    }
    return QString();
}

QString KifuAnalysisListModel::lossText(const KifuAnalysisRow& row)
{
    if (row.ply <= 0 || row.book) return QString();
    const QString swing = mateSwingName(row.mateSwing());
    if (!swing.isEmpty()) return swing;
    const std::optional<int> loss = row.effectiveLoss();
    return loss ? QString::number(*loss) : QStringLiteral("-");
}

KifuAnalysisListModel::Summary KifuAnalysisListModel::summary() const
{
    Summary result;
    for (const Entry& entry : m_rows) {
        const KifuAnalysisRow& r = entry.row;
        const std::optional<Turn> mover = r.mover();
        if (!mover || r.book) continue;
        SideSummary& side = (*mover == Turn::Black) ? result.black : result.white;

        if (r.hasComparableCandidate()) {
            ++side.matchTotal;
            if (r.matchesCandidate()) ++side.matchCount;
        }
        if (const std::optional<int> loss = r.effectiveLoss()) {
            side.lossSum += *loss;
            ++side.lossCount;
        }
        switch (r.moveQuality()) {
        case KifuAnalysisRow::MoveQuality::Blunder: ++side.blunderCount; break;
        case KifuAnalysisRow::MoveQuality::Mistake: ++side.mistakeCount; break;
        case KifuAnalysisRow::MoveQuality::Inaccuracy: ++side.inaccuracyCount; break;
        case KifuAnalysisRow::MoveQuality::None: break;
        }
    }
    return result;
}

QList<int> KifuAnalysisListModel::largestLosses(int count) const
{
    QList<int> rows;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).row.moveQuality() != KifuAnalysisRow::MoveQuality::None) rows.append(i);
    }
    // 判定の重い順（詰みが絡む悪手は損失の点数がないので、判定で並べる）、同じ判定なら損失の大きい順、同じなら手の順
    const auto key = [this](int i) {
        const KifuAnalysisRow& r = m_rows.at(i).row;
        return std::make_pair(static_cast<int>(r.moveQuality()), r.effectiveLoss().value_or(0));
    };
    std::stable_sort(rows.begin(), rows.end(), [&key](int a, int b) { return key(a) > key(b); });
    if (rows.size() > count) rows.resize(count);
    return rows;
}

QVariant KifuAnalysisListModel::cellRole(const Entry& entry, int column, int role) const
{
    const KifuAnalysisRow& r = entry.row;
    switch (role) {
    case Qt::FontRole:
        if (column == MoveColumn || column == CandidateColumn || column == PvColumn) return MoveFont::role();
        return QVariant();
    case Qt::ForegroundRole:
        // 最善手と同じ手は「指し手と同じ」を控えめに出す
        if (column == CandidateColumn && r.matchesCandidate()) return QColor(QStringLiteral("#6B7280"));
        return QVariant();
    case Qt::TextAlignmentRole:
        if (column == LossColumn) return QVariant::fromValue<int>(Qt::AlignRight | Qt::AlignVCenter);
        if (column == BoardColumn) return Qt::AlignCenter;
        return QVariant();
    case VerdictRole:
        if (column == QualityColumn || column == LossColumn) return static_cast<int>(r.verdict());
        return QVariant();
    case LossRole:
        if (column != LossColumn) return QVariant();
        if (const std::optional<int> loss = r.effectiveLoss()) return *loss;
        return QVariant();
    case BalanceRole:
        if (column != EvaluationColumn) return QVariant();
        if (const std::optional<double> value = balance(r.evaluation)) return *value;
        return QVariant();
    case JudgementRole:
        return column == EvaluationColumn ? QVariant(judgementText(r.evaluation)) : QVariant();
    default:
        return QVariant();
    }
}

QVariant KifuAnalysisListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()
        || index.column() < 0 || index.column() >= columnCount())
        return QVariant();

    const int column = index.column();
    const Entry& entry = m_rows.at(index.row());
    const KifuAnalysisRow& r = entry.row;

    if (role == Qt::ToolTipRole || role == Qt::AccessibleTextRole) {
        QString value;
        switch (column) {
        case MoveColumn: value = display(entry, MoveDisplay, true); break;
        case CandidateColumn: value = display(entry, CandidateDisplay, true); break;
        case PvColumn: value = display(entry, PvDisplay, true); break;
        case QualityColumn: value = verdictCriterion(r.verdict()); break;
        case EvaluationColumn:
            value = r.evaluation.isNone() ? QString()
                                          : tr("%1（%2）").arg(evaluationText(r.evaluation), judgementText(r.evaluation));
            break;
        case BoardColumn: return tr("この局面からの読み筋を盤面で表示します。");
        default: value = data(index, Qt::DisplayRole).toString(); break;
        }
        const QString description = headerData(index.column(), Qt::Horizontal, Qt::ToolTipRole).toString();
        const QString text = value.isEmpty() ? description
            : description.isEmpty() ? value : value + QLatin1Char('\n') + description;
        return role == Qt::ToolTipRole ? plainToolTip(text) : text;
    }

    if (role != Qt::DisplayRole) return cellRole(entry, column, role);

    switch (column) {
    case MoveColumn:
        return display(entry, MoveDisplay);
    case QualityColumn:
        return verdictName(r.verdict());
    case LossColumn:
        return lossText(r);
    case EvaluationColumn:
        return r.book ? QString() : evaluationText(r.evaluation);
    case CandidateColumn:
        return r.matchesCandidate() ? tr("指し手と同じ") : display(entry, CandidateDisplay);
    case BoardColumn:
        // 読み筋のある行だけボタンを出す（文字はボタンに描かず、盤の印を描く。自動化 API と読み上げの名前）
        return !r.book && r.pv.isDisplayable() ? tr("盤面") : QString();
    case PvColumn:
        return display(entry, PvDisplay);
    default:
        return QVariant();
    }
}

QVariant KifuAnalysisListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::ToolTipRole) {
        switch (section) {
        case MoveColumn: return tr("棋譜で実際に指された手。この手を指した後の局面を評価します。");
        case QualityColumn:
            return tr("指した側から見た損失による判定です。緩手は損失 %1〜%2 点、疑問手は %3〜%4 点、悪手は %5 点以上か、"
                      "詰みを逃した・詰まされる局面にした手。エンジンの最善手と同じ手は「最善手」、定跡の手は判定しません。")
                .arg(KifuAnalysisRow::kInaccuracyLoss).arg(KifuAnalysisRow::kMistakeLoss - 1)
                .arg(KifuAnalysisRow::kMistakeLoss).arg(KifuAnalysisRow::kBlunderLoss - 1)
                .arg(KifuAnalysisRow::kBlunderLoss);
        case LossColumn:
            return tr("その手を指した側から見て、指す前より評価値が何点下がったか。大きいほど悪い手です。"
                      "評価値が上がった手と、エンジンの最善手と同じ手は 0。比べられない手は「-」で表示します。");
        case EvaluationColumn:
            return tr("先手から見た評価値と形勢です。＋は先手、−は後手が有利で、棒は有利な側へ伸びます。");
        case CandidateColumn:
            return tr("指す前の局面でエンジンが最善とした手。解析範囲の先頭では空欄になります。");
        case BoardColumn: return tr("クリックまたはEnterキーで読み筋を盤面に表示します。");
        case PvColumn: return tr("この手を指した後の局面からの読み筋です。");
        default: return QVariant();
        }
    }
    if (role != Qt::DisplayRole) {
        return QVariant();
    }

    if (orientation == Qt::Horizontal) {
        // 括弧の中は何から見た値か（どの局面の値か）。1行にして、下段のドックで表の行を減らさない
        switch (section) {
        case MoveColumn: return tr("指し手");
        case QualityColumn: return tr("判定");
        case LossColumn: return tr("損失（指した側）");
        case EvaluationColumn: return tr("形勢（先手から見た評価値）");
        case CandidateColumn: return tr("最善手（指す前）");
        case BoardColumn: return tr("盤面");
        case PvColumn: return tr("読み筋（指した後）");
        default: return QVariant();
        }
    } else {
        return QVariant(section + 1);
    }
}
