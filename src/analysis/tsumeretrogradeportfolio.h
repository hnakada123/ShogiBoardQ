#ifndef TSUMERETROGRADEPORTFOLIO_H
#define TSUMERETROGRADEPORTFOLIO_H

/// @file tsumeretrogradeportfolio.h
/// @brief 金融工学・空間経済学に基づく親選択制御（共分散ポートフォリオ・リアルオプション時間価値・空間ピグー混雑課金）

#include <QJsonObject>
#include <QString>

#include <array>
#include <map>

/// 逆算ビームの親選択に「系統間の相関リスク管理（Markowitz 共分散）」「疎局面の伸びしろ価値（リアルオプション）」
/// 「1筋過密への混雑課金と4〜9筋補助（空間ピグー税）」を提供する軽量状態コンテナ。
class TsumeRetrogradePortfolio
{
public:
    /// 系統間類似度（共分散プロキシ）用の6次元正規化空間特徴ベクトル
    struct SpatialFeature {
        std::array<double, 6> values{};

        static SpatialFeature make(int kingFile, int kingRank, int attackPieces, int defendBoardPieces,
                                   double sacrificeRatio, double pieceEfficiency);
        double correlationWith(const SpatialFeature& other) const;
    };

    /// 親候補の評価に必要なスナップショット
    struct Query {
        QString lineage;
        SpatialFeature feature;
        int plies = 0;
        int targetMoves = 101;
        int kingFile = 0;
        int attackPieces = 0;
        int defendBoardPieces = 0;
        double pieceEfficiency = 0.0;
        int maxAttackPieces = 20;
    };

    void clear();

    /// 系統の空間特徴ベクトルを登録・移動平均更新する
    void registerLineageFeature(const QString& lineage, const SpatialFeature& feature);

    /// 親ノードの展開実績（系統および玉の筋）を記録する
    void recordExpansion(const QString& lineage, int kingFile);

    /// 共分散ポートフォリオ罰則＋リアルオプション時間価値＋空間ピグー課金/補助の合算スコア補正を返す
    double scoreAdjustment(const Query& query) const;

    int totalExpansions() const { return m_totalExpansions; }
    int trackedLineages() const { return static_cast<int>(m_lineageExpansions.size()); }

    /// チェックポイント保存用 JSON 出力（旧チェックポイントとの後方互換を保つ）
    QJsonObject toJson() const;
    /// チェックポイント JSON からの復元
    void loadJson(const QJsonObject& obj);

private:
    double covarianceRisk(const QString& lineage, const SpatialFeature& feature) const;
    static double realOptionValue(const Query& query);
    double spatialPigouAdjustment(int kingFile) const;

    std::array<int, 10> m_fileExpansions{};
    int m_totalExpansions = 0;
    std::map<QString, int> m_lineageExpansions;
    std::map<QString, SpatialFeature> m_lineageCentroids;
};

#endif // TSUMERETROGRADEPORTFOLIO_H
