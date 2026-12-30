#ifndef APPPATHS_H
#define APPPATHS_H

/// @file apppaths.h
/// @brief 設定・データ・キャッシュの置き場所（環境変数で別の場所へ切り替えられる）
///
/// 既定は Qt の標準の場所（QStandardPaths）。次の環境変数を指定すると、その下の
/// アプリ名のフォルダを使う（XDG の *_HOME と同じ意味。どの OS でも効く）。
///   SHOGIBOARDQ_CONFIG_HOME … 設定（ShogiBoardQ.ini・自動化のエンドポイント情報）
///   SHOGIBOARDQ_DATA_HOME   … データ（詰将棋の進捗など）と、棋譜を自動保存する既定の場所
///   SHOGIBOARDQ_CACHE_HOME  … キャッシュ（駒音・詰将棋のキャッシュ）
/// macOS・Windows の Qt は XDG_CONFIG_HOME などを見ないため、テストや撮影で普段の設定を
/// 書き換えないよう、これらで隔離する。

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>

#include "appidentity.h"
#include "privatefileio.h"

namespace AppPaths {

namespace detail {
inline QString location(const char* variable, QStandardPaths::StandardLocation standard)
{
    const QString base = qEnvironmentVariable(variable);
    if (base.isEmpty()) {
        return QStandardPaths::writableLocation(standard);
    }
    const QString name = QCoreApplication::applicationName().isEmpty()
        ? QString::fromLatin1(AppIdentity::kApplicationName) : QCoreApplication::applicationName();
    return QDir(base).filePath(name);
}
} // namespace detail

/// 設定ファイルのフォルダ
inline QString configDirectory()
{
    return detail::location("SHOGIBOARDQ_CONFIG_HOME", QStandardPaths::AppConfigLocation);
}

/// データのフォルダ
inline QString dataDirectory()
{
    return detail::location("SHOGIBOARDQ_DATA_HOME", QStandardPaths::AppDataLocation);
}

/// 利用者の文書を置くフォルダ（棋譜の自動保存先の既定）。データの場所を切り替えたときは、その下にする
inline QString documentsDirectory()
{
    const QString isolated = qEnvironmentVariable("SHOGIBOARDQ_DATA_HOME");
    if (!isolated.isEmpty()) return QDir(isolated).filePath(QStringLiteral("Documents"));
    // リンクなら実体の場所にする（PrivateFileIO::ensureSafeDirectory は、リンクの中にフォルダを作らない）
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString canonical = QFileInfo(documents).canonicalFilePath();
    return canonical.isEmpty() ? documents : canonical;
}

/// キャッシュのフォルダ
inline QString cacheDirectory()
{
    return detail::location("SHOGIBOARDQ_CACHE_HOME", QStandardPaths::CacheLocation);
}

/// データ・キャッシュのフォルダを作り、所有者だけが使える権限にする（詰将棋の挑戦の履歴などを、
/// ほかの利用者に読ませない）。シンボリックリンクや他者所有ディレクトリは拒否する
inline bool ensurePrivateDirectory(const QString& path)
{
    return PrivateFileIO::ensureOwnerOnlyDirectory(path);
}

/// データベースなどの通常ファイル（無ければ何もしない）を、シンボリックリンク非追従で所有者専用（0600）にする
inline void restrictToOwner(const QString& filePath)
{
    (void)PrivateFileIO::restrictFileToOwner(filePath);
}

} // namespace AppPaths

#endif // APPPATHS_H
