#ifndef NOTATIONSTYLE_H
#define NOTATIONSTYLE_H

/// @file notationstyle.h
/// @brief 表示言語と棋譜の表記の設定（起動時に1度決め、KifuPresentation が読む）

#include <QString>

/**
 * @brief 画面に出す指し手の表記（日本語・中国語（簡体字・繁体字）・英語）と移動元の付け方の設定
 *
 * 表示用の設定なので、棋譜のファイル・プロトコルには使わない。起動時に ApplicationTranslations が
 * configure() で決め、表記を作る側（kifu の KifuPresentation）が options() を読む。
 */
namespace NotationStyle {

/// 指し手の表記。中国語の表記は日本語表記と同じ形で、駒名を中国語の字形にする（簡体字は ▲７六步(77)・△同飞(82)、
/// 繁体字は ▲７六步(77)・△同飛(82)）
enum class Notation { Japanese, SimplifiedChinese, TraditionalChinese, Western };

struct Options {
    Notation notation = Notation::Japanese;
    bool alwaysOrigin = false; ///< 英語表記で、紛れがなくても移動元を書く
};

/// 言語の設定（"system" ならシステムの言語）を、翻訳ファイルの言語（ja_JP・zh_CN・zh_TW・en）にする
QString resolveLanguage(const QString& setting, const QString& systemLocale);
/// 表記の設定（notation: "japanese"・"western"・それ以外は言語で決める: 英語は英語表記、簡体字中国語は
/// 中国語（簡体字）表記、繁体字中国語は中国語（繁体字）表記、日本語は日本語表記）
void configure(const QString& language, const QString& notation, bool alwaysOrigin);
Options options();
/// configure() の回数（表示用の文字列を覚えた側が作り直すかの判定に使う）
int revision();
/// 盤の段（1〜9）の表示用ラベル（日本語・中国語は一〜九、英語は a〜i）
QString rankLabel(int rank);

} // namespace NotationStyle

#endif // NOTATIONSTYLE_H
