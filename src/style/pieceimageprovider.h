#ifndef PIECEIMAGEPROVIDER_H
#define PIECEIMAGEPROVIDER_H

/// @file pieceimageprovider.h
/// @brief 駒の画像（QIcon）の解決とキャッシュ

#include <QHash>
#include <QIcon>
#include <QObject>
#include <QString>
#include <QtGlobal>

#include <array>

#include "shogitypes.h"

/**
 * @brief 駒のセットと駒から、駒の画像を引く（全盤面で共有するキャッシュ）
 *
 * 駒のセットは持たない。今の駒のセットとその変更の知らせは BoardAppearance。
 * SVG のアイコンを GUI の基盤より先に破棄するため、アプリケーションを親にした QObject にする。
 */
class PieceImageProvider : public QObject
{
    Q_OBJECT
public:
    static PieceImageProvider& instance();

    /// 今の駒のセット（BoardAppearance::pieceStyle）の駒の画像
    QIcon icon(Piece piece, bool flipped = false) const;
    /// 駒のセット style の駒の画像（flipped なら先後を入れ替えた向き）
    QIcon iconForStyle(Piece piece, const QString& style, bool flipped = false) const;
    /// 読み込み済みのアイコンキャッシュを破棄する
    void clearCache();

private:
    struct StyleIcons {
        std::array<QIcon, 32> normal{};
        std::array<QIcon, 32> flipped{};
        std::array<bool, 32> normalLoaded{};
        std::array<bool, 32> flippedLoaded{};
    };

    PieceImageProvider();
    mutable quint64 m_catalogGeneration = 0;
    mutable QHash<QString, QIcon> m_icons;
    mutable QHash<QString, StyleIcons> m_styleCache;
    mutable QString m_lastStyle;
    mutable StyleIcons* m_lastStyleIcons = nullptr;
};

#endif // PIECEIMAGEPROVIDER_H
