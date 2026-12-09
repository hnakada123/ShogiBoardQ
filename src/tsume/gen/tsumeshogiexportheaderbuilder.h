#ifndef TSUMESHOGIEXPORTHEADERBUILDER_H
#define TSUMESHOGIEXPORTHEADERBUILDER_H

/// @file tsumeshogiexportheaderbuilder.h
/// @brief 詰将棋局面生成のファイル保存に付けるコメントヘッダの生成

#include "tsumegenerationrequest.h"
#include "tsumeretrogradesettings.h"
#include "tsumeshogigenerator.h"
#include "tsumesplicerunner.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QString>
#include <QStringList>

/**
 * @brief 詰将棋局面生成の保存ファイル先頭に挿入するコメントヘッダを組み立てる
 *
 * ShogiBoardQ のバージョン、生成日時、生成設定を '#' 始まりの行にする。
 * コメント行は TsumeCollection::parse と SfenCollectionDialog の読み込みで読み飛ばされる。
 */
class TsumeshogiExportHeaderBuilder
{
    Q_DECLARE_TR_FUNCTIONS(TsumeshogiExportHeaderBuilder)

public:
    /**
     * @brief ヘッダ行（各行 "# " 始まり、改行なし）を返す
     * @param appVersion ShogiBoardQ のバージョン文字列（APP_VERSION）
     * @param generatedAt 生成を開始した日時
     * @param settings 生成に使った設定
     */
    static QStringList build(const QString& appVersion,
                             const QDateTime& generatedAt,
                             const TsumeshogiGenerator::Settings& settings);

    /**
     * @brief 逆算・編集による長手数詰将棋生成向けのコメントヘッダ行を返す
     */
    static QStringList build(const QString& appVersion,
                             const QDateTime& generatedAt,
                             const TsumeRetrogradeSettings& settings);

    /**
     * @brief 手順接合（エクソン接合）による長手数詰将棋生成向けのコメントヘッダ行を返す
     */
    static QStringList build(const QString& appVersion,
                             const QDateTime& generatedAt,
                             const TsumeSpliceRunner::Config& config);

    /**
     * @brief 統一リクエスト（ランダム・逆算・手順接合）からコメントヘッダ行を返す
     */
    static QStringList build(const QString& appVersion,
                             const QDateTime& generatedAt,
                             const TsumeGenerationRequest& request);
};

#endif // TSUMESHOGIEXPORTHEADERBUILDER_H
