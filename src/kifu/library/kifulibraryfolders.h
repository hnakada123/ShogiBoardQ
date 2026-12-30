#ifndef KIFULIBRARYFOLDERS_H
#define KIFULIBRARYFOLDERS_H

/// @file kifulibraryfolders.h
/// @brief 棋譜ライブラリの対象フォルダと「対象フォルダの下の棋譜か」の規則

#include <QList>
#include <QString>
#include <QStringList>

/**
 * @brief 登録された対象フォルダの組（「対象フォルダの下の棋譜か」はここだけで決める）
 *
 * フォルダは作った時点のディスクの状態で正規化する。ディスクに無いフォルダ（消した・外したドライブ）は、
 * 登録したときの正規化済みのパスのまま比べる。
 */
class KifuLibraryFolders
{
public:
    explicit KifuLibraryFolders(const QStringList& folders);

    /// 索引の棋譜 canonicalPath（正規化済みのパス）が、対象フォルダのどれかの下にあるか
    bool covers(const QString& canonicalPath) const;
    /// covers のうち、今ディスクにある対象フォルダだけで見る（スキャンで中身を確かめられたか）
    bool coversOnDisk(const QString& canonicalPath) const;
    /// ディスクにある棋譜ファイル filePath（正規化していないパスでよい）が、対象フォルダのどれかの下にあるか
    bool coversFile(const QString& filePath) const;

private:
    struct Folder {
        QString prefix; ///< 末尾が「/」のパス
        bool onDisk = false;
    };
    QList<Folder> m_folders;
};

#endif // KIFULIBRARYFOLDERS_H
