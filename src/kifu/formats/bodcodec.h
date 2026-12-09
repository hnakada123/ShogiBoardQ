#ifndef BODCODEC_H
#define BODCODEC_H

/// @file bodcodec.h
/// @brief BOD 形式（局面図）の生成・解析コーデック

#include <QString>
#include <QStringList>
#include <QStringView>
#include <optional>

#include "shogiposition.h"
#include "shogitypes.h"

namespace BodCodec {

/// 局面図を読んだ結果
enum class ReadResult {
    NotFound,    ///< 局面図が無い
    Read,        ///< 読めた
    Unreadable,  ///< 局面図はあるが、読めない駒があるか9段がそろっていない
};

/// Position から BOD 形式のテキストを生成する
QString generate(const Position& position, int moveIndex = 0, const QString& lastMoveStr = QString(),
                 bool handicapNames = false);

/// 手番の行（「先手番」「下手番」「後手番」「上手番」だけの行）が指す手番。手番の行でなければ nullopt
[[nodiscard]] std::optional<Turn> sideToMoveLine(QStringView line);

/// 局面図（BOD・「配置：」）を Position へ復元する
ReadResult readPosition(const QStringList& lines, Position& out);

} // namespace BodCodec

#endif // BODCODEC_H
