/// @file josekibook.cpp
/// @brief 定跡のデータの値型の実装

#include "josekibook.h"

#include "josekibookio.h"
#include "sfenutils.h"
#include "usimove.h"
#include "usiposition.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace {

/// 出現頻度の足し算（棋譜と定跡の大きな値で桁あふれさせない。セキュリティ監査 V22）
qint32 saturatedSum(qint32 a, qint32 b)
{
    return static_cast<qint32>(qBound(qint64(std::numeric_limits<qint32>::min()), qint64(a) + qint64(b),
                                      qint64(std::numeric_limits<qint32>::max())));
}

constexpr quint32 kNoMove = 0;
constexpr quint32 kTokenBase = 0x80000000u;
constexpr int kDropFromBase = 81;
constexpr char kDropLetters[] = "PLNSGBR";

int squareIndex(BoardSquare square)
{
    return (square.file - 1) * 9 + (square.rank - 1);
}

int dropPieceIndex(char ch)
{
    for (int i = 0; i < 7; ++i) {
        if (kDropLetters[i] == ch) return i;
    }
    return -1;
}

/// USI の書き方どおりの指し手の番号（ASCII バイト列版。UTF-16 変換なしで高速変換）
std::optional<quint32> usiMoveCodeBytes(QByteArrayView text)
{
    const qsizetype n = text.size();
    if (n != 4 && n != 5) return std::nullopt;
    const bool promote = (n == 5);
    if (promote && text.at(4) != '+') return std::nullopt;

    const char tFile = text.at(2);
    const char tRank = text.at(3);
    if (tFile < '1' || tFile > '9' || tRank < 'a' || tRank > 'i') return std::nullopt;
    const int toIdx = (tFile - '1') * 9 + (tRank - 'a');

    int fromIdx = -1;
    if (text.at(1) == '*') {
        if (promote) return std::nullopt;
        const int piece = dropPieceIndex(text.at(0));
        if (piece < 0) return std::nullopt;
        fromIdx = kDropFromBase + piece;
    } else {
        const char fFile = text.at(0);
        const char fRank = text.at(1);
        if (fFile < '1' || fFile > '9' || fRank < 'a' || fRank > 'i') return std::nullopt;
        fromIdx = (fFile - '1') * 9 + (fRank - 'a');
    }
    return static_cast<quint32>(1 + (fromIdx * 81 + toIdx) * 2 + (promote ? 1 : 0));
}

/// USI の書き方どおりの指し手の番号（QStringView 版）
std::optional<quint32> usiMoveCode(QStringView text)
{
    const std::optional<UsiMove> move = UsiMove::parse(text);
    if (!move || !move->isValid() || text.trimmed().size() != text.size()) return std::nullopt;
    if (move->isDrop() && !text.at(0).isUpper()) return std::nullopt;
    const int from = move->isDrop() ? kDropFromBase + static_cast<int>(pieceKind(move->drop)) : squareIndex(move->from);
    return static_cast<quint32>(1 + (from * 81 + squareIndex(move->to)) * 2 + (move->promote ? 1 : 0));
}

/// USI の指し手の番号を文字にして out の後ろに足す
void appendUsiMove(QByteArray &out, quint32 code)
{
    const quint32 value = code - 1;
    const int from = static_cast<int>(value / 2 / 81);
    const int to = static_cast<int>(value / 2 % 81);
    if (from >= kDropFromBase) {
        out += kDropLetters[from - kDropFromBase];
        out += '*';
    } else {
        out += static_cast<char>('1' + from / 9);
        out += static_cast<char>('a' + from % 9);
    }
    out += static_cast<char>('1' + to / 9);
    out += static_cast<char>('a' + to % 9);
    if (value % 2 != 0) out += '+';
}

} // namespace

// ============================================================
// JosekiBook::Builder
// ============================================================

JosekiBook::Builder::Builder(JosekiBook &book)
    : m_book(book)
{
}

void JosekiBook::Builder::reservePositions(qsizetype count)
{
    m_book.m_positions.reserve(count);
}

