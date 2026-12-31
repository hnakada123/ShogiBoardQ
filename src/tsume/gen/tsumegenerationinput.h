#ifndef TSUMEGENERATIONINPUT_H
#define TSUMEGENERATIONINPUT_H

/// @file tsumegenerationinput.h
/// @brief 詰将棋生成の入力ファイル（種・ドナー・除外）の読み込みと検査（GUI の生成ダイアログと CLI で共通）

#include <QString>
#include <QStringList>

#include <optional>

namespace TsumeGenerationInput {

/// 入力ファイルの役割
enum class File {
    Seed,      ///< 種（逆算生成の種局面、手順接合の種問題集）
    Donor,     ///< 手順接合の素材を取り出す問題集
    Exclude,   ///< 除外する既出の問題
};

/// ファイルの場所（空なら使わない）
struct Paths {
    QString seed;
    QString donor;
    QString exclude;
};

/// 読んだ行
struct Lines {
    QStringList seeds;
    QStringList donors;
    QStringList excludes;
};

/// 種のファイルに要るもの
enum class SeedRule {
    Positions,       ///< 局面だけの行でもよい（逆算生成）
    WithSolutions,   ///< 手順付きの行（"SFEN moves ..."）が要る（手順接合）
};

/// 生成を始められない理由（文は、画面は訳文、CLI は英語でそれぞれ作る）
struct Problem {
    enum class Kind {
        Unreadable,    ///< 読めない（detail = 理由）
        NoSolutions,   ///< 手順付きの行が1つもない
    };
    File file = File::Seed;
    Kind kind = Kind::Unreadable;
    QString detail;
};

/// paths のファイルをすべて読んで lines に入れる。使えないファイルがあれば、その理由を返す（lines は変えない）。
/// ドナーは手順付きの行からしか素材を取り出せないので、いつも手順付きの行を求める
std::optional<Problem> read(const Paths& paths, SeedRule seedRule, Lines& lines);

} // namespace TsumeGenerationInput

#endif // TSUMEGENERATIONINPUT_H
