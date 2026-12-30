/// @file kifulibraryfolders.cpp
/// @brief 棋譜ライブラリの対象フォルダと「対象フォルダの下の棋譜か」の規則の実装

#include "kifulibraryfolders.h"

#include "packpathguard.h"

#include <QFileInfo>

#include <algorithm>

KifuLibraryFolders::KifuLibraryFolders(const QStringList& folders)
{
    m_folders.reserve(folders.size());
    for (const QString& folder : folders) {
        if (folder.isEmpty()) continue;
        const QString canonical = QFileInfo(folder).canonicalFilePath();
        const bool onDisk = !canonical.isEmpty();
        m_folders.append({PackPathGuard::withTrailingSlash(onDisk ? canonical : folder), onDisk});
    }
}

bool KifuLibraryFolders::covers(const QString& canonicalPath) const
{
    return std::any_of(m_folders.cbegin(), m_folders.cend(), [&canonicalPath](const Folder& folder) {
        return canonicalPath.startsWith(folder.prefix);
    });
}

bool KifuLibraryFolders::coversOnDisk(const QString& canonicalPath) const
{
    return std::any_of(m_folders.cbegin(), m_folders.cend(), [&canonicalPath](const Folder& folder) {
        return folder.onDisk && canonicalPath.startsWith(folder.prefix);
    });
}

bool KifuLibraryFolders::coversFile(const QString& filePath) const
{
    // 無いファイルの正規化したパスは空で、どのフォルダの下にもならない
    return covers(QFileInfo(filePath).canonicalFilePath());
}