quint32 JosekiBook::Builder::encodeMoveBytes(QByteArrayView text)
{
    return m_book.encodeMoveBytes(text);
}

quint32 JosekiBook::Builder::storeComment(const QString &comment)
{
    return m_book.storeComment(comment);
}

void JosekiBook::Builder::appendCommentLine(quint32 &commentIndex, const QString &text)
{
    m_book.appendCommentLine(commentIndex, text);
}

bool JosekiBook::Builder::addPosition(QByteArray key, int ply, MoveList moves, DuplicatePolicy policy,
                                      QSet<quint32> moveCodes)
{
    if (moves.isEmpty()) return true;
    const int normalizedPly = ply < 1 ? 1 : ply;
    switch (policy) {
    case DuplicatePolicy::Reject: {
        key.squeeze();
        if (m_book.m_positions.contains(key)) return false;
        PositionRecord record;
        record.ply = normalizedPly;
        record.moves = std::move(moves);
        m_book.m_positions.insert(std::move(key), std::move(record));
        return true;
    }
    case DuplicatePolicy::GroupByPly:
        addGroupedMoves(key, normalizedPly, std::move(moves), std::move(moveCodes));
        return true;
    case DuplicatePolicy::MergePrimary:
        mergeIntoPrimary(key, normalizedPly, std::move(moves));
        return true;
    }
    return true;
}

void JosekiBook::Builder::addGroupedMoves(const QByteArray &key, int ply, MoveList moves, QSet<quint32> moveCodes)
{
    const auto it = m_book.m_positions.find(key);
    if (it == m_book.m_positions.end()) {
        PositionRecord record;
        record.ply = ply;
        record.moves = std::move(moves);
        m_book.m_positions.insert(key, std::move(record));
        return;
    }

    RepeatedPosition &position = m_repeated[key];
    if (position.registrations.isEmpty()) {
        const auto pushExisting = [&position](int existingPly, const MoveList &existingMoves) {
            Registration reg;
            reg.ply = existingPly;
            reg.moves = existingMoves;
            for (const auto &m : existingMoves) reg.codes.insert(m.move);
            position.byPly.insert(existingPly, position.registrations.size());
            position.registrations.append(std::move(reg));
        };
        pushExisting(it->ply, it->moves);
        for (const auto &extra : std::as_const(it->extra)) pushExisting(extra.ply, extra.moves);
    }

    if (moveCodes.isEmpty()) {
        moveCodes.reserve(moves.size());
        for (const StoredMove &m : std::as_const(moves)) moveCodes.insert(m.move);
    }
    const auto same = position.byPly.constFind(ply);
    if (same == position.byPly.constEnd()) {
        position.byPly.insert(ply, position.registrations.size());
        position.registrations.append(Registration{ply, std::move(moves), std::move(moveCodes)});
        return;
    }
    Registration &reg = position.registrations[*same];
    for (const StoredMove &move : std::as_const(moves)) {
        if (reg.codes.contains(move.move)) continue;
        reg.moves.append(move);
        reg.codes.insert(move.move);
    }
}

void JosekiBook::Builder::mergeIntoPrimary(const QByteArray &key, int ply, MoveList moves)
{
    const auto it = m_book.m_positions.find(key);
    if (it == m_book.m_positions.end()) {
        PositionRecord record;
        record.ply = ply;
        record.moves = std::move(moves);
        m_book.m_positions.insert(key, std::move(record));
        return;
    }
    auto seenIt = m_primarySeen.find(key);
    if (seenIt == m_primarySeen.end()) {
        QSet<quint32> initial;
        initial.reserve(it->moves.size() + moves.size());
        for (const StoredMove &existing : std::as_const(it->moves)) initial.insert(existing.move);
        seenIt = m_primarySeen.insert(key, std::move(initial));
    }
    QSet<quint32> &seen = seenIt.value();
    for (const StoredMove &incoming : std::as_const(moves)) {
        if (seen.contains(incoming.move)) continue;
        seen.insert(incoming.move);
        it->moves.append(incoming);
    }
}

