#ifndef JOSEKICOURSEPARSER_H
#define JOSEKICOURSEPARSER_H

/// @file josekicourseparser.h
/// @brief 定跡コースパック（course.json + i18n/*.json）のパーサーと構造・合法手・翻訳検証器

#include <QList>
#include <QString>

#include "josekicoursetypes.h"

namespace JosekiCourseParser {

/// パース・検証オプション
struct ParseOptions {
    bool requireAllFourLanguages = false; ///< true のとき ja / en / zh-CN / zh-TW の4言語完全一致を要求
    QString canonicalBaseDir;             ///< 空でなければパックディレクトリがこの配下であることを検証
    JosekiCourseSourceKind sourceKind = JosekiCourseSourceKind::Bundled;
    QString expectedFolderId;             ///< 空でなければ course.json の id との一致を要求
};

/// パース・検証結果
struct ParseResult {
    JosekiCourse course;
    QList<JosekiCourseIssue> issues;

    bool ok() const { return issues.isEmpty(); }
};

/// パックディレクトリを安全に読み込み、スキーマ・合法手・合流・到達性・翻訳を検証する
ParseResult parseDirectory(const QString& packDirPath, const ParseOptions& options = {});

/// コース ID / レッスン ID として妥当か（[a-z0-9_-]{1,64}）
bool isValidCourseIdentifier(const QString& id);

/// 同梱公式コースが要求する 4 言語コード一覧
QStringList requiredLanguages();

} // namespace JosekiCourseParser

#endif // JOSEKICOURSEPARSER_H
