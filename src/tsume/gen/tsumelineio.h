#ifndef TSUMELINEIO_H
#define TSUMELINEIO_H

/// @file tsumelineio.h
/// @brief 詰将棋生成の入力ファイル（SFEN / SFEN moves PV）読み込みと行分割ヘルパ

#include <QString>
#include <QStringList>
#include <QStringView>

#include <optional>

namespace TsumeLineIo {

struct ParsedLine {
    QString sfen;
    QStringList pv;
    bool hasMoves = false;
};

/// 1行を "SFEN" または "SFEN moves PV..." に分割する（空行・# コメント行は nullopt）
std::optional<ParsedLine> parseSfenMovesLine(QStringView rawLine);

/// 種局面・エクソンドナー・除外ファイルを読む（空行・# コメント行を除き、行数・手数上限を検証する）
std::optional<QStringList> readInputLines(const QString& path, QString* errorString = nullptr);

} // namespace TsumeLineIo

#endif // TSUMELINEIO_H