void JosekiBook::Builder::finish()
{
    for (auto it = m_repeated.begin(); it != m_repeated.end(); ++it) {
        if (it->registrations.isEmpty()) continue;
        PositionRecord record;
        record.ply = it->registrations.first().ply;
        record.moves = std::move(it->registrations.first().moves);
        for (qsizetype i = 1; i < it->registrations.size(); ++i) {
            record.extra.append({it->registrations.at(i).ply, std::move(it->registrations[i].moves)});
        }
        m_book.m_positions.insert(it.key(), std::move(record));
    }
    m_repeated.clear();
    m_primarySeen.clear();
}

// ============================================================
// 詰めた形との変換
// ============================================================

QByteArray JosekiBook::positionKeyOf(const QString &sfen)
{
    return SfenUtils::normalizeSfenKey(sfen).toUtf8();
}

QByteArray JosekiBook::positionKeyOf(const Position &position)
{
    QByteArray key;
    key.reserve(104);
    position.appendPositionKeyUtf8(key);
    return key;
}

std::optional<int> JosekiBook::plyOf(const QString &sfen)
{
    const QString field = UsiPosition::sfenOf(sfen).section(QLatin1Char(' '), 3, 3, QString::SectionSkipEmpty);
    bool ok = false;
    const int ply = field.toInt(&ok);
    if (!ok || ply < 1) return std::nullopt;
    return ply;
}

const JosekiBook::MoveList *JosekiBook::resolveMoves(const PositionRecord &entries, std::optional<int> ply, int *outPly)
{
    if (ply && entries.ply != *ply) {
        for (const PlyEntry &extra : entries.extra) {
            if (extra.ply == *ply) {
                if (outPly) *outPly = extra.ply;
                return &extra.moves;
            }
        }
    }
    if (outPly) *outPly = entries.ply;
    return &entries.moves;
}

JosekiBook::MoveList *JosekiBook::resolveMoves(PositionRecord &entries, std::optional<int> ply, int *outExtraIndex)
{
    if (ply && entries.ply != *ply) {
        for (qsizetype i = 0; i < entries.extra.size(); ++i) {
            if (entries.extra.at(i).ply == *ply) {
                if (outExtraIndex) *outExtraIndex = static_cast<int>(i);
                return &entries.extra[i].moves;
            }
        }
    }
    if (outExtraIndex) *outExtraIndex = -1;
    return &entries.moves;
}

qsizetype JosekiBook::indexOf(const MoveList &moves, quint32 moveCode)
{
    for (qsizetype i = 0; i < moves.size(); ++i) {
        if (moves.at(i).move == moveCode) return i;
    }
    return -1;
}

quint32 JosekiBook::encodeMove(QStringView text)
{
    if (const std::optional<quint32> code = findMoveCode(text)) return *code;
    const quint32 code = kTokenBase + static_cast<quint32>(m_tokens.size());
    m_tokens.append(text.toString());
    m_tokenCodes.insert(m_tokens.last(), code);
    return code;
}

quint32 JosekiBook::encodeMoveBytes(QByteArrayView text)
{
    if (text.isEmpty() || text == "none") return kNoMove;
    if (const std::optional<quint32> code = usiMoveCodeBytes(text)) return *code;
    const QString str = QString::fromUtf8(text);
    const auto it = m_tokenCodes.constFind(str);
    if (it != m_tokenCodes.constEnd()) return *it;
    const quint32 code = kTokenBase + static_cast<quint32>(m_tokens.size());
    m_tokens.append(str);
    m_tokenCodes.insert(str, code);
    return code;
}

std::optional<quint32> JosekiBook::findMoveCode(QStringView text) const
{
    if (text.isEmpty() || text == QLatin1String("none")) return kNoMove;
    if (const std::optional<quint32> code = usiMoveCode(text)) return code;
    const auto it = m_tokenCodes.constFind(text.toString());
    if (it == m_tokenCodes.constEnd()) return std::nullopt;
    return *it;
}

void JosekiBook::appendMoveText(QByteArray &out, quint32 code) const
{
    if (code == kNoMove) out += "none";
    else if (code >= kTokenBase) out += m_tokens.value(static_cast<qsizetype>(code - kTokenBase)).toUtf8();
    else appendUsiMove(out, code);
}

