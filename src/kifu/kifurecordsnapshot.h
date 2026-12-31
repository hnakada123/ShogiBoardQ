#ifndef KIFURECORDSNAPSHOT_H
#define KIFURECORDSNAPSHOT_H

/// @file kifurecordsnapshot.h
/// @brief 書き出す棋譜の写し

#include <QStringList>
#include <memory>

#include "kifuexport.h"
#include "kifuexportmetadata.h"
#include "kifuformat.h"

class KifuBranchTree;
class KifuDocument;

/**
 * @brief 作った時点の棋譜（分岐ツリーと対局情報）の写し
 *
 * 保存先や形式を利用者に聞いている間もイベントループは回り、通信対局の次の局などで文書が別の棋譜に替わる。
 * 聞く前に写しを取り、失うものの確認にも書き出しにも同じ写しを使う。
 */
class KifuRecordSnapshot
{
public:
    explicit KifuRecordSnapshot(const KifuDocument& document);
    ~KifuRecordSnapshot();
    KifuRecordSnapshot(const KifuRecordSnapshot&) = delete;
    KifuRecordSnapshot& operator=(const KifuRecordSnapshot&) = delete;

    /// format の行（KifuExport::lines）
    QStringList lines(KifuFormat format, KifuEncoding encoding) const;
    /// format で書くと失うもの（KifuExport::lossIn）
    KifuExport::Loss lossIn(KifuFormat format) const;

private:
    std::unique_ptr<const KifuBranchTree> m_tree;
    KifuExportMetadata m_metadata;
};

#endif // KIFURECORDSNAPSHOT_H
