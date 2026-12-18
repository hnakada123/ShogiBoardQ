#ifndef PIECESTYLECATALOG_H
#define PIECESTYLECATALOG_H

/// @file piecestylecatalog.h
/// @brief 駒のセットの表（ID・分類・表示名・メタデータ・画像の場所）

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <optional>

/**
 * @brief 駒のセットの一覧と画像ファイルの解決
 *
 * 標準の駒（standard）のみバイナリ内蔵リソース（:/pieces/）に保持し、
 * 同梱の追加セットは外部の pieces/<id>/ フォルダから、
 * ユーザー自作駒は AppPaths::dataDirectory()/pieces/<pack_id>/（ID: "custom:<pack_id>"）から読み込む。
 * 同梱の追加セットの画像は、Sente_|Gote_<駒ID>45.svg の30枚か、カスタム駒と同じ駒パックの形
 * （絵の駒 picture_*。sente_|gote_<駒ID>.png）で置く。どちらも駒の画像は `resolvePiece` で引く。
 * 外部フォルダが見つからない・破損している場合は標準の駒へ安全にフォールバックする。
 */
class PieceStyleCatalog
{
    Q_DECLARE_TR_FUNCTIONS(PieceStyleCatalog)

public:
    /// 外部駒画像 1 ファイルの上限サイズ（2 MiB）
    static constexpr qint64 kMaxPieceImageBytes = 2LL * 1024 * 1024;

    /// 分類。値は外観ダイアログの絞り込みの設定に保存するので、足すときは Count の前に足して既存の値を変えない
    /// （0 は「すべて」で、標準の駒はそこにだけ出る）。絞り込みに出す並びは filterFamilies()
    enum class Family { Standard, Torafu, Wood, Tint, Deep, Design, Chess, Alphabet, Custom, TwoChar, Count };

    struct Entry {
        QString id;              ///< 保存する名前（standard / 同梱ID / "custom:<pack_id>"）
        Family family = Family::Standard;
        QString name;            ///< 公式駒は翻訳キー、カスタム駒は manifest の name またはフォルダ名
        QString author;
        QString license;
        QString description;
        bool isCustom = false;
        bool hasGeneratorRecipe = false;
    };

    struct ResolvedPiece {
        QString filePath;        ///< ":/pieces/..." または検証済み外部ファイルの正規化パス
        bool rotate180 = false;  ///< 後手用省略時に先手用を 180° 回転して描画するか
    };

    /// 現在利用可能な駒のセットの表（並びは外観ダイアログの一覧の並び。先頭は常に標準の駒）
    static const QList<Entry>& entries();
    static QStringList ids();
    static bool contains(const QString& id);
    static std::optional<Entry> findEntry(const QString& id);
    /// 標準の駒の ID（知らない ID や欠損時の代わりにも使う）
    static QString standardId() { return QStringLiteral("standard"); }
    /// 表示名（公式駒は現在の言語で翻訳済み。知らない ID は標準の駒の名前）
    static QString displayName(const QString& id);
    static Family family(const QString& id);
    /// 分類の表示名（絞り込みの項目。Standard は無い）
    static QString familyName(Family family);
    /// 絞り込みに出す分類の並び（Standard を除くすべて。一覧の駒のセットの並びと同じ順）
    static const QList<Family>& filterFamilies();

    /// 駒の画像のパスの前半（末尾 '/' 付き。知らない ID や外部欠損時は ":/pieces/"）
    static QString resourcePrefix(const QString& id);

    /// 指定した駒画像ファイルへの安全なパスを返す（外部欠損・不正・上限超過時は標準の駒へフォールバック）
    static QString resolvePieceFile(const QString& id, const QString& fileName);

    /// 駒識別子（"fu", "ou", "gyoku" 等）と向きから画像ファイルと回転要否を解決する
    static ResolvedPiece resolvePiece(const QString& id, const QString& pieceName, bool gote);

    /// 同梱の外部 pieces/ フォルダの正規化済みパス（見つからない場合は空文字列）
    static QString bundledPiecesDirectory();
    /// ユーザー自作駒フォルダのパス（未作成でもパスを返す）
    static QString customPiecesDirectory();

    /// 同梱外部 pieces/ フォルダを明示指定する（空文字列は「外部フォルダ無し」を再現。主にテスト用）
    static void setBundledPiecesDirectoryOverride(const QString& directory);
    /// 外部 pieces/ フォルダの明示指定を解除し、自動探索に戻す
    static void clearBundledPiecesDirectoryOverride();
    /// ユーザー自作駒フォルダを明示指定する（空文字列は「カスタム駒無し」を再現。主にテスト用）
    static void setCustomPiecesDirectoryOverride(const QString& directory);
    /// ユーザー自作駒フォルダの明示指定を解除し、既定の AppPaths::dataDirectory()/pieces へ戻す
    static void clearCustomPiecesDirectoryOverride();
    /// 外部・カスタムフォルダの検出結果を再読み込みする
    static void reload();
    /// reload() ごとに増える世代番号（PieceImageProvider のキャッシュ無効化に使う）
    static quint64 generation();
};

#endif // PIECESTYLECATALOG_H