QString JosekiBook::commentAt(quint32 commentIndex) const
{
    return m_comments.value(static_cast<qsizetype>(commentIndex));
}

void JosekiBook::forEachPosition(
    const std::function<bool(const QByteArray &key, const PositionRecord &record)> &visitor) const
{
    for (auto it = m_positions.constBegin(); it != m_positions.constEnd(); ++it) {
        if (!visitor(it.key(), it.value())) return;
    }
}

void JosekiBook::forEachPositionSorted(
    const std::function<bool(const QByteArray &key, const PositionRecord &record)> &visitor) const
{
    std::vector<std::pair<const QByteArray *, const PositionRecord *>> entries;
    entries.reserve(static_cast<std::size_t>(m_positions.size()));
    for (auto it = m_positions.constBegin(); it != m_positions.constEnd(); ++it) {
        entries.emplace_back(&it.key(), &it.value());
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto &a, const auto &b) { return *a.first < *b.first; });
    for (const auto &entry : entries) {
        if (!visitor(*entry.first, *entry.second)) return;
    }
}

QString JosekiBook::decodeMove(quint32 code) const
{
    if (code >= kTokenBase) return m_tokens.value(static_cast<qsizetype>(code - kTokenBase));
    QByteArray text;
    appendMoveText(text, code);
    return QString::fromLatin1(text);
}

void JosekiBook::releaseComment(quint32 index)
{
    if (index == 0 || static_cast<qsizetype>(index) >= m_comments.size()) return;
    m_comments[static_cast<qsizetype>(index)].clear();
    m_freeComments.append(index);
}

quint32 JosekiBook::storeComment(const QString &comment, quint32 index)
{
    if (comment.isEmpty()) {
        releaseComment(index);
        return 0;
    }
    const QString bounded = comment.size() > JosekiBookLimits::kMaxCommentChars
        ? comment.left(JosekiBookLimits::kMaxCommentChars)
        : comment;
    if (index != 0) {
        m_comments[static_cast<qsizetype>(index)] = bounded;
        return index;
    }
    if (!m_freeComments.isEmpty()) {
        const quint32 slot = m_freeComments.takeLast();
        m_comments[static_cast<qsizetype>(slot)] = bounded;
        return slot;
    }
    m_comments.append(bounded);
    return static_cast<quint32>(m_comments.size() - 1);
}

void JosekiBook::appendCommentLine(quint32 &index, const QString &text)
{
    if (text.isEmpty()) return;
    if (index == 0) {
        index = storeComment(text);
        return;
    }
    QString &existing = m_comments[static_cast<qsizetype>(index)];
    if (existing.size() >= JosekiBookLimits::kMaxCommentChars) return;
    const qsizetype remaining = JosekiBookLimits::kMaxCommentChars - existing.size();
    if (remaining <= 1) return;
    existing += QLatin1Char(' ');
    existing += text.left(remaining - 1);
}

void JosekiBook::assign(StoredMove &target, const JosekiMove &move)
{
    target.next = move.nextMove ? encodeMove(*move.nextMove) : kNoMove;
    target.value = move.value;
    target.depth = move.depth;
    target.frequency = move.frequency;
    target.comment = storeComment(move.comment, target.comment);
}

JosekiMove JosekiBook::unpack(const StoredMove &packed) const
{
    JosekiMove move;
    move.move = decodeMove(packed.move);
    if (packed.next != kNoMove) move.nextMove = decodeMove(packed.next);
    move.value = packed.value;
    move.depth = packed.depth;
    move.frequency = packed.frequency;
    move.comment = commentAt(packed.comment);
    return move;
}

QList<JosekiMove> JosekiBook::unpackMoves(const MoveList &moves) const
{
    QList<JosekiMove> result;
    result.reserve(moves.size());
    for (const StoredMove &packed : moves) result.append(unpack(packed));
    return result;
}

