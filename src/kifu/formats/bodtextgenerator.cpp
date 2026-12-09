/// @file bodtextgenerator.cpp
/// @brief BOD形式テキスト生成クラスの実装（BodCodec への薄いファサード）

#include "bodtextgenerator.h"

#include "bodcodec.h"

QString BodTextGenerator::generate(const Position& position, int moveIndex, const QString& lastMoveStr,
                                   bool handicapNames)
{
    return BodCodec::generate(position, moveIndex, lastMoveStr, handicapNames);
}
