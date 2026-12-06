#ifndef TSUMECOLLECTIONWRITER_H
#define TSUMECOLLECTIONWRITER_H

/// @file tsumecollectionwriter.h
/// @brief 詰将棋局面の一覧（局面集ファイル）の書き出しと追記

#include <QFile>
#include <QString>
#include <QStringList>

/// 詰将棋局面生成の結果を、局面集ファイル（1行1局面）として書き出す。
/// 先頭の '#' 行はコメント（TsumeCollection::parse と局面集ビューアは読み飛ばす）。
namespace TsumeCollectionWriter {

/// 1局面の行。includePv なら USI の position 構文に合わせて " moves " に続けて手順を付加する
QString line(const QString& sfen, const QStringList& pv, bool includePv);

/// header（'#' 始まりのコメント行）と lines を1行ずつ書き、すべて書けたときだけファイルを置き換える。
/// 空の行は書かない。項目の中の CR・LF は空白にして、1項目を必ず1行にする。失敗したら false を返し、errorMessage に理由（QSaveFile のエラー文）を入れる
bool save(const QString& filePath, const QStringList& header, const QStringList& lines,
          QString* errorMessage = nullptr);

/**
 * @brief 局面集ファイルへ 1 局面ずつ安全に追記するアペンダ（CLI の grow-tsume 等で共用）
 *
 * ファイルハンドルを開いたまま保持し、既存ファイルが空（または新規）のときのみ初回ヘッダを書き出す。
 * 書き込みエラー時は false とエラー理由を返し、静かな握り潰しを防ぐ。
 */
class Appender
{
public:
    Appender() = default;
    ~Appender();
    Appender(const Appender&) = delete;
    Appender& operator=(const Appender&) = delete;

    /// 追記先を開き、空ファイルなら headerLines を書く。失敗したら false
    bool open(const QString& filePath, const QStringList& headerLines = {}, QString* errorMessage = nullptr);
    /// 1 局面を line() 形式で追記してフラッシュする。失敗したら false
    bool append(const QString& sfen, const QStringList& pv, bool includePv = true, QString* errorMessage = nullptr);
    void close();
    bool isOpen() const { return m_file.isOpen(); }

private:
    QFile m_file;
    bool m_headerWritten = false;
    QStringList m_pendingHeader;
};

} // namespace TsumeCollectionWriter

#endif // TSUMECOLLECTIONWRITER_H