JosekiBook::MoveList &JosekiBook::findOrCreateMoves(const QByteArray &key, const QString &sfen)
{
    const auto it = m_positions.find(key);
    if (it != m_positions.end()) return *resolveMoves(*it, plyOf(sfen));
    PositionRecord created;
    created.ply = plyOf(sfen).value_or(1);
    return m_positions.insert(key, std::move(created))->moves;
}

// ============================================================
// データ操作
// ============================================================

bool JosekiBook::contains(const QString &sfen) const
{
    return m_positions.contains(positionKeyOf(sfen));
}

QString JosekiBook::registeredSfen(const QString &sfen) const
{
    const QByteArray key = positionKeyOf(sfen);
    const auto it = m_positions.constFind(key);
    if (it == m_positions.constEnd()) return QString();
    int resolvedPly = it->ply;
    (void)resolveMoves(*it, plyOf(sfen), &resolvedPly);
    return QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
}

QList<int> JosekiBook::registeredPlies(const QString &sfen) const
{
    QList<int> plies;
    const auto it = m_positions.constFind(positionKeyOf(sfen));
    if (it == m_positions.constEnd()) return plies;
    plies.reserve(1 + it->extra.size());
    plies.append(it->ply);
    for (const PlyEntry &extra : it->extra) plies.append(extra.ply);
    return plies;
}

QList<JosekiMove> JosekiBook::movesAt(const QString &sfen) const
{
    const auto it = m_positions.constFind(positionKeyOf(sfen));
    if (it == m_positions.constEnd()) return {};
    return unpackMoves(*resolveMoves(*it, plyOf(sfen)));
}

QList<JosekiMove> JosekiBook::movesAt(const Position &position) const
{
    const auto it = m_positions.constFind(positionKeyOf(position));
    if (it == m_positions.constEnd()) return {};
    return unpackMoves(*resolveMoves(*it, position.moveNumber()));
}

JosekiPositionLookup JosekiBook::lookupPosition(const QString &sfen) const
{
    JosekiPositionLookup result;
    const QByteArray key = positionKeyOf(sfen);
    const auto it = m_positions.constFind(key);
    if (it == m_positions.constEnd()) return result;

    result.found = true;
    int resolvedPly = it->ply;
    const MoveList *moves = resolveMoves(*it, plyOf(sfen), &resolvedPly);
    result.registeredSfen = QString::fromUtf8(key) + QLatin1Char(' ') + QString::number(resolvedPly);
    result.registeredPlies.reserve(1 + it->extra.size());
    result.registeredPlies.append(it->ply);
    for (const PlyEntry &extra : it->extra) result.registeredPlies.append(extra.ply);
    result.moves = unpackMoves(*moves);
    return result;
}

QString JosekiBook::leadingMove(const QString &sfen) const
{
    const auto it = m_positions.constFind(positionKeyOf(sfen));
    if (it == m_positions.constEnd()) return QString();
    const MoveList &moves = *resolveMoves(*it, plyOf(sfen));
    const StoredMove *best = nullptr;
    for (const StoredMove &move : moves) {
        if (!best || move.frequency > best->frequency
            || (move.frequency == best->frequency && move.value > best->value)) {
            best = &move;
        }
    }
    return best ? decodeMove(best->move) : QString();
}

bool JosekiBook::hasMove(const QString &sfen, const QString &usiMove) const
{
    const auto it = m_positions.constFind(positionKeyOf(sfen));
    const std::optional<quint32> code = findMoveCode(usiMove);
    return it != m_positions.constEnd() && code && indexOf(*resolveMoves(*it, plyOf(sfen)), *code) >= 0;
}

void JosekiBook::putMove(const QString &sfen, const JosekiMove &move)
{
    MoveList &moves = findOrCreateMoves(positionKeyOf(sfen), sfen);
    const quint32 code = encodeMove(move.move);
    const qsizetype index = indexOf(moves, code);
    if (index >= 0) {
        assign(moves[index], move);
        return;
    }
    StoredMove added;
    added.move = code;
    assign(added, move);
    moves.append(added);
}

