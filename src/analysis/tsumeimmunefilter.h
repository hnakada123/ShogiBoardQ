#ifndef TSUMEIMMUNEFILTER_H
#define TSUMEIMMUNEFILTER_H

/// @file tsumeimmunefilter.h
/// @brief 自然免疫（数学的健全な局所合流余詰検出）と獲得免疫（余詰エピトープ抗体ライブラリ）

#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace shogi {
class Position;
}

namespace TsumeImmuneFilter {

/// 自然免疫（局所合流検出器）が見つけた数学的健全な余詰
struct ConfluenceCook {
    int ply = -1;       ///< 余詰を検出した攻方手番の手数（0 = 初手）
    QString mainMove;   ///< 主手順の攻手（USI）
    QString cookMove;   ///< 数学的に詰みが保証された別王手（USI）
    bool isTwoPly = false; ///< true: 2手手順前後・大駒遠回り合流 / false: 1手非限定・成不成合流・即詰み
};

/// 攻方持駒（歩..飛の7種）の単調支配比較用ベクトル
struct AttackerHand {
    std::array<std::uint8_t, 8> counts{};

    static AttackerHand fromPosition(const shogi::Position& pos);
    bool covers(const AttackerHand& required) const;
};

/// 玉座標＋玉中心 5×5 マスの ASCII 安全キー（"<kr><kc>:<50hex>"）を返す
std::string kmer5x5WithKing(const shogi::Position& pos);

/// 数学的 100% 健全な局所合流検出器（自然免疫・約 0.5ms/候補、偽陽性理論上 0%）。
/// 主手順 pv が詰み手順であることを前提に、各攻手局面 P_k で主手順以外の合法王手 alt を試し、
/// 玉方のすべての合法応手が即詰み、または 1〜2 手で主手順の後続局面 P_m（同一盤面かつ攻方持駒 >= P_m）へ
/// 合流する場合のみ ConfluenceCook を返す。allowFinalMoveAlternatives=true のとき最終手は対象外とする。
ConfluenceCook detectSoundConfluence(const QString& sfen, const QStringList& pv,
                                     bool checkTwoPly = true, bool allowFinalMoveAlternatives = true);

/// 獲得免疫：余詰を発生させた局面（厳密盤面＋攻方持駒下界＋両合法王手）を記憶・共有する数学的健全な抗体ライブラリ。
/// 単玉詰将棋では総駒数40枚保存により「盤面完全一致かつ攻方持駒 >= 学習時持駒」ならば玉方持駒 <= 学習時持駒が保証され、
/// 両攻手による詰みが単調支配定理により 100% 維持される（偽陽性 0.00%）。
class EpitopeLibrary
{
public:
    static constexpr int kDefaultMaxEpitopes = 8192;

    explicit EpitopeLibrary(int maxEpitopes = kDefaultMaxEpitopes);

    void clear();
    int size() const { return m_count; }
    bool isEmpty() const { return m_count == 0; }

    /// 余詰局面 cookPos と2つの詰む攻手（mainMove, cookMove）を抗体として記憶する。
    /// 新規登録時はワーカー間共有用のシリアライズ文字列を返し、既知・上限到達時は空文字列を返す。
    QString learn(const shogi::Position& cookPos, const QString& mainMove, const QString& cookMove);

    /// 開始局面 sfen・余詰局面までの手順 cookPath・2つの攻手から学習する。
    QString learnFromLine(const QString& startSfen, const QStringList& cookPath,
                          const QString& mainMove, const QString& cookMove);

    /// 他ワーカーから共有されたシリアライズ済み抗体トークンを検証して取り込む。
    bool addSerialized(const QString& token);

    /// 候補局面と PV 上の全攻手局面（O(1) ハッシュ照合）を走査し、既知の余詰エピトープに一致すれば true を返す。
    /// allowFinalMoveAlternatives=true のとき最終手局面はスキップする。
    bool matchesLine(const QString& sfen, const QStringList& pv, bool allowFinalMoveAlternatives = true) const;

    /// 単一の攻方手番局面が既知の余詰エピトープに一致すれば true を返す。
    bool matchesPosition(const shogi::Position& pos) const;

    /// 記憶している全抗体をシリアライズ文字列一覧で返す（チェックポイント・新規ワーカー共有用）。
    QStringList exportSerialized(int maxCount = 2048) const;

private:
    struct Entry {
        std::string boardSfen;
        AttackerHand reqHand;
        std::string moveA;
        std::string moveB;
    };

    bool insertEntry(std::uint64_t boardKey, const std::string& boardSfen, const AttackerHand& reqHand,
                     const std::string& moveA, const std::string& moveB);
    static QString formatToken(const std::string& boardSfen, const AttackerHand& reqHand,
                               const std::string& moveA, const std::string& moveB);
    static bool isLegalCheck(const shogi::Position& pos, const std::string& usi);

    int m_maxEpitopes = kDefaultMaxEpitopes;
    int m_count = 0;
    std::unordered_map<std::uint64_t, std::vector<Entry>> m_byBoardKey;
};

} // namespace TsumeImmuneFilter

#endif // TSUMEIMMUNEFILTER_H
