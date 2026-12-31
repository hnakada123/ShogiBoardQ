#ifndef MATCHVERIFICATIONSERVICE_H
#define MATCHVERIFICATIONSERVICE_H

/// @file matchverificationservice.h
/// @brief P2P対局の証跡ファイルの検証と、その結果の JSON（shogiboardq-cli verify-match。実装仕様 9章）

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <variant>

#include "errorkinds.h"

namespace MatchVerificationService {

// 記録の区分の語（結果の JSON の category）。出力とコマンドの出力スキーマ（CliCommandSpecs）の両方がここから取る
// （スキーマは P2P対局を含まないビルドでも作るので、P2P の型に依存しない）
inline constexpr char kMutuallySigned[] = "mutually_signed";            ///< 両者が同じ結果に署名した
inline constexpr char kDeterminedByRecord[] = "determined_by_record";   ///< 棋譜から結果が決まる
inline constexpr char kUnconfirmed[] = "unconfirmed";                   ///< どちらでもない

inline QStringList categories()
{
    return {QString::fromLatin1(kMutuallySigned), QString::fromLatin1(kDeterminedByRecord),
            QString::fromLatin1(kUnconfirmed)};
}

/**
 * @brief 証跡ファイルを上限つきで読み、検証した結果を JSON にする
 *
 * 他人から受け取ったファイルは信頼しない入力として、上限（8 MiB）を確かめてから決定的CBORの読み取りだけで読む。
 * ネットワークは使わない。ファイルが読めない・証跡の形でないときは Failure を返す（検証に失敗した証跡は
 * 失敗ではなく、結果の JSON の valid が false になる）。
 */
std::variant<QJsonObject, Failure> verifyFile(const QString& path);

} // namespace MatchVerificationService

#endif // MATCHVERIFICATIONSERVICE_H
