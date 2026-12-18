/// @file peerconfinement_posix.cpp
/// @brief 通信プロセスの起動のしかたの実装（Linux・macOS・その他非 Windows）

#include "peerconfinement.h"
#include "peeripcschema_generated.h"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>

PeerConfinement::~PeerConfinement() = default;

#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)

namespace {

/// Linux と macOS では通信プロセスが自分で制限を掛けるので、持ち続けるものはない
class SelfConfinement final : public PeerConfinement
{
};

} // namespace

bool PeerConfinement::isSupported()
{
    return true;
}

QStringList PeerConfinement::requiredMechanisms(Reach reach)
{
    QStringList names;
#if defined(Q_OS_LINUX)
    Q_UNUSED(reach)
    for (const char* name : P2p::Schema::Sandbox::kLinuxMechanisms) {
        names << QString::fromLatin1(name);
    }
#else
    for (const char* name : P2p::Schema::Sandbox::kMacosMechanisms) {
        names << QString::fromLatin1(name);
    }
    // loopback への発信を止める規則も掛かっていること
    if (reach == Reach::Internet) {
        names << QString::fromLatin1(P2p::Schema::Sandbox::kMacosInternetExtra);
    }
#endif
    return names;
}

std::unique_ptr<PeerConfinement> PeerConfinement::apply(QProcess* process, const QString&, Reach reach, QString*,
                                                        bool relayOnly)
{
#if defined(Q_OS_MACOS)
    Q_UNUSED(relayOnly)
    // ローカルのネットワークを使わないときは、loopback への発信をサンドボックスでも止めさせる（protocol/ipc.md 6.3節）
    if (reach == Reach::Internet) process->setArguments(process->arguments() << QStringLiteral("--no-loopback"));
#elif defined(Q_OS_LINUX)
    Q_UNUSED(reach)
    // 直接接続を使わない（relayOnly）ときはローカル待受・NIC列挙を行わないため AF_NETLINK も遮断する（I1）
    if (relayOnly) process->setArguments(process->arguments() << QStringLiteral("--no-netlink"));
#else
    Q_UNUSED(reach)
    Q_UNUSED(relayOnly)
#endif
    // 起動した側のプロセス ID を渡す。通信プロセスは、最初に読んだ親がこれと違えば（起動の直後に親が終わり、ほかの
    // プロセスの子になった）、親の終了を見張れないので動かない（監査 2026-11-21 I-15）
    process->setArguments(process->arguments()
                          << QStringLiteral("--parent-pid") << QString::number(QCoreApplication::applicationPid()));
    // 環境変数は渡さない。標準入出力以外の記述子を引き継がない
    process->setProcessEnvironment(QProcessEnvironment());
    QProcess::UnixProcessParameters params;
    params.flags = QProcess::UnixProcessFlag::CloseFileDescriptors | QProcess::UnixProcessFlag::ResetSignalHandlers;
    process->setUnixProcessParameters(params);
    process->setWorkingDirectory(QDir::rootPath());
    return std::make_unique<SelfConfinement>();
}

#else

bool PeerConfinement::isSupported()
{
    return false;
}

QStringList PeerConfinement::requiredMechanisms(Reach)
{
    return {};
}

std::unique_ptr<PeerConfinement> PeerConfinement::apply(QProcess*, const QString&, Reach, QString* error, bool)
{
    *error = QStringLiteral("the sandbox is not implemented for this operating system");
    return nullptr;
}

#endif
