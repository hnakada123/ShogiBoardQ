/// @file jkfexporter.cpp
/// @brief JKF形式棋譜エクスポータクラスの実装

#include "jkfexporter.h"
#include "jkfformatter.h"
#include "terminalcodes.h"
#include "jkfcodec.h"
#include "kifuexportcommon.h"
#include "kifuexportmetadata.h"
#include "kifparsetypes.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunodereplay.h"
#include "sfenutils.h"
#include "usiposition.h"
#include "shogiposition.h"
#include "logcategories.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

// ========================================
// JKF構築用の内部関数
// ========================================

// コメントを行ごとの配列にする（空なら空の配列）
static QJsonArray commentLines(const QString& comment)
{
    QJsonArray lines;
    if (comment.isEmpty()) return lines;
    static const QRegularExpression newlineRe(QStringLiteral("\r?\n"));
    const QStringList parts = comment.split(newlineRe);
    for (const QString& line : parts) {
        lines.append(line);
    }
    return lines;
}

// JKF形式のヘッダ部分を構築
static QJsonObject buildJkfHeader(const KifuExportMetadata& ctx)
{
    QJsonObject header;

    for (const auto& item : std::as_const(ctx.gameInfoItems)) {
        const QString key = item.key.trimmed();
        const QString val = item.value.trimmed();
        if (!key.isEmpty()) {
            header[key] = val;
        }
    }

    return header;
}

QStringList JkfExporter::lostGameInfo(const QList<KifGameInfoItem>& gameInfo)
{
    // header は見出しをキーにした JSON のオブジェクトなので、同じ見出しの項目は最後の1つだけが残る
    return KifuExportCommon::lostGameInfoKeys(gameInfo, [&gameInfo](const KifGameInfoItem& item) {
        for (auto last = gameInfo.crbegin(); last != gameInfo.crend(); ++last)
            if (last->key.trimmed() == item.key) return last->value.trimmed() == item.value;
        return false;
    });
}

// JKF形式の初期局面部分を構築
static QJsonObject buildJkfInitial(const QString& startSfen)
{
    QJsonObject initial;

    const QString preset = JkfCodec::presetFromSfen(startSfen);
    // 古い読み込み実装にも伝わる基本の手合だけを preset で書く。
    // 後から追加された駒落ちは、標準の OTHER と盤・持駒・手番で正確に表す。
    static const QStringList portablePresets = {
        QStringLiteral("HIRATE"), QStringLiteral("KY"), QStringLiteral("KY_R"),
        QStringLiteral("KA"), QStringLiteral("HI"), QStringLiteral("HIKY"),
        QStringLiteral("2"), QStringLiteral("4"), QStringLiteral("6"),
        QStringLiteral("8"), QStringLiteral("10")};
    if (portablePresets.contains(preset)) {
        initial[QStringLiteral("preset")] = preset;
    } else {
        initial[QStringLiteral("preset")] = QStringLiteral("OTHER");

        const QJsonObject data = JkfFormatter::sfenToJkfData(startSfen);
        if (!data.isEmpty()) {
            initial[QStringLiteral("data")] = data;
        }
    }

    return initial;
}

// 書き出す変化の入れ子の深さの上限。forks は入れ子ごとに JSON を3段深くし、Qt の JSON の読み込みは
// 1024 段までなので、これより深い変化は読み直せない。再帰とスタックの深さもこれで抑える（セキュリティ監査 S5）
static constexpr int kMaxForkDepth = 300;

/**
 * @brief first から最初の子をたどった手順を JKF の moves の要素の列にする
 * @param replay first を指す前の局面。指し手を適用して進める
 * @param depth first の手順の変化の入れ子の深さ（本譜は 0）
 *
 * 指し手は、ノードの指し手（USI）と局面から作る。分岐点では、親の2番目以降の子からの手順を、
 * 代わられる手（先頭の子）の要素の forks に入れる。局面に合わない指し手のノードは書かず、
 * 局面をノードから取り直して続ける。入れ子が kMaxForkDepth を超える変化は書かない。
 */
