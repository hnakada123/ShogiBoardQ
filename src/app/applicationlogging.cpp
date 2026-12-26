/// @file applicationlogging.cpp
/// @brief ログハンドラの登録・ファイル出力・終了処理

#include "applicationlogging.h"

#ifdef QT_DEBUG
#include "appidentity.h"
#include "apppaths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QTextStream>

#include <cstring>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#endif

namespace {

#ifdef QT_DEBUG
constexpr qint64 kMaxLogBytes = 16 * 1024 * 1024;

QString defaultDebugLogPath()
{
    const QString overrideBase = qEnvironmentVariable("SHOGIBOARDQ_CACHE_HOME");
    const QString base = overrideBase.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
        : overrideBase;
    if (base.isEmpty()) return {};
    const QString dir = QDir(base).filePath(QString::fromLatin1(AppIdentity::kApplicationName));
    if (!AppPaths::ensurePrivateDirectory(dir)) return {};
    return QDir(dir).filePath(QStringLiteral("debug.log"));
}

struct LogState
{
    QMutex mutex;
    QFile file;
};

LogState& logState()
{
    // ハンドラの復元直前に呼び出されたコールバックも参照するため、
    // ApplicationLogging の破棄後も状態とロックを生存させる。
    static LogState state;
    return state;
}

void messageHandler(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    auto& state = logState();
    const QMutexLocker lock(&state.mutex);
    if (!state.file.isOpen()) return;
    if (state.file.size() >= kMaxLogBytes) return;

    QTextStream out(&state.file);
    const QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz");
    QString level;
    switch (type) {
    case QtDebugMsg:    level = "DEBUG"; break;
    case QtInfoMsg:     level = "INFO"; break;
    case QtWarningMsg:  level = "WARN"; break;
    case QtCriticalMsg: level = "ERROR"; break;
    case QtFatalMsg:    level = "FATAL"; break;
    }

    QString category;
    if (context.category && qstrcmp(context.category, "default") != 0) {
        category = QString(" [%1]").arg(context.category);
    }

    QString location;
    if (context.file) {
        const char* file = context.file;
        if (const char* slash = std::strrchr(file, '/'))
            file = slash + 1;
        else if (const char* bslash = std::strrchr(file, '\\'))
            file = bslash + 1;
        location = QString(" %1:%2").arg(file).arg(context.line);
        if (context.function)
            location += QString(" (%1)").arg(context.function);
    }

    out << timestamp << " [" << level << "]" << category << location << " " << msg << "\n";
    out.flush();
}
#else
// Release ではファイル作成も stderr 出力も行わない。
void messageHandler(QtMsgType, const QMessageLogContext&, const QString&) {}
#endif

/// ログのファイルを開く。ハンドラを登録してよければ true（Release はファイルを使わないのでいつも true）
bool openLogFile(const QString& filePath)
{
#ifdef QT_DEBUG
    auto& state = logState();
    const QMutexLocker lock(&state.mutex);
    // アプリ全体で1つだけ登録する。既存の管理オブジェクトを上書きしない。
    if (state.file.isOpen()) return false;
    const QString resolvedPath = filePath.isEmpty() ? defaultDebugLogPath() : filePath;
    if (resolvedPath.isEmpty()) return false;
    // 開けない場合やシンボリックリンク・特殊ファイルの場合は従来のハンドラを維持する。
#ifdef Q_OS_UNIX
    const QByteArray nativePath = QFile::encodeName(resolvedPath);
    const int fd = ::open(nativePath.constData(), O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(fd);
        return false;
    }
    if (!state.file.open(fd, QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text,
                         QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return false;
    }
#else
    if (QFileInfo(resolvedPath).isSymLink()) return false;
    state.file.setFileName(resolvedPath);
    if (!state.file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) return false;
#endif
#else
    Q_UNUSED(filePath)
#endif
    return true;
}

} // namespace

ApplicationLogging::ApplicationLogging(const QString& filePath)
    : m_installed(openLogFile(filePath))
    , m_previousHandler(m_installed ? qInstallMessageHandler(messageHandler) : nullptr)
{
}

ApplicationLogging::~ApplicationLogging()
{
    if (!m_installed) return;
#ifdef QT_DEBUG
    auto& state = logState();
    // 書き込み完了を待ち、遅れて入ったコールバックには閉じた状態を見せる。
    const QMutexLocker lock(&state.mutex);
#endif
    qInstallMessageHandler(m_previousHandler);
#ifdef QT_DEBUG
    state.file.close();
#endif
}
