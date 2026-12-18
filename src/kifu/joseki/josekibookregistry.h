#ifndef JOSEKIBOOKREGISTRY_H
#define JOSEKIBOOKREGISTRY_H

/// @file josekibookregistry.h
/// @brief 定跡フォーマットの抽象コーデックインターフェースと形式レジストリ

#include "josekibookresults.h"
#include "josekitypes.h"
#include "threadtypes.h"

#include <QList>
#include <QString>

/**
 * @brief 1 つの定跡ファイル形式（.db / .ybb / .sbk / .bin）を表すコーデック抽象基底
 */
class JosekiBookCodec
{
public:
    virtual ~JosekiBookCodec() = default;

    /// 形式識別子（"db", "ybb", "sbk", "bin"）
    virtual QString id() const = 0;
    /// 拡張子（".db", ".ybb", ".sbk", ".bin"）
    virtual QString suffix() const = 0;
    /// ファイルダイアログ用の個別フィルタ表記（例: "やねうら王定跡ファイル (*.db)"）
    virtual QString fileDialogFilter() const = 0;
    /// ファイルダイアログ用のグロブ（例: "*.db"）
    QString globPattern() const { return QLatin1Char('*') + suffix(); }
    /// 保存時の欠落確認ダイアログ題名（全機能保持または保存非対応なら空）
    virtual QString saveLossDialogTitle() const = 0;
    /// この形式が保存・表現できる情報項目の集合
    virtual JosekiCapabilities capabilities() const = 0;

    /// メモリ全量読込に対応するか
    virtual bool canLoadInMemory() const = 0;
    /// オンザフライ読取専用に対応するか
    virtual bool canOpenOnTheFly() const = 0;
    /// 常にオンザフライ読取専用で開く形式か（Apery .bin 等）
    virtual bool alwaysOnTheFly() const { return !canLoadInMemory() && canOpenOnTheFly(); }
    /// 保存に対応するか
    virtual bool canSave() const = 0;

    /// ファイルパス拡張子がこの形式と一致するか
    bool matchesPath(const QString &filePath) const
    {
        return filePath.endsWith(suffix(), Qt::CaseInsensitive);
    }
    /// マジックバイト等で内容からこの形式と判別できるか
    virtual bool matchesContent(const QString &filePath) const
    {
        Q_UNUSED(filePath);
        return false;
    }

    virtual JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel) const = 0;
    virtual JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                          bool *outNotSorted = nullptr) const = 0;
    virtual JosekiSaveResult save(const QString &filePath, const JosekiBook &book,
                                  const CancelFlag &cancel) const = 0;
};

/**
 * @brief 全定跡フォーマットを登録・検索する不変レジストリ
 */
class JosekiBookFormatRegistry
{
public:
    static const JosekiBookFormatRegistry &instance();

    /// 登録されている全コーデック一覧（ファイルダイアログの表示順）
    const QList<const JosekiBookCodec *> &codecs() const { return m_codecs; }
    /// 既定コーデック（.db）
    const JosekiBookCodec &defaultCodec() const { return *m_defaultCodec; }
    /// 読み込み対象ファイルに適したコーデックを返す（拡張子→マジックバイトの順で判別し、既定は .db）
    const JosekiBookCodec &codecForLoad(const QString &filePath) const;
    /// 保存対象ファイルパスに適したコーデックを返す（拡張子で判別し、既定は .db）
    const JosekiBookCodec &codecForSave(const QString &filePath) const;
    /// 拡張子が完全一致するコーデック（一致しなければ nullptr）
    const JosekiBookCodec *findBySuffix(const QString &filePath) const;

private:
    JosekiBookFormatRegistry();

    QList<const JosekiBookCodec *> m_codecs;
    const JosekiBookCodec *m_defaultCodec = nullptr;
};

#endif // JOSEKIBOOKREGISTRY_H
