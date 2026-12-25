#ifndef JOSEKICOURSETYPES_H
#define JOSEKICOURSETYPES_H

/// @file josekicoursetypes.h
/// @brief 定跡学習コースパック（v1）の純粋値型と上限値・翻訳ヘルパ

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

#include "shogitypes.h"
#include "usimove.h"

/// 定跡コースの分類
enum class JosekiCourseCategory {
    Castle,    ///< 基本の囲い
    Ibisha,    ///< 居飛車
    Furibisha, ///< 振り飛車
    Other,     ///< その他
};

/// コース全体の主な視点
enum class JosekiCourseSide {
    Black, ///< 先手
    White, ///< 後手
    Both,  ///< 両方
};

/// コースの出どころ
enum class JosekiCourseSourceKind {
    Bundled, ///< 同梱公式コース
    Custom,  ///< ユーザー追加コースパック
};

/// 盤上矢印の役割
enum class JosekiAnnotationStyle {
    Point,  ///< 狙い・推奨手
    Threat, ///< 相手の脅威・弱点
    Plan,   ///< 将来の構想・経路
};

/// 盤上の矢印注釈（1 本）
struct JosekiArrowAnnotation {
    BoardSquare from;                                          ///< 移動元（駒打ち時は無効）
    BoardSquare to;                                            ///< 移動先（必須）
    Piece dropPiece = Piece::None;                             ///< 駒打ち時の先手生駒（盤上移動は None）
    JosekiAnnotationStyle style = JosekiAnnotationStyle::Point;
};

/// 学習者番の正解手 1 件
struct JosekiAcceptedMove {
    QString move;                             ///< USI 指し手
    bool primary = false;                     ///< 主線（推奨手）か
    bool transposition = false;               ///< 手順前後（コースでは後で指す手を先に指す。残りの手を指せばコースに戻る）
    QString noteKey;                          ///< 解説テキストキー（任意）
    QList<JosekiArrowAnnotation> arrows;      ///< 盤上矢印注釈
    QList<BoardSquare> highlights;            ///< 強調マス
};

/// 相手番の応手 1 件
struct JosekiOpponentReply {
    QString move;                             ///< USI 指し手
    int weight = 100;                         ///< ランダム選択時の重み（1..1000）
    QString tag;                              ///< 分岐タグ（例: "main", "quick_attack"）
    QString noteKey;                          ///< 解説テキストキー（任意）
    QList<JosekiArrowAnnotation> arrows;      ///< 盤上矢印注釈
    QList<BoardSquare> highlights;            ///< 強調マス
};

/// 学習者番のよくある悪手（ワナ）1 件
struct JosekiCommonMistake {
    QString move;                             ///< USI 指し手
    QString reasonKey;                        ///< なぜ悪いかの説明キー（必須）
    QStringList refutationPv;                 ///< 相手からの反撃手順（USI 列・任意）
    QList<JosekiArrowAnnotation> arrows;      ///< 盤上矢印注釈
};

/// 1 局面（手数なし正規化 SFEN）の学習データ
struct JosekiPositionNode {
    bool transposed = false;                  ///< 手順前後の途中だけに現れる局面か（復習・習得の対象にしない）
    QString positionNoteKey;                  ///< 局面到達時の補足キー（任意）
    QList<JosekiAcceptedMove> acceptedMoves;  ///< 学習者番の正解手群
    QList<JosekiOpponentReply> opponentReplies; ///< 相手番の応手群
    QList<JosekiCommonMistake> commonMistakes;  ///< 学習者番のよくある悪手群
};

/// コース内の 1 レッスン定義
struct JosekiLesson {
    QString id;                               ///< レッスン ID（コース内一意）
    QString titleKey;                         ///< タイトル翻訳キー
    QString goalKey;                          ///< 目標翻訳キー
    Turn learnerSide = Turn::Black;           ///< 学習者の手番
    QString startSfen;                        ///< 開始局面（完全 SFEN 4 語）
    QStringList mainLine;                     ///< 解説モードの本筋（USI 列）
    QSet<QString> goalPositionKeys;           ///< 完了とみなす正規化 SFEN キー群
    int maxPlies = 24;                        ///< ドリル手数安全上限
};