bool JosekiBook::updateMove(const QString &sfen, const JosekiMove &move, NextMoveUpdate next)
{
    const auto it = m_positions.find(positionKeyOf(sfen));
    const std::optional<quint32> code = findMoveCode(move.move);
    if (it == m_positions.end() || !code) return false;
    MoveList &moves = *resolveMoves(*it, plyOf(sfen));
    const qsizetype index = indexOf(moves, *code);
    if (index < 0) return false;
    StoredMove &existing = moves[index];
    if (next == NextMoveUpdate::Replace) existing.next = move.nextMove ? encodeMove(*move.nextMove) : kNoMove;
    existing.value = move.value;
    existing.depth = move.depth;
    existing.frequency = move.frequency;
    existing.comment = storeComment(move.comment, existing.comment);
    return true;
}

bool JosekiBook::moveTo(const QString &sfen, const QString &usiMove, int index)
{
    const auto it = m_positions.find(positionKeyOf(sfen));
    const std::optional<quint32> code = findMoveCode(usiMove);
    if (it == m_positions.end() || !code) return false;
    MoveList &moves = *resolveMoves(*it, plyOf(sfen));
    const qsizetype from = indexOf(moves, *code);
    if (from < 0) return false;
    const qsizetype to = qBound(qsizetype(0), qsizetype(index), moves.size() - 1);
    if (from == to) return false;
    moves.move(from, to);
    return true;
}

bool JosekiBook::sortMoves(const QString &sfen, SortKey key)
{
    const auto it = m_positions.find(positionKeyOf(sfen));
    if (it == m_positions.end()) return false;
    MoveList &moves = *resolveMoves(*it, plyOf(sfen));
    const auto higher = [key](const StoredMove &a, const StoredMove &b) {
        const auto rank = [key](const StoredMove &m) {
            return key == SortKey::Frequency ? std::pair<qint32, qint32>{m.frequency, m.value}
                                             : std::pair<qint32, qint32>{m.value, m.frequency};
        };
        return rank(a) > rank(b);
    };
    if (std::is_sorted(moves.begin(), moves.end(), higher)) return false;
    std::stable_sort(moves.begin(), moves.end(), higher);
    return true;
}

JosekiBook::PositionSnapshot JosekiBook::takePositionSnapshot(const QString &sfen) const
{
    PositionSnapshot snap;
    snap.key = positionKeyOf(sfen);
    const auto it = m_positions.constFind(snap.key);
    if (it == m_positions.constEnd()) return snap;
    snap.groups.reserve(1 + it->extra.size());
    snap.groups.append({it->ply, unpackMoves(it->moves)});
    for (const PlyEntry &extra : it->extra) {
        snap.groups.append({extra.ply, unpackMoves(extra.moves)});
    }
    return snap;
}

void JosekiBook::restorePositionSnapshot(const PositionSnapshot &snapshot)
{
    if (snapshot.key.isEmpty()) return;
    const auto existing = m_positions.find(snapshot.key);
    if (existing != m_positions.end()) {
        for (const StoredMove &m : std::as_const(existing->moves)) releaseComment(m.comment);
        for (const PlyEntry &extra : std::as_const(existing->extra)) {
            for (const StoredMove &m : extra.moves) releaseComment(m.comment);
        }
        if (snapshot.groups.isEmpty()) {
            m_positions.erase(existing);
            return;
        }
    } else if (snapshot.groups.isEmpty()) {
        return;
    }

    const auto packGroup = [this](const QList<JosekiMove> &src) {
        MoveList dst;
        dst.reserve(src.size());
        for (const JosekiMove &move : src) {
            StoredMove packed;
            packed.move = encodeMove(move.move);
            assign(packed, move);
            dst.append(packed);
        }
        return dst;
    };

    PositionRecord record;
    record.ply = snapshot.groups.constFirst().ply < 1 ? 1 : snapshot.groups.constFirst().ply;
    record.moves = packGroup(snapshot.groups.constFirst().moves);
    record.extra.reserve(snapshot.groups.size() - 1);
    for (qsizetype i = 1; i < snapshot.groups.size(); ++i) {
        const PositionSnapshot::Group &g = snapshot.groups.at(i);
        record.extra.append({g.ply < 1 ? 1 : g.ply, packGroup(g.moves)});
    }
    m_positions.insert(snapshot.key, std::move(record));
}

