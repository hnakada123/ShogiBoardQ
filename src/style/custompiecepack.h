#ifndef CUSTOMPIECEPACK_H
#define CUSTOMPIECEPACK_H

/// @file custompiecepack.h
/// @brief カスタム駒パック（公開仕様 v1）の検証・取り込み・管理・テンプレート書き出し

#include "safepackstorage.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

/**
 * @brief 外部制作・アプリ内制作のカスタム駒パックを統一的に扱うユーティリティ
 *
 * 仕様の正本は docs/dev/custom-pieces-spec.md。
 * パストラバーサル・シンボリックリンク・サイズ上限・解像度上限を検証し、
 * 安全な通常ファイルのみを採用する。
 */
class CustomPiecePack
{
    Q_DECLARE_TR_FUNCTIONS(CustomPiecePack)

public:
    static constexpr int kSchemaVersion = SafePackStorage::kSchemaVersion;
    static constexpr qint64 kMaxImageBytes = 2LL * 1024 * 1024;       ///< 画像 1 ファイル上限（2 MiB）
    static constexpr qint64 kMaxManifestBytes = SafePackStorage::kMaxManifestBytes; ///< manifest.json 上限（64 KiB）
    static constexpr qint64 kMaxPackTotalBytes = 32LL * 1024 * 1024;  ///< パック総容量上限（32 MiB）
    static constexpr int kMaxPackFiles = 256;                         ///< パック内ファイル数上限（M3）
    static constexpr int kMaxRasterDimension = 2048;                  ///< ラスター画像縦横上限（2048 px）
    static constexpr int kMaxPackIdLength = SafePackStorage::kMaxPackIdLength;
    static constexpr int kMaxMetadataFieldLength = SafePackStorage::kMaxMetadataFieldLength;
    static constexpr int kMaxDescriptionLength = SafePackStorage::kMaxDescriptionLength;
    static constexpr int kPngTemplateSize = 512;

    enum class TemplateFormat {
        Svg,
        Png,
    };

    using Metadata = SafePackStorage::Manifest;

    struct ResolvedAsset {
        QString filePath;     ///< 正規化済みの実ファイルパス
        bool rotate180 = false; ///< 後手用画像省略時に先手用を 180° 回転して使う
    };

    struct Issue {
        QString code;     ///< 機械可読なコード（missing_piece, file_too_large 等）
        QString piece;    ///< 関連する駒識別子（無ければ空）
        QString file;     ///< 関連するファイル名（無ければ空）
        QString message;  ///< 英文の詳細説明（CLI / ログ向け）
    };

    struct ValidationResult {
        bool valid = false;
        QString canonicalDirectory;
        Metadata metadata;
        /// キー: "Sente_<piece>" / "Gote_<piece>"（15種 × 2 = 30件）
        QHash<QString, ResolvedAsset> assets;
        /// 画像の駒の元画像（キー: 駒識別子、値: 確かめた `source_<piece>.png|jpg` の実ファイルパス）。
        /// 駒の表示には使わず、アプリ内の駒の制作が再編集に使う。読めない元画像は警告にして入れない
        QHash<QString, QString> sourceImages;
        QList<Issue> errors;
        QStringList warnings;
        qint64 totalBytes = 0;
        int fileCount = 0;
        bool autoRotatedGote = false;
        bool gyokuFallsBackToOu = false;
    };

    /// ID 操作（"custom:<pack_id>"）
    static bool isCustomStyleId(const QString& styleId);
    static bool isSafePackId(const QString& packId);
    static QString makeCustomStyleId(const QString& packId);
    static QString extractPackId(const QString& styleId);

    /// ユーザー自作駒フォルダの既定パス（AppPaths::dataDirectory()/pieces）
    static QString defaultRootDirectory();

    /// 指定ディレクトリをカスタム駒パック仕様（v1）として検証する
    static ValidationResult validateDirectory(const QString& directoryPath, bool verifyRendering = true);

    /// カタログ列挙向けの軽量検証（元画像の検証とラスター画像の画素フルデコードを省き、ヘッダ・サイズ・安全性を検証する）
    static ValidationResult validateDirectoryForCatalog(const QString& directoryPath);

    /// UI 表示向けに検証エラーを翻訳済み文字列へ整形する
    static QString formatIssueForUi(const Issue& issue);

    /// 検証結果を CLI / 機械可読な JSON オブジェクトへ変換する
    static QJsonObject validationToJson(const ValidationResult& result);

    /// フォルダを検証し、ユーザー自作駒フォルダへ安全に取り込む（成功時は "custom:<pack_id>" を返す）。
    /// 画像の駒の元画像も写す
    static QString importFromDirectory(const QString& sourceDir, QStringList* uiErrorsOut = nullptr,
                                       QString* displayNameOut = nullptr);

    /// 既存カスタム駒の表示名・作者・ライセンス・説明を更新する（レシピ generator は metadata の値によらず今のまま残す）
    static bool updateMetadata(const QString& styleId, const Metadata& metadata, QString* errorOut = nullptr);

    /// カスタム駒を外部ディレクトリへ書き出す（配るためのものなので、画像の駒の元画像は入れない）
    static bool exportToDirectory(const QString& styleId, const QString& destDir, QString* errorOut = nullptr);

    /// カスタム駒を削除する（選択中だった場合は標準の駒へ切り替える）
    static bool removePack(const QString& styleId, QString* errorOut = nullptr);

    /// 外部制作者向けに標準五角形ガイド入りの制作テンプレートを書き出す
    static bool exportTemplate(const QString& destDir, TemplateFormat format, QString* errorOut = nullptr);
};

#endif // CUSTOMPIECEPACK_H
