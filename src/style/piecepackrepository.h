#ifndef PIECEPACKREPOSITORY_H
#define PIECEPACKREPOSITORY_H

/// @file piecepackrepository.h
/// @brief カスタム駒パックのルート管理と単方向変更通知ハブ（循環依存・シングルトン直接操作を解消）

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QtGlobal>

#include <optional>

/**
 * @brief カスタム駒フォルダの解決とパック変更通知の単一ハブ
 *
 * CustomPiecePack / PieceSetGenerator は下流シングルトン（PieceStyleCatalog / PieceImageProvider /
 * BoardAppearance）を直接操作せず、本クラスの notifyChanged() のみを呼ぶ。
 *
 * 通知順序を 2 段階に分けることで、シングルトン生成順に依らず決定的な同期を保証する:
 *   1) m_generation をインクリメント（PieceStyleCatalog が即座に新世代へ追従）
 *   2) emit packsInvalidated(...)（PieceImageProvider が必ず先にアイコンキャッシュを破棄）
 *   3) emit packsChanged(...)    （BoardAppearance / 外観ダイアログが最新状態で再同期）
 */
class PiecePackRepository : public QObject
{
    Q_OBJECT
public:
    enum class ChangeKind {
        Added,    ///< 新規制作・取り込み
        Updated,  ///< レシピ上書き・メタデータ更新
        Removed,  ///< 削除
        Reloaded, ///< 手動再読み込み・ディレクトリオーバーライド切替
    };
    Q_ENUM(ChangeKind)

    static PiecePackRepository& instance();

    /// 既定のユーザー自作駒フォルダ（AppPaths::dataDirectory()/pieces）
    static QString defaultRootDirectory();

    /// 現在のカスタム駒ルートディレクトリ（override 優先、環境変数・アプリ名変化にも自動追従）
    QString customPiecesDirectory() const;
    void setCustomPiecesDirectoryOverride(const QString& directory);
    void clearCustomPiecesDirectoryOverride();

    /// 変更・環境変化ごとに単調増加する世代番号
    quint64 generation() const;

    /// 変更通知の単一入口
    void notifyChanged(ChangeKind kind, const QString& styleId = QString());
    void reload() { notifyChanged(ChangeKind::Reloaded); }

signals:
    void packsInvalidated(PiecePackRepository::ChangeKind kind, const QString& styleId);
    void packsChanged(PiecePackRepository::ChangeKind kind, const QString& styleId);

private:
    PiecePackRepository() = default;
    void syncEnvironment() const;

    std::optional<QString> m_customOverride;
    mutable bool m_envSynced = false;
    mutable bool m_loadedFromOverride = false;
    mutable QString m_loadedRoot;
    mutable QByteArray m_loadedDataHomeEnv;
    mutable QByteArray m_loadedXdgDataHomeEnv;
    mutable QString m_loadedAppName;
    mutable quint64 m_generation = 1;
};

#endif // PIECEPACKREPOSITORY_H