static QJsonArray buildJkfMoves(const KifuBranchNode* first, KifuNodeReplay initialReplay)
{
    struct Frame {
        const KifuBranchNode* node = nullptr;
        KifuNodeReplay replay;
        int depth = 0;
        bool forksStarted = false;
        int nextForkChild = -1;
        QJsonArray currentForks;
        QJsonArray moves;
    };

    QList<Frame> stack;
    stack.append(Frame{first, std::move(initialReplay), 0, false, -1, {}, {}});

    while (!stack.isEmpty()) {
        Frame& frame = stack.back();
        if (frame.node == nullptr) {
            QJsonArray finished = std::move(frame.moves);
            stack.removeLast();
            if (stack.isEmpty()) return finished;
            if (!finished.isEmpty()) stack.back().currentForks.append(finished);
            continue;
        }

        const KifuBranchNode* node = frame.node;
        const KifuBranchNode* parent = node->parent();
        if (!frame.forksStarted) {
            frame.forksStarted = true;
            frame.currentForks = QJsonArray();
            if (parent != nullptr && parent->childAt(0) == node && parent->hasBranch()) {
                if (frame.depth >= kMaxForkDepth) {
                    qCWarning(lcKifu).noquote() << "toJkfLines: skipped variations nested deeper than" << kMaxForkDepth
                                                << "at ply" << node->ply();
                    frame.nextForkChild = -1;
                } else {
                    frame.nextForkChild = 1;
                }
            }
        }

        if (frame.nextForkChild > 0) {
            if (frame.nextForkChild < parent->childCount()) {
                const int childIdx = frame.nextForkChild++;
                const int childDepth = frame.depth + 1;
                KifuNodeReplay branchReplay = frame.replay.branchFrom(parent);
                stack.append(Frame{parent->childAt(childIdx), std::move(branchReplay), childDepth, false, -1, {}, {}});
                continue;
            }
            frame.nextForkChild = -1;
        }

        QJsonObject entry;
        if (node->isTerminal()) {
            QString special = TerminalCodes::csaSpecial(node->terminalType(), node->terminalSide(), true);
            if (special.isEmpty()) special = node->terminalLabel();
            if (!special.isEmpty()) entry[QStringLiteral("special")] = special;
        } else {
            const UsiMove move = node->move().move;
            if (frame.replay.canWrite(node))
                entry[QStringLiteral("move")] =
                    JkfFormatter::moveToJkf(frame.replay.board(), frame.replay.mover(), move, frame.replay.previousTo());
            if (!frame.replay.advance(node)) {
                qCWarning(lcKifu).noquote() << "toJkfLines: skipped a move that does not fit the position: ply="
                                            << node->ply() << "usi=" << move.toString();
                entry = QJsonObject();
            }
        }

        if (!entry.isEmpty()) {
            const QJsonObject time = JkfFormatter::timeToJkf(node->time());
            if (!time.isEmpty()) entry[QStringLiteral("time")] = time;
            const QJsonArray comments = commentLines(node->comment());
            if (!comments.isEmpty()) entry[QStringLiteral("comments")] = comments;
            if (!frame.currentForks.isEmpty()) entry[QStringLiteral("forks")] = frame.currentForks;
            frame.moves.append(entry);
        }

        frame.node = node->childAt(0);
        frame.forksStarted = false;
        frame.nextForkChild = -1;
    }
    return {};
}

// ========================================
// JkfExporter 本体
// ========================================

QStringList JkfExporter::exportLines(const KifuBranchTree& recordTree, const KifuExportMetadata& ctx)
{
    QStringList out;

    QJsonObject root;

    // 1) header
    root[QStringLiteral("header")] = buildJkfHeader(ctx);

    // 2) initial
    const QString startSfen = ctx.startSfen.trimmed().isEmpty() ? SfenUtils::hirateSfen()
                                                                : UsiPosition::sfenOf(ctx.startSfen);
    root[QStringLiteral("initial")] = buildJkfInitial(startSfen);

    // 3) moves（先頭は開始局面。本譜の手順と、分岐点ごとの forks）
    QJsonObject opening;
    QJsonArray movesArray;
    if (!recordTree.isEmpty()) {
        const KifuBranchNode* rootNode = recordTree.root();
        const QJsonArray comments = commentLines(rootNode->comment());
        if (!comments.isEmpty()) opening[QStringLiteral("comments")] = comments;

        movesArray = buildJkfMoves(rootNode->childAt(0), KifuNodeReplay(startSfen, rootNode->sfen()));
    }
    movesArray.prepend(opening);

    root[QStringLiteral("moves")] = movesArray;

    const QJsonDocument doc(root);
    out << QString::fromUtf8(doc.toJson(QJsonDocument::Compact));

    qCDebug(lcKifu).noquote() << "toJkfLines: generated JKF with"
                              << movesArray.size() << "moves";

    return out;
}