/// 検証エラー・警告 1 件
struct JosekiCourseIssue {
    QString code;
    QString message;
};

/// 定跡コース 1 本の読み込み済みデータ
struct JosekiCourse {
    QString id;                               ///< コース ID（course.json の id）
    QString storageId;                        ///< 一意識別子（同梱は id、ユーザーは "custom:" + pack_id）
    JosekiCourseSourceKind sourceKind = JosekiCourseSourceKind::Bundled;
    QString directoryPath;                    ///< パックの正規化ディレクトリパス
    JosekiCourseCategory category = JosekiCourseCategory::Other;
    int difficulty = 1;                       ///< 1=入門, 2=初級, 3=中級
    JosekiCourseSide side = JosekiCourseSide::Black;
    QString titleKey;
    QString summaryKey;
    QString author;
    QString license;
    QStringList tags;
    bool openingDetection = true;             ///< 局面を棋譜の戦型・囲いの判定に使うか（false は学ぶだけのコース）
    QList<JosekiLesson> lessons;
    QHash<QString, JosekiPositionNode> positions;                ///< 正規化 SFEN → 局面ノード
    QHash<QString, QHash<QString, QString>> translations;        ///< 言語コード → (キー → 文)

    /// 優先言語コード（"ja", "en", "zh-CN", "zh-TW"）で翻訳キーを引く。見つからなければフォールバックする
    QString translate(const QString& key, const QString& localeCode = {}) const
    {
        if (key.isEmpty()) return {};
        const auto lookup = [this, &key](const QString& lang) -> QString {
            const auto langIt = translations.constFind(lang);
            if (langIt == translations.constEnd()) return {};
            const auto textIt = langIt->constFind(key);
            return textIt == langIt->constEnd() ? QString() : *textIt;
        };
        if (!localeCode.isEmpty()) {
            const QString exact = lookup(localeCode);
            if (!exact.isEmpty()) return exact;
        }
        if (localeCode != QLatin1String("ja")) {
            const QString en = lookup(QStringLiteral("en"));
            if (!en.isEmpty()) return en;
        }
        const QString ja = lookup(QStringLiteral("ja"));
        if (!ja.isEmpty()) return ja;
        for (auto it = translations.constBegin(); it != translations.constEnd(); ++it) {
            const auto textIt = it->constFind(key);
            if (textIt != it->constEnd() && !textIt->isEmpty()) return *textIt;
        }
        return {};
    }

    const JosekiLesson* findLesson(const QString& lessonId) const
    {
        for (const JosekiLesson& lesson : lessons) {
            if (lesson.id == lessonId) return &lesson;
        }
        return nullptr;
    }
};

namespace JosekiCourseLimits {
inline constexpr int kSchemaVersion = 1;
inline constexpr qint64 kMaxCourseJsonBytes = 1LL * 1024 * 1024;
inline constexpr qint64 kMaxI18nJsonBytes = 512LL * 1024;
inline constexpr qint64 kMaxPackTotalBytes = 4LL * 1024 * 1024;
inline constexpr int kMaxIdLength = 64;
inline constexpr int kMaxMetaFieldLength = 120;
inline constexpr int kMaxTagCount = 16;
inline constexpr int kMaxTagLength = 32;
inline constexpr int kMaxLessons = 64;
inline constexpr int kMaxMainLineLength = 80;
inline constexpr int kMaxLessonPlies = 120;
inline constexpr int kMaxGoalPositions = 32;
inline constexpr int kMaxPositions = 4096;
inline constexpr int kMaxMovesPerNode = 64;
inline constexpr int kMaxMistakesPerNode = 32;
inline constexpr int kMaxRefutationLength = 32;
inline constexpr int kMaxArrowsPerEntry = 8;
inline constexpr int kMaxHighlightsPerEntry = 16;
inline constexpr int kMaxTranslationTextLength = 1000;
} // namespace JosekiCourseLimits

#endif // JOSEKICOURSETYPES_H
