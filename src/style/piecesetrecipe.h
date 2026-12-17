#ifndef PIECESETRECIPE_H
#define PIECESETRECIPE_H

/// @file piecesetrecipe.h
/// @brief アプリ内駒制作機能のレシピ（書体・文字表記・駒面・木目・配色）とプリセット定義

#include "custompiecepack.h"

#include <QColor>
#include <QCoreApplication>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <array>
#include <optional>

/**
 * @brief アプリ内駒制作機能で 1 セットの駒を生成するためのレシピ
 *
 * manifest.json の "generator" オブジェクト（version 1）と相互変換でき、
 * 保存後の再編集・複製に使用する。文字の大きさ・縦横比・間隔・上下位置は 100 %（間隔は 4 %、位置は 0 %）が
 * 推奨の組み方で、1文字と2文字のどちらにも同じ値を使う（配置は PieceLettering）。
 */
struct PieceSetRecipe
{
    Q_DECLARE_TR_FUNCTIONS(PieceSetRecipe)

public:
    static constexpr int kGeneratorVersion = 1;
    static constexpr int kPieceCount = 15;

    static constexpr int kMinFontSizePercent = 60;
    static constexpr int kMaxFontSizePercent = 130;
    static constexpr int kMinAspectRatioPercent = 70;
    static constexpr int kMaxAspectRatioPercent = 130;
    static constexpr int kMinTwoCharSpacingPercent = -25;
    static constexpr int kMaxTwoCharSpacingPercent = 35;
    static constexpr int kMinVerticalOffsetPercent = -20;
    static constexpr int kMaxVerticalOffsetPercent = 20;
    /// 肉付け（文字の輪郭を太らせる段階。0 は付けない）
    static constexpr int kMinThickening = 0;
    static constexpr int kMaxThickening = 10;
    /// 同梱の楷書体に合わせた肉付け（2文字駒のプリセットが入れる）
    static constexpr int kBundledFontThickening = 3;
    static constexpr double kMinEdgeWidth = 0.0;
    static constexpr double kMaxEdgeWidth = 1.5;
    static constexpr double kMinGrainDensity = 0.0;
    static constexpr double kMaxGrainDensity = 0.25;

    /// 書体の出どころ
    enum class FontSource {
        System = 0,   ///< OS の書体（fontFamily・fontWeight）
        File,         ///< 利用者が指定したフォントファイル（fontFilePath）
        Bundled,      ///< 同梱の楷書体（PieceBundledFont）
    };

    enum class GrainPattern {
        None = 0,
        Straight,
        Tiger,
        Silk,
        Flow,
        Curl,
        Count,
    };

    enum class LetteringPreset {
        OneCharStandard = 0,
        OneCharSimplified,
        TwoCharShinjitai,
        TwoCharShinjitaiOneProm,
        TwoCharKyujitai,
        Count,
    };

    struct SurfacePreset {
        QString id;
        QString name;
        QColor surfaceTop;
        QColor surfaceBottom;
        QColor edgeColor;
        QColor inkColor;
        QColor promotedColor;
        QColor grainColor;
        GrainPattern grainPattern = GrainPattern::Straight;
        double grainDensity = 0.09;
        bool useGradient = true;
    };

    // --- メタデータ ---
    QString name;
    QString author;
    QString license;
    QString description;

    // --- 書体 ---
    FontSource fontSource = FontSource::System;
    QString fontFamily;
    int fontWeight = 500;   ///< QFont::Weight (100..900)
    QString fontFilePath;

    // --- 文字表記とレイアウト ---
    /// 順序は CustomPiecePack::pieceIdentifiers() と同一（fu, kyou, ..., ryuu）
    std::array<QString, kPieceCount> labels;
    int fontSizePercent = 100;
    int aspectRatioPercent = 100;
    int twoCharSpacingPercent = 4;
    int verticalOffsetPercent = 0;
    int thickening = 0;     ///< 肉付け（kMinThickening..kMaxThickening）

    // --- 駒面と配色 ---
    bool useGradient = true;
    QColor surfaceTop = QColor(QStringLiteral("#f9e8be"));
    QColor surfaceBottom = QColor(QStringLiteral("#dbbd83"));
    QColor edgeColor = QColor(QStringLiteral("#947544"));
    double edgeWidth = 0.55;
    QColor inkColor = QColor(QStringLiteral("#252017"));
    QColor promotedColor = QColor(QStringLiteral("#9f2729"));

    // --- 木目 ---
    GrainPattern grainPattern = GrainPattern::Straight;
    QColor grainColor = QColor(QStringLiteral("#927044"));
    double grainDensity = 0.09;

    /// 既定レシピ（標準 1 文字駒・糸柾ベース・日本語明朝優先）
    static PieceSetRecipe defaultRecipe();
    /// 環境で利用可能な日本語向け既定フォントファミリーを選ぶ
    static QString defaultFontFamily();

    static QString pieceId(int index);
    static int indexOfPieceId(const QString& pieceId);
    static bool isPromotedPiece(int index);
    static QString pieceDisplayName(int index);

    static QString grainPatternKey(GrainPattern pattern);
    static GrainPattern grainPatternFromKey(const QString& key);
    static QString grainPatternDisplayName(GrainPattern pattern);

    static QString letteringPresetName(LetteringPreset preset);
    static std::array<QString, kPieceCount> letteringPresetLabels(LetteringPreset preset);
    /// 表の駒を2文字で書くプリセットか
    static bool isTwoCharPreset(LetteringPreset preset);
    /// 文字を入れ替え、表記に合う書体にする: 2文字駒は同梱の楷書体と肉付け、1文字駒は同梱の楷書体を
    /// 使っていれば OS の書体に戻す。フォントファイルを指定しているときは文字だけを替える
    void applyLetteringPreset(LetteringPreset preset);

    /// 同梱 20 種の木肌バリエーション + 無地（単色）のプリセット一覧
    static QList<SurfacePreset> surfacePresets();
    void applySurfacePreset(const SurfacePreset& preset);

    /// manifest.json のメタデータ構造体へ変換する
    CustomPiecePack::Metadata toMetadata() const;

    /// manifest.json の "generator" オブジェクトへシリアライズする
    QJsonObject toGeneratorJson() const;

    /// manifest.json の "generator" オブジェクトとメタデータから復元する
    static std::optional<PieceSetRecipe> fromGeneratorJson(const QJsonObject& obj,
                                                           const CustomPiecePack::Metadata& metadata);
};

#endif // PIECESETRECIPE_H
