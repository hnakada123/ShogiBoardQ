/// @file yaneuraoubookcodec.cpp
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）のバイト列読み込み・保存コーデックの実装

#include "yaneuraoubookcodec.h"

#include "kifutextdecoder.h"
#include "logcategories.h"
#include "shogiguibookcodec.h"
#include "usimove.h"
#include "yaneuraoubinbookcodec.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

constexpr qint64 kMaxBookBytes = 512LL * 1024 * 1024;
constexpr qint64 kMaxBookLineBytes = 1024LL * 1024;
constexpr qint64 kMaxBookPositions = 4'000'000;
constexpr qint64 kMaxBookMoves = 16'000'000;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

QByteArrayView trimmedBytes(QByteArrayView view)
{
    qsizetype begin = 0;
    qsizetype end = view.size();
    while (begin < end && isAsciiSpace(view.at(begin))) ++begin;
    while (end > begin && isAsciiSpace(view.at(end - 1))) --end;
    return view.sliced(begin, end - begin);
}

bool containsCaseInsensitive(QByteArrayView haystack, QByteArrayView needle)
{
    if (needle.isEmpty() || haystack.size() < needle.size()) return false;
    const auto upper = [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; };
    for (qsizetype i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (qsizetype j = 0; j < needle.size(); ++j) {
            if (upper(haystack.at(i + j)) != upper(needle.at(j))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

qint32 parseInt32OrZero(QByteArrayView token)
{
    qint32 value = 0;
    const char *first = token.data();
    const char *last = first + token.size();
    const auto res = std::from_chars(first, last, value);
    return (res.ec == std::errc() && res.ptr == last) ? value : 0;
}

/// 空白区切りで先頭 5 フィールドと残り（6 フィールド目以降）を切り出す
int splitMoveFields(QByteArrayView line, std::array<QByteArrayView, 5> &fields, QByteArrayView &rest)
{
    int count = 0;
    qsizetype i = 0;
    const qsizetype n = line.size();
    while (i < n && count < 5) {
        while (i < n && line.at(i) == ' ') ++i;
        if (i >= n) break;
        const qsizetype start = i;
        while (i < n && line.at(i) != ' ') ++i;
        fields[static_cast<size_t>(count++)] = line.sliced(start, i - start);
    }
    while (i < n && line.at(i) == ' ') ++i;
    rest = (i < n) ? line.sliced(i) : QByteArrayView{};
    return count;
}

QString normalizeInlineComment(QByteArrayView rest)
{
    QByteArray joined;
    joined.reserve(rest.size());
    qsizetype i = 0;
    while (i < rest.size()) {
        while (i < rest.size() && rest.at(i) == ' ') ++i;
        if (i >= rest.size()) break;
        const qsizetype start = i;
        while (i < rest.size() && rest.at(i) != ' ') ++i;
        if (!joined.isEmpty()) joined += ' ';
        joined.append(rest.data() + start, i - start);
    }
    return QString::fromUtf8(joined);
}

bool isValidUsiMoveBytes(QByteArrayView token)
{
    return UsiMove::parse(QString::fromUtf8(token)).has_value();
}

QString validateLoadFlags(const QString &filePath, bool hasValidHeader, bool hasSfenLine, bool hasMoveLine,
                          bool hasContentLine)
{
    if (!hasValidHeader) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王定跡フォーマット(YANEURAOU-DB2016)ではありません。\n"
            "ヘッダー行（#YANEURAOU-DB2016 等）が見つかりませんでした。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    if (!hasSfenLine && hasContentLine) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "定跡ファイルにSFEN行が見つかりませんでした。\n\n"
            "やねうら王定跡フォーマットでは「sfen 」で始まる局面行が必要です。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    if (hasSfenLine && !hasMoveLine) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "定跡ファイルに有効な指し手行が見つかりませんでした。\n\n"
            "やねうら王定跡フォーマットでは指し手行に少なくとも5つのフィールド\n"
            "（指し手 予想応手 評価値 深さ 出現頻度）が必要です。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    return {};
}

} // namespace

// ============================================================
// YaneuraouBookCodec
// ============================================================

struct YaneuraouBookCodec::Loader {
    explicit Loader(JosekiBook &target) : book(target) {}

    JosekiBook &book;
    QByteArray currentKey;
    int currentPly = 1;
    bool hasCurrent = false;
    JosekiBook::MoveList pending;
    QSet<quint32> pendingMoves;
    bool attachComment = false;
    bool hasValidHeader = false;
    bool hasSfenLine = false;
    bool hasMoveLine = false;
    bool hasContentLine = false;
    int invalidLineCount = 0;

    struct Registration {
        int ply = 1;
        JosekiBook::MoveList moves;
        QSet<quint32> codes;
    };
    struct RepeatedPosition {
        QList<Registration> registrations;
        QHash<int, qsizetype> byPly;
    };
    QHash<QByteArray, RepeatedPosition> repeated;

    void flush()
    {
        if (pending.isEmpty()) return;
        const auto it = book.m_positions.find(currentKey);
        if (it == book.m_positions.end()) {
            JosekiBook::PositionEntries entries;
            entries.ply = currentPly;
            entries.moves = std::move(pending);
            book.m_positions.insert(currentKey, std::move(entries));
        } else {
            RepeatedPosition &position = repeated[currentKey];
            if (position.registrations.isEmpty()) {
                const auto pushExisting = [&position](int ply, const JosekiBook::MoveList &moves) {
                    Registration reg;
                    reg.ply = ply;
                    reg.moves = moves;
                    for (const auto &m : moves) reg.codes.insert(m.move);
                    position.byPly.insert(ply, position.registrations.size());
                    position.registrations.append(std::move(reg));
                };
                pushExisting(it->ply, it->moves);
                for (const auto &extra : it->extra) pushExisting(extra.ply, extra.moves);
            }
            const auto same = position.byPly.constFind(currentPly);
            if (same == position.byPly.constEnd()) {
                position.byPly.insert(currentPly, position.registrations.size());
                position.registrations.append(Registration{currentPly, std::move(pending), std::move(pendingMoves)});
            } else {
                Registration &reg = position.registrations[*same];
                for (const JosekiBook::PackedMove &move : std::as_const(pending)) {
                    if (reg.codes.contains(move.move)) continue;
                    reg.moves.append(move);
                    reg.codes.insert(move.move);
                }
            }
        }
        pending.clear();
        pendingMoves.clear();
    }

    qint64 sfenCount = 0;
    qint64 moveCount = 0;
    bool limitExceeded = false;

    void processLine(QByteArrayView line, qint64 lineNumber)
    {
        if (limitExceeded) return;
        if (line.at(0) == '#') {
            if (containsCaseInsensitive(line, "YANEURAOU")) {
                hasValidHeader = true;
                return;
            }
            if (attachComment && !pending.isEmpty())
                book.appendCommentLine(pending.last().comment, QString::fromUtf8(line.sliced(1)));
            return;
        }

        hasContentLine = true;
        if (line.startsWith("sfen ")) {
            flush();
            if (++sfenCount > kMaxBookPositions) {
                limitExceeded = true;
                return;
            }
            const QString sfen = QString::fromUtf8(trimmedBytes(line.sliced(5)));
            currentKey = JosekiBook::keyOf(sfen);
            currentPly = JosekiBook::plyOf(sfen).value_or(1);
            hasCurrent = true;
            attachComment = false;
            hasSfenLine = true;
            return;
        }
        if (!hasCurrent) return;

        std::array<QByteArrayView, 5> fields;
        QByteArrayView rest;
        const int fieldCount = splitMoveFields(line, fields, rest);
        if (fieldCount < 5) {
            ++invalidLineCount;
            qCWarning(lcKifu) << "Invalid line format at line" << lineNumber << ": expected 5+ fields, got" << fieldCount;
            return;
        }
        if (!isValidUsiMoveBytes(fields[0])) {
            ++invalidLineCount;
            qCWarning(lcKifu) << "Invalid move format at line" << lineNumber << ":" << QString::fromUtf8(fields[0]);
        }
        hasMoveLine = true;
        const quint32 code = book.encodeMoveBytes(fields[0]);
        attachComment = !pendingMoves.contains(code);
        if (!attachComment) return;
        if (++moveCount > kMaxBookMoves) {
            limitExceeded = true;
            return;
        }
        pendingMoves.insert(code);

        JosekiBook::PackedMove move;
        move.move = code;
        move.next = book.encodeMoveBytes(fields[1]);
        move.value = parseInt32OrZero(fields[2]);
        move.depth = parseInt32OrZero(fields[3]);
        move.frequency = parseInt32OrZero(fields[4]);
        if (!rest.isEmpty()) move.comment = book.storeComment(normalizeInlineComment(rest));
        pending.append(move);
    }

    void finish()
    {
        flush();
        for (auto it = repeated.begin(); it != repeated.end(); ++it) {
            if (it->registrations.isEmpty()) continue;
            JosekiBook::PositionEntries entries;
            entries.ply = it->registrations.first().ply;
            entries.moves = std::move(it->registrations.first().moves);
            for (qsizetype i = 1; i < it->registrations.size(); ++i)
                entries.extra.append({it->registrations.at(i).ply, std::move(it->registrations[i].moves)});
            book.m_positions.insert(it.key(), std::move(entries));
        }
    }
};

JosekiLoadResult YaneuraouBookCodec::load(const QString &filePath, const CancelFlag &cancel)
{
    JosekiLoadResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QFile file;
    // 通常のファイルだけをサイズ上限つきで読む（FIFO・デバイス・TOCTOU・巨大ファイルによる OOM を防ぐ）
#ifdef Q_OS_UNIX
    const int fd = ::open(QFile::encodeName(filePath).constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return result;
    }
    struct stat opened {};
    if (::fstat(fd, &opened) != 0 || !S_ISREG(opened.st_mode)) {
        ::close(fd);
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return result;
    }
    if (opened.st_size > kMaxBookBytes) {
        ::close(fd);
        result.errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
            .arg(kMaxBookBytes / (1024 * 1024)).arg(filePath);
        return result;
    }
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return result;
    }
#else
    const QFileInfo info(filePath);
    if (!info.isFile()) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return result;
    }
    if (info.size() > kMaxBookBytes) {
        result.errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
            .arg(kMaxBookBytes / (1024 * 1024)).arg(filePath);
        return result;
    }
    file.setFileName(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを開けませんでした: %1")).arg(filePath);
        return result;
    }
#endif

    Loader loader(result.book);
    qint64 lineNumber = 0;
    qint64 totalBytesRead = 0;
    QByteArray rawLine;
    while (!file.atEnd()) {
        if ((lineNumber & 0xFFF) == 0 && isCanceled(cancel)) {
            result.book.clear();
            result.canceled = true;
            return result;
        }
        rawLine = file.readLine(kMaxBookLineBytes + 1);
        if (rawLine.isEmpty()) break;
        if (rawLine.size() > kMaxBookLineBytes && !rawLine.endsWith('\n')) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book line exceeds %1 KB: %2")
                .arg(kMaxBookLineBytes / 1024).arg(filePath);
            return result;
        }
        totalBytesRead += rawLine.size();
        if (totalBytesRead > kMaxBookBytes) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book exceeds %1 MB: %2")
                .arg(kMaxBookBytes / (1024 * 1024)).arg(filePath);
            return result;
        }
        ++lineNumber;
        QByteArrayView view(rawLine);
        if (lineNumber == 1 && view.startsWith("\xEF\xBB\xBF")) view = view.sliced(3);
        const QByteArrayView line = trimmedBytes(view);
        if (!line.isEmpty()) loader.processLine(line, lineNumber);
        if (loader.limitExceeded) {
            result.book.clear();
            result.errorMessage = QStringLiteral("Joseki book exceeds entry limits: %1").arg(filePath);
            return result;
        }
    }
    loader.finish();

    result.errorMessage = validateLoadFlags(filePath, loader.hasValidHeader, loader.hasSfenLine,
                                            loader.hasMoveLine, loader.hasContentLine);
    if (!result.errorMessage.isEmpty()) {
        result.book.clear();
        return result;
    }

    result.success = true;
    qCInfo(lcKifu) << "Parsed" << result.book.positionCount() << "positions from" << filePath;
    if (loader.invalidLineCount > 0) qCWarning(lcKifu) << loader.invalidLineCount << "lines had invalid format";
    return result;
}

