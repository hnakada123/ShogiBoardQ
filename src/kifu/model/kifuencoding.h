#ifndef KIFUENCODING_H
#define KIFUENCODING_H

/// @file kifuencoding.h
/// @brief 棋譜ファイルの文字コード区分（KIF・KI2・CSA は先頭行に宣言を書く）

enum class KifuEncoding {
    Utf8,      ///< UTF-8
    ShiftJis,  ///< Shift_JIS（.kif・.ki2）
};

#endif // KIFUENCODING_H