bool JosekiBook::removeMove(const QString &sfen, const QString &usiMove)
{
    const auto it = m_positions.find(positionKeyOf(sfen));
    const std::optional<quint32> code = findMoveCode(usiMove);
    if (it == m_positions.end() || !code) return false;
    int extraIndex = -1;
    MoveList *moves = resolveMoves(*it, plyOf(sfen), &extraIndex);
    const qsizetype index = indexOf(*moves, *code);
    if (index < 0) return false;
    releaseComment(moves->at(index).comment);
    moves->removeAt(index);
    if (moves->isEmpty()) {
        if (extraIndex >= 0) {
            it->extra.removeAt(extraIndex);
        } else if (!it->extra.isEmpty()) {
            PlyEntry promoted = it->extra.takeFirst();
            it->ply = promoted.ply;
            it->moves = std::move(promoted.moves);
        } else {
            m_positions.erase(it);
        }
    }
    return true;
}

bool JosekiBook::addPlayedMove(const QString &sfen, const QString &usiMove, int count, const QString &comment)
{
    MoveList &moves = findOrCreateMoves(positionKeyOf(sfen), sfen);
    const quint32 code = encodeMove(usiMove);
    const qsizetype index = indexOf(moves, code);
    if (index >= 0) {
        StoredMove &existing = moves[index];
        existing.frequency = saturatedSum(existing.frequency, count);
        if (existing.comment == 0) existing.comment = storeComment(comment);
        return false;
    }
    StoredMove added;
    added.move = code;
    added.next = kNoMove;
    added.frequency = count;
    added.comment = storeComment(comment);
    moves.append(added);
    return true;
}

void JosekiBook::mergeGroup(MoveList &targetMoves, const MoveList &incomingMoves, const JosekiBook &other,
                            const MergeOptions &options, MergeStats &stats)
{
    const auto remap = [this, &other](quint32 code) {
        return code >= kTokenBase ? encodeMove(other.decodeMove(code)) : code;
    };
    constexpr qsizetype kHashThreshold = 16;
    const bool useHash = (targetMoves.size() + incomingMoves.size()) > kHashThreshold;
    QHash<quint32, qsizetype> indexByCode;
    if (useHash) {
        indexByCode.reserve(targetMoves.size() + incomingMoves.size());
        for (qsizetype i = targetMoves.size() - 1; i >= 0; --i) indexByCode.insert(targetMoves.at(i).move, i);
    }

    for (const StoredMove &packed : incomingMoves) {
        const quint32 code = remap(packed.move);
        qsizetype foundIndex = -1;
        if (useHash) {
            const auto found = indexByCode.constFind(code);
            if (found != indexByCode.constEnd()) foundIndex = *found;
        } else {
            for (qsizetype i = 0; i < targetMoves.size(); ++i) {
                if (targetMoves.at(i).move == code) {
                    foundIndex = i;
                    break;
                }
            }
        }
        if (foundIndex < 0) {
            StoredMove move = packed;
            move.move = code;
            move.next = remap(packed.next);
            move.comment = packed.comment != 0 ? storeComment(other.commentAt(packed.comment)) : 0;
            if (useHash) indexByCode.insert(code, targetMoves.size());
            targetMoves.append(move);
            ++stats.addedMoves;
            continue;
        }
        StoredMove &target = targetMoves[foundIndex];
        const qint32 frequency = options.sumFrequency ? saturatedSum(target.frequency, packed.frequency)
                                 : options.preferIncoming ? packed.frequency
                                                          : target.frequency;
        if (options.preferIncoming) {
            target.next = remap(packed.next);
            target.value = packed.value;
            target.depth = packed.depth;
            if (packed.comment != 0) {
                const QString comment = other.commentAt(packed.comment);
                if (!comment.isEmpty()) target.comment = storeComment(comment, target.comment);
            }
        }
        target.frequency = frequency;
        ++stats.updatedMoves;
    }
}

