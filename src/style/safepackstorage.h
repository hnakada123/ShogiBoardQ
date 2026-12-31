#ifndef SAFEPACKSTORAGE_H
#define SAFEPACKSTORAGE_H

/// @file safepackstorage.h
/// @brief カスタム駒パック向けの安全 I/O・シンボリックリンク/境界検証・ID 正規化・manifest.json 読み書き

#include <QByteArray>
#include <QDir>
#include <QImage>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QtGlobal>
#include <optional>

namespace SafePackStorage {

inline constexpr int kSchemaVersion = 1;
inline constexpr qint64 kMaxManifestBytes = 64LL * 1024;
inline constexpr int kMaxPackIdLength = 64;
inline constexpr int kMaxMetadataFieldLength = 120;
inline constexpr int kMaxDescriptionLength = 500;

/// manifest.json のメタデータ（CustomPiecePack::Metadata と同一レイアウト）
struct Manifest {
    QString name;
    QString author;
    QString license;
    QString description;
    std::optional<QJsonObject> generator;   ///< 再編集用のレシピ（「オリジナル駒を制作」で作った駒セットだけが持つ）
};

struct ManifestIssue {
    QString code;
    QString message;
};

// --- パス正規化・シンボリックリンク/境界チェック ---

QString withTrailingSlash(const QString& dirPath);
QString stripTrailingSlashes(const QString& path);

bool isSafeRelativeName(const QString& name);
bool isSafePackId(const QString& packId);

bool isRegularDirNoSymlink(const QString& path);
bool isRegularFileNoSymlink(const QString& path);

bool isRegularDirWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut);

/// canonicalBase 配下の通常ファイル（非シンボリックリンク）かを検証する。
/// maxBytes >= 0 のときは 0 < size <= maxBytes も検証する。
bool isRegularFileWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut,
                         qint64* sizeOut = nullptr, qint64 maxBytes = -1);

/// 書き込み先ディレクトリを安全に準備する（空/NUL・symlink 拒否、未作成なら mkpath、正規化パスを返す）
bool prepareWritableDirectory(const QString& dirPath, QString& canonicalOut, QString* errorOut = nullptr);

/// カスタム駒ルートディレクトリを安全に準備する（空/NUL・symlink 拒否、未作成なら mkpath、正規化パスを返す）
bool prepareCustomRoot(const QString& rootPath, QString& canonicalOut, QString* errorOut = nullptr);

/// customRoot/<packId> を安全に解決する（customRoot は呼び出し元から受け取り Catalog へ依存しない）
QString resolvePackDirectory(const QString& customRoot, const QString& packId, QString* errorOut = nullptr);

/// サブディレクトリを含まないフラットなパックディレクトリを安全に削除する
bool removeFlatDirectory(const QString& packDirPath, QString* errorOut = nullptr);

// --- 原子的書き込み・ID サニタイズ・連番確保 ---

bool writeBytesAtomically(const QString& targetPath, const QByteArray& bytes, QString* errorOut = nullptr);

/// canonicalRoot 直下のステージングディレクトリを targetPackId へ原子的に配置（または既存パックと置換）する。
/// overwrite=false: 新規作成（失敗時はステージング削除）。
/// overwrite=true: 既存パックを .backup_<id>_<unique> へ退避してから置換し、失敗時はロールバックする。
bool commitStagedPack(const QString& canonicalRoot, const QString& stagingDirPath,
                      const QString& targetPackId, bool overwrite, QString* errorOut = nullptr);

QString sanitizePackId(const QString& rawName, const QString& fallback = QStringLiteral("custom_pack"));
QString allocateUniquePackId(const QDir& rootDir, const QString& baseId, QString* errorOut = nullptr);

// --- manifest.json 読み書き・画像可視画素判定 ---

/// メタデータ各フィールド（name / author / license / description）の文字数上限を検査する
bool validateMetadata(const Manifest& manifest, QString* errorOut = nullptr);

bool parseManifestFile(const QString& manifestPath, Manifest& out, QList<ManifestIssue>& errorsOut);
QByteArray serializeManifest(const Manifest& metadata);
bool hasVisiblePixels(const QImage& image);

} // namespace SafePackStorage

#endif // SAFEPACKSTORAGE_H