JosekiSaveResult YaneuraouBookCodec::save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    JosekiSaveResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }

    QList<QByteArray> keys = book.m_positions.keys();
    std::sort(keys.begin(), keys.end());
    constexpr qsizetype kChunkSize = 1 << 20;
    QByteArray out;
    out.reserve(kChunkSize + 4096);
    out += "#YANEURAOU-DB2016 1.00\n";
    bool written = true;
    int savedCount = 0;

    const auto appendGroup = [&](const QByteArray &key, int ply, const JosekiBook::MoveList &moves) {
        out += "sfen " + key + ' ' + QByteArray::number(ply) + '\n';
        ++savedCount;
        for (const JosekiBook::PackedMove &packed : moves) {
            book.appendMoveText(out, packed.move);
            out += ' ';
            book.appendMoveText(out, packed.next);
            out += ' ' + QByteArray::number(packed.value) + ' ' + QByteArray::number(packed.depth) + ' '
                + QByteArray::number(packed.frequency) + '\n';
            const QString comment =
                KifuTextDecoder::sanitizeSingleLine(book.m_comments.value(static_cast<qsizetype>(packed.comment)));
            if (!comment.isEmpty()) out += '#' + comment.toUtf8() + '\n';
        }
    };

    for (const QByteArray &key : std::as_const(keys)) {
        const JosekiBook::PositionEntries &entries = *book.m_positions.constFind(key);
        appendGroup(key, entries.ply, entries.moves);
        for (const JosekiBook::PlyEntry &extra : entries.extra) appendGroup(key, extra.ply, extra.moves);
        if (out.size() >= kChunkSize) {
            if (isCanceled(cancel)) {
                file.cancelWriting();
                result.canceled = true;
                return result;
            }
            written = file.write(out) == out.size();
            out.clear();
            if (!written) break;
        }
    }
    if (isCanceled(cancel)) {
        file.cancelWriting();
        result.canceled = true;
        return result;
    }
    if (written) written = file.write(out) == out.size();

    if (!written) {
        result.errorMessage =
            translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイル書き込み中にエラーが発生しました: %1")).arg(filePath);
        file.cancelWriting();
        return result;
    }
    if (!file.commit()) {
        result.errorMessage = translated(QT_TRANSLATE_NOOP("JosekiBook", "ファイルを保存できませんでした: %1")).arg(filePath);
        return result;
    }
    result.success = true;
    result.savedCount = savedCount;
    return result;
}

namespace JosekiBookFile {

JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel)
{
    if (isYbbSuffix(filePath) || YaneuraouBinBookCodec::hasYbbMagic(filePath)) {
        return YaneuraouBinBookCodec::load(filePath, cancel);
    }
    if (isSbkSuffix(filePath)) {
        return ShogiGuiBookCodec::load(filePath, cancel);
    }
    return YaneuraouBookCodec::load(filePath, cancel);
}

JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    if (isYbbSuffix(filePath)) {
        return YaneuraouBinBookCodec::save(filePath, book, cancel);
    }
    if (isSbkSuffix(filePath)) {
        return ShogiGuiBookCodec::save(filePath, book, cancel);
    }
    return YaneuraouBookCodec::save(filePath, book, cancel);
}

} // namespace JosekiBookFile