JosekiBook::MergeStats JosekiBook::mergeFrom(const JosekiBook &other, const MergeOptions &options,
                                             const CancelFlag &cancel)
{
    MergeStats stats;
    m_positions.reserve(m_positions.size() + other.m_positions.size());
    const auto remap = [this, &other](quint32 code) {
        return code >= kTokenBase ? encodeMove(other.decodeMove(code)) : code;
    };
    const auto copyList = [&](const MoveList &src) {
        MoveList dst;
        dst.reserve(src.size());
        for (const StoredMove &packed : src) {
            StoredMove move = packed;
            move.move = remap(packed.move);
            move.next = remap(packed.next);
            move.comment = packed.comment != 0 ? storeComment(other.commentAt(packed.comment)) : 0;
            dst.append(move);
            ++stats.addedMoves;
        }
        return dst;
    };

    int processed = 0;
    for (auto it = other.m_positions.constBegin(); it != other.m_positions.constEnd(); ++it) {
        if ((++processed & 0x3FF) == 0 && isCanceled(cancel)) return stats;
        const PositionRecord &incoming = it.value();
        const auto existing = m_positions.find(it.key());
        if (existing == m_positions.end()) {
            PositionRecord copied;
            copied.ply = incoming.ply;
            copied.moves = copyList(incoming.moves);
            copied.extra.reserve(incoming.extra.size());
            for (const PlyEntry &extra : incoming.extra) copied.extra.append({extra.ply, copyList(extra.moves)});
            m_positions.insert(it.key(), std::move(copied));
            ++stats.addedPositions;
            continue;
        }

        // 同じ手数の登録（無ければ最初の登録）へ足す。手数違いが無い通常ケースはハッシュ確保を省略する
        if (existing->extra.isEmpty() && incoming.extra.isEmpty()) {
            mergeGroup(existing->moves, incoming.moves, other, options, stats);
            continue;
        }

        const auto findTarget = [&existing](int ply) -> MoveList & {
            if (existing->ply == ply) return existing->moves;
            for (PlyEntry &extra : existing->extra) {
                if (extra.ply == ply) return extra.moves;
            }
            return existing->moves;
        };
        mergeGroup(findTarget(incoming.ply), incoming.moves, other, options, stats);
        for (const PlyEntry &extra : incoming.extra) {
            mergeGroup(findTarget(extra.ply), extra.moves, other, options, stats);
        }
    }
    return stats;
}

JosekiCapabilities JosekiBook::usedCapabilities() const
{
    JosekiCapabilities used;
    const auto inspectMoves = [&used](const MoveList &moves) {
        for (const StoredMove &move : moves) {
            if (move.next != kNoMove) used |= JosekiCapability::NextMove;
            if (move.value != 0) used |= JosekiCapability::Value;
            if (move.depth != 0) used |= JosekiCapability::Depth;
            if (move.frequency != 0) used |= JosekiCapability::Frequency;
            if (move.comment != 0) used |= JosekiCapability::Comment;
            if ((used & (JosekiCapability::NextMove | JosekiCapability::Value | JosekiCapability::Depth
                         | JosekiCapability::Frequency | JosekiCapability::Comment))
                == (JosekiCapability::NextMove | JosekiCapability::Value | JosekiCapability::Depth
                    | JosekiCapability::Frequency | JosekiCapability::Comment)) {
                return;
            }
        }
    };
    for (auto it = m_positions.constBegin(); it != m_positions.constEnd(); ++it) {
        const PositionRecord &entries = it.value();
        if (!entries.extra.isEmpty()) used |= JosekiCapability::MultiplePlies;
        inspectMoves(entries.moves);
        for (const PlyEntry &extra : entries.extra) inspectMoves(extra.moves);
        if (used == JosekiCapability::All) break;
    }
    return used;
}

void JosekiBook::clear()
{
    m_positions.clear();
    m_tokens.clear();
    m_tokenCodes.clear();
    m_comments = QStringList{QString()};
    m_freeComments.clear();
}
