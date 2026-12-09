/// @file josekibookregistry.cpp
/// @brief 定跡フォーマットレジストリと JosekiBookFile 統一ディスパッチの実装

#include "josekibookregistry.h"

#include "aperybookcodec.h"
#include "josekibookio.h"
#include "shogiguibookcodec.h"
#include "yaneuraoubinbookcodec.h"
#include "yaneuraoubookcodec.h"

#include <QCoreApplication>

namespace {

QString trBook(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

class YaneuraouDbCodecAdapter final : public JosekiBookCodec
{
public:
    QString id() const override { return QStringLiteral("db"); }
    QString suffix() const override { return QStringLiteral(".db"); }
    QString saveLossDialogTitle() const override { return {}; }
    JosekiCapabilities capabilities() const override { return JosekiCapability::All; }
    bool canLoadInMemory() const override { return true; }
    bool canOpenOnTheFly() const override { return true; }
    bool canSave() const override { return true; }

    JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel) const override
    {
        return YaneuraouBookCodec::load(filePath, cancel);
    }

    JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                  bool *outNotSorted) const override
    {
        return YaneuraouBookCodec::openOnTheFly(filePath, cancel, outNotSorted);
    }

    JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel) const override
    {
        return YaneuraouBookCodec::save(filePath, book, cancel);
    }
};

class YaneuraouYbbCodecAdapter final : public JosekiBookCodec
{
public:
    QString id() const override { return QStringLiteral("ybb"); }
    QString suffix() const override { return QStringLiteral(".ybb"); }
    QString saveLossDialogTitle() const override
    {
        return QCoreApplication::translate("JosekiFileController", "バイナリ定跡形式で保存");
    }
    JosekiCapabilities capabilities() const override
    {
        return JosekiCapability::Value | JosekiCapability::Depth;
    }
    bool canLoadInMemory() const override { return true; }
    bool canOpenOnTheFly() const override { return true; }
    bool canSave() const override { return true; }

    bool matchesContent(const QString &filePath) const override
    {
        return YaneuraouBinBookCodec::hasYbbMagic(filePath);
    }

    JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel) const override
    {
        return YaneuraouBinBookCodec::load(filePath, cancel);
    }

    JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                  bool *outNotSorted) const override
    {
        if (outNotSorted) *outNotSorted = false;
        return YaneuraouBinBookCodec::openOnTheFly(filePath, cancel);
    }

    JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel) const override
    {
        return YaneuraouBinBookCodec::save(filePath, book, cancel);
    }
};

class ShogiGuiSbkCodecAdapter final : public JosekiBookCodec
{
public:
    QString id() const override { return QStringLiteral("sbk"); }
    QString suffix() const override { return QStringLiteral(".sbk"); }
    QString saveLossDialogTitle() const override
    {
        return QCoreApplication::translate("JosekiFileController", "ShogiGUI定跡形式で保存");
    }
    JosekiCapabilities capabilities() const override { return JosekiCapability::Frequency; }
    bool canLoadInMemory() const override { return true; }
    bool canOpenOnTheFly() const override { return false; }
    bool canSave() const override { return true; }

    JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel) const override
    {
        return ShogiGuiBookCodec::load(filePath, cancel);
    }

    JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                  bool *outNotSorted) const override
    {
        if (outNotSorted) *outNotSorted = false;
        return ShogiGuiBookCodec::load(filePath, cancel);
    }

    JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel) const override
    {
        return ShogiGuiBookCodec::save(filePath, book, cancel);
    }
};

class AperyBinCodecAdapter final : public JosekiBookCodec
{
public:
    QString id() const override { return QStringLiteral("bin"); }
    QString suffix() const override { return QStringLiteral(".bin"); }
    QString saveLossDialogTitle() const override { return {}; }
    JosekiCapabilities capabilities() const override
    {
        return JosekiCapability::Value | JosekiCapability::Frequency;
    }
    bool canLoadInMemory() const override { return false; }
    bool canOpenOnTheFly() const override { return true; }
    bool canSave() const override { return false; }

    JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel) const override
    {
        Q_UNUSED(cancel);
        JosekiLoadResult result;
        result.errorMessage = trBook(QT_TRANSLATE_NOOP("JosekiBook",
            "Apery定跡ファイル（.bin）は読み取り専用形式のため、他の定跡へ足すことはできません。\nファイル: %1"))
                                  .arg(filePath);
        return result;
    }

    JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel,
                                  bool *outNotSorted) const override
    {
        if (outNotSorted) *outNotSorted = false;
        return AperyBookCodec::openOnTheFly(filePath, cancel);
    }

    JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel) const override
    {
        Q_UNUSED(book);
        Q_UNUSED(cancel);
        JosekiSaveResult result;
        result.errorMessage = trBook(QT_TRANSLATE_NOOP("JosekiBook",
            "Apery定跡ファイル（.bin）形式での保存には対応していません（読み取り専用）。\nファイル: %1"))
                                  .arg(filePath);
        return result;
    }
};

} // namespace

// ============================================================
// JosekiBookFormatRegistry
// ============================================================

JosekiBookFormatRegistry::JosekiBookFormatRegistry()
{
    static const AperyBinCodecAdapter kBinCodec;
    static const YaneuraouYbbCodecAdapter kYbbCodec;
    static const ShogiGuiSbkCodecAdapter kSbkCodec;
    static const YaneuraouDbCodecAdapter kDbCodec;
    m_codecs = {&kBinCodec, &kYbbCodec, &kSbkCodec, &kDbCodec};
    m_defaultCodec = &kDbCodec;
}

const JosekiBookFormatRegistry &JosekiBookFormatRegistry::instance()
{
    static const JosekiBookFormatRegistry registry;
    return registry;
}

const JosekiBookCodec *JosekiBookFormatRegistry::findBySuffix(const QString &filePath) const
{
    for (const JosekiBookCodec *codec : m_codecs) {
        if (codec->matchesPath(filePath)) return codec;
    }
    return nullptr;
}

const JosekiBookCodec &JosekiBookFormatRegistry::codecForLoad(const QString &filePath) const
{
    // 1. 明確な非既定形式（.bin / .ybb / .sbk）の拡張子マッチを優先
    for (const JosekiBookCodec *codec : m_codecs) {
        if (codec != m_defaultCodec && codec->matchesPath(filePath)) return *codec;
    }
    // 2. 拡張子が .db 等でもマジックバイトで判別できる形式（.ybb）を自動検出
    for (const JosekiBookCodec *codec : m_codecs) {
        if (codec->matchesContent(filePath)) return *codec;
    }
    return *m_defaultCodec;
}

const JosekiBookCodec &JosekiBookFormatRegistry::codecForSave(const QString &filePath) const
{
    if (const JosekiBookCodec *matched = findBySuffix(filePath)) return *matched;
    return *m_defaultCodec;
}

// ============================================================
// JosekiBookFile 統一ディスパッチ
// ============================================================

namespace JosekiBookFile {

JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel)
{
    const JosekiBookCodec &codec = JosekiBookFormatRegistry::instance().codecForLoad(filePath);
    if (codec.alwaysOnTheFly()) {
        return codec.openOnTheFly(filePath, cancel);
    }

    const std::optional<qint64> fileSize = JosekiRegularFile::regularFileSize(filePath);
    const bool overThreshold = fileSize.has_value() && *fileSize > onTheFlyThresholdBytes();
    if (overThreshold && codec.canOpenOnTheFly()) {
        bool notSorted = false;
        JosekiLoadResult onTheFly = codec.openOnTheFly(filePath, cancel, &notSorted);
        if (onTheFly.success || onTheFly.canceled) return onTheFly;
        // 512MB 以下かつ非ソートの .db は全件メモリ読み込み（編集可能）へフォールバックする
        if (notSorted && codec.canLoadInMemory() && *fileSize <= JosekiBookLimits::kMaxBookBytes) {
            return codec.loadInMemory(filePath, cancel);
        }
        return onTheFly;
    }
    return codec.loadInMemory(filePath, cancel);
}

JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel)
{
    return JosekiBookFormatRegistry::instance().codecForLoad(filePath).loadInMemory(filePath, cancel);
}

JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    return JosekiBookFormatRegistry::instance().codecForSave(filePath).save(filePath, book, cancel);
}

} // namespace JosekiBookFile
