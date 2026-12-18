/// @file peerconfinement_win.cpp
/// @brief 通信プロセスの起動のしかたの実装（Windows AppContainer）

#include "peerconfinement.h"
#include "peeripcschema_generated.h"

#include <QDir>
#include <QProcess>
#include <QRandomGenerator>

#ifdef Q_OS_WIN
#include <qt_windows.h>

#include <aclapi.h>
#include <userenv.h>

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace {

/// AppContainer の名前（SID はこの名前から決まる）。同じ PC の2人がローカル対戦できるよう共有する。
/// 互いのプロセスとスレッドを開けないことは、利用者と SYSTEM だけを許す DACL で守る（監査 2026-11-21 S13）
const wchar_t kContainerName[] = L"io.github.hnakada123.ShogiBoardQ.peer";
const wchar_t kContainerDisplayName[] = L"ShogiBoardQ P2P communication process";
const wchar_t kProfileLockName[] = L"Local\\io.github.hnakada123.ShogiBoardQ.peer.profile-lock";
const wchar_t kProfileLeaseFileName[] = L"p2p-appcontainer.lock";
constexpr DWORD kProfileLockTimeoutMs = 10000;

bool lockFileRange(HANDLE handle, DWORD flags)
{
    OVERLAPPED ov{};
    return LockFileEx(handle, flags, 0, 1, 0, &ov) != 0;
}

void unlockFileRange(HANDLE handle)
{
    OVERLAPPED ov{};
    UnlockFileEx(handle, 0, 1, 0, &ov);
}

/// SID を入れる領域。DWORD 境界にそろえる（ずれると CreateProcess が ERROR_NOACCESS で失敗する）
struct alignas(DWORD) SidBuffer : std::array<BYTE, SECURITY_MAX_SID_SIZE> {
};

QString winError(const char* what, DWORD code = GetLastError())
{
    return QStringLiteral("%1 failed (%2)").arg(QLatin1String(what)).arg(code);
}

QString readLocalAppData(QString* error)
{
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (localAppData.isEmpty() || localAppData.contains(QLatin1Char('='))) {
        *error = QStringLiteral("LOCALAPPDATA is not set");
        return {};
    }
    return localAppData;
}

class ProfileLock
{
public:
    ProfileLock()
        : m_mutex(CreateMutexW(nullptr, FALSE, kProfileLockName))
    {
        if (!m_mutex) return;
        const DWORD result = WaitForSingleObject(m_mutex, kProfileLockTimeoutMs);
        m_locked = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
    }
    ~ProfileLock()
    {
        if (m_locked) ReleaseMutex(m_mutex);
        if (m_mutex) CloseHandle(m_mutex);
    }
    bool locked() const { return m_locked; }

private:
    Q_DISABLE_COPY_MOVE(ProfileLock)
    HANDLE m_mutex;
    bool m_locked = false;
};

bool allowExecution(const QString& executable, PSID containerSid, QString* error)
{
    const std::wstring path = QDir::toNativeSeparators(executable).toStdWString();
    PACL oldAcl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    DWORD code = GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr,
                                       &oldAcl, nullptr, &descriptor);
    if (code != ERROR_SUCCESS) {
        *error = winError("GetNamedSecurityInfo", code);
        return false;
    }
    SidBuffer allPackages{};
    DWORD sidSize = static_cast<DWORD>(allPackages.size());
    const bool haveAllPackages =
        CreateWellKnownSid(WinBuiltinAnyPackageSid, nullptr, allPackages.data(), &sidSize) != 0;
    bool allowed = false;
    const DWORD needed = FILE_GENERIC_READ | FILE_GENERIC_EXECUTE;
    for (DWORD i = 0; oldAcl && i < oldAcl->AceCount && !allowed; ++i) {
        void* ace = nullptr;
        if (!GetAce(oldAcl, i, &ace)) break;
        const auto* header = static_cast<const ACE_HEADER*>(ace);
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE || (header->AceFlags & INHERIT_ONLY_ACE)) continue;
        auto* allow = static_cast<ACCESS_ALLOWED_ACE*>(ace);
        PSID sid = &allow->SidStart;
        if ((allow->Mask & needed) != needed) continue;
        allowed = EqualSid(sid, containerSid) || (haveAllPackages && EqualSid(sid, allPackages.data()));
    }
    bool ok = true;
    if (!allowed) {
        EXPLICIT_ACCESSW access{};
        access.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
        access.grfAccessMode = GRANT_ACCESS;
        access.grfInheritance = NO_INHERITANCE;
        access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        access.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
        access.Trustee.ptstrName = static_cast<LPWSTR>(containerSid);
        PACL newAcl = nullptr;
        code = SetEntriesInAclW(1, &access, oldAcl, &newAcl);
        if (code == ERROR_SUCCESS) {
            code = SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                         nullptr, nullptr, newAcl, nullptr);
        }
        if (newAcl) LocalFree(newAcl);
        if (code != ERROR_SUCCESS) {
            *error = winError("granting the AppContainer access to the executable", code);
            ok = false;
        }
    }
    LocalFree(descriptor);
    return ok;
}

class WindowsConfinement;

class SuspendedStart final : public QObject
{
public:
    explicit SuspendedStart(WindowsConfinement* confinement)
        : m_confinement(confinement)
    {
    }
    void onStarted();

private:
    WindowsConfinement* m_confinement;
};

class WindowsConfinement final : public PeerConfinement
{
public:
    ~WindowsConfinement() override;
    bool prepare(const QString& executable, Reach reach, QString* error);
    void modify(QProcess::CreateProcessArguments* args);
    void resume();
    SuspendedStart* startReceiver() { return &m_started; }

private:
    bool acquireProfile(QString* error);
    void releaseProfile();
    bool prepareSecurity(QString* error);
    bool addCapability(WELL_KNOWN_SID_TYPE type);
    bool addInstanceCapability();
    bool createJob(QString* error);
    bool fill(QProcess::CreateProcessArguments* args);

    PSID m_containerSid = nullptr;
    HANDLE m_profileLease = INVALID_HANDLE_VALUE;
    bool m_profileLocked = false;
    std::array<SidBuffer, 3> m_capabilitySids{};
    SidBuffer m_instanceSid{};
    std::array<SID_AND_ATTRIBUTES, 4> m_capabilities{};
    DWORD m_capabilityCount = 0;
    SECURITY_CAPABILITIES m_security{};
    HANDLE m_job = nullptr;
    DWORD64 m_mitigation = 0;
    DWORD m_childPolicy = 0;
    std::array<HANDLE, 3> m_handles{};
    bool m_handlesSet = false;
    std::vector<BYTE> m_attributeBuffer;
    LPPROC_THREAD_ATTRIBUTE_LIST m_attributes = nullptr;
    STARTUPINFOEXW m_startup{};
    std::wstring m_environment;
    std::wstring m_directory;
    std::vector<BYTE> m_tokenUser;
    SidBuffer m_systemSid{};
    std::vector<DWORD> m_acl;
    SECURITY_DESCRIPTOR m_descriptor{};
    SECURITY_ATTRIBUTES m_processSecurity{};
    SECURITY_ATTRIBUTES m_threadSecurity{};
    PROCESS_INFORMATION* m_processInformation = nullptr;
    SuspendedStart m_started{this};
};

WindowsConfinement::~WindowsConfinement()
{
    if (m_attributes) DeleteProcThreadAttributeList(m_attributes);
    if (m_job) CloseHandle(m_job);
    if (m_containerSid) FreeSid(m_containerSid);
    releaseProfile();
}

bool WindowsConfinement::prepare(const QString& executable, Reach reach, QString* error)
{
    if (!acquireProfile(error)) return false;
    if (!addCapability(WinCapabilityInternetClientSid) || !addCapability(WinCapabilityInternetClientServerSid)
        || (reach == Reach::LocalNetwork && !addCapability(WinCapabilityPrivateNetworkClientServerSid))) {
        *error = winError("CreateWellKnownSid");
        return false;
    }
    if (!addInstanceCapability()) {
        *error = winError("creating the instance capability");
        return false;
    }
    m_security.AppContainerSid = m_containerSid;
    m_security.Capabilities = m_capabilities.data();
    m_security.CapabilityCount = m_capabilityCount;

    if (!allowExecution(executable, m_containerSid, error)) return false;
    if (!createJob(error)) return false;
    if (!prepareSecurity(error)) return false;

    m_mitigation = PROCESS_CREATION_MITIGATION_POLICY_HEAP_TERMINATE_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_BOTTOM_UP_ASLR_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_HIGH_ENTROPY_ASLR_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_STRICT_HANDLE_CHECKS_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_WIN32K_SYSTEM_CALL_DISABLE_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_PROHIBIT_DYNAMIC_CODE_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_FONT_DISABLE_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON
        | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_PREFER_SYSTEM32_ALWAYS_ON;
    m_childPolicy = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED;

    constexpr DWORD kAttributeCount = 5;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, kAttributeCount, 0, &size);
    m_attributeBuffer.resize(size);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(m_attributeBuffer.data());
    if (!InitializeProcThreadAttributeList(list, kAttributeCount, 0, &size)) {
        *error = winError("InitializeProcThreadAttributeList");
        return false;
    }
    m_attributes = list;
    if (!UpdateProcThreadAttribute(m_attributes, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &m_security,
                                   sizeof(m_security), nullptr, nullptr)
        || !UpdateProcThreadAttribute(m_attributes, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &m_job, sizeof(m_job),
                                      nullptr, nullptr)
        || !UpdateProcThreadAttribute(m_attributes, 0, PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &m_mitigation,
                                      sizeof(m_mitigation), nullptr, nullptr)
        || !UpdateProcThreadAttribute(m_attributes, 0, PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &m_childPolicy,
                                      sizeof(m_childPolicy), nullptr, nullptr)) {
        *error = winError("UpdateProcThreadAttribute");
        return false;
    }

    std::array<wchar_t, MAX_PATH> buffer{};
    UINT length = GetSystemWindowsDirectoryW(buffer.data(), static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        *error = winError("GetSystemWindowsDirectory");
        return false;
    }
    // AppContainer の CreateProcess はプロファイル/Winsock 解決のため LOCALAPPDATA と SystemRoot の2変数のみを必須要件とする（protocol/ipc.md 6章、I1）
    const QString localAppData = readLocalAppData(error);
    if (localAppData.isEmpty()) return false;
    m_environment = L"LOCALAPPDATA=" + localAppData.toStdWString();
    m_environment.push_back(L'\0');
    m_environment += L"SystemRoot=" + std::wstring(buffer.data(), length);
    m_environment.push_back(L'\0');
    m_environment.push_back(L'\0');
    length = GetSystemDirectoryW(buffer.data(), static_cast<UINT>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        *error = winError("GetSystemDirectory");
        return false;
    }
    m_directory.assign(buffer.data(), length);
    return true;
}

void WindowsConfinement::modify(QProcess::CreateProcessArguments* args)
{
    if (!fill(args)) {
        args->applicationName = nullptr;
        args->arguments = nullptr;
    }
}

void WindowsConfinement::resume()
{
    const PROCESS_INFORMATION* info = std::exchange(m_processInformation, nullptr);
    if (!info || !info->hProcess || !info->hThread) return;
    HANDLE token = nullptr;
    bool ok = OpenProcessToken(info->hProcess, TOKEN_ADJUST_DEFAULT, &token) != 0;
    if (ok) {
        TOKEN_DEFAULT_DACL dacl{};
        dacl.DefaultDacl = reinterpret_cast<PACL>(m_acl.data());
        ok = SetTokenInformation(token, TokenDefaultDacl, &dacl, sizeof(dacl)) != 0;
        CloseHandle(token);
    }
    if (!ok || ResumeThread(info->hThread) == static_cast<DWORD>(-1)) TerminateProcess(info->hProcess, 1);
}

bool WindowsConfinement::acquireProfile(QString* error)
{
    // AppContainer の CreateProcess はプロファイル/Winsock 解決のため LOCALAPPDATA と SystemRoot の2変数のみを必須要件とする（protocol/ipc.md 6章、I1）
    const QString localAppData = readLocalAppData(error);
    if (localAppData.isEmpty()) return false;
    const QString leaseDir = QDir(localAppData).filePath(QStringLiteral("ShogiBoardQ"));
    if (!QDir().mkpath(leaseDir)) {
        *error = QStringLiteral("creating AppContainer lease directory failed");
        return false;
    }
    const std::wstring leasePath =
        QDir::toNativeSeparators(QDir(leaseDir).filePath(QString::fromWCharArray(kProfileLeaseFileName))).toStdWString();

    const ProfileLock lock;
    if (!lock.locked()) {
        *error = winError("locking the AppContainer profile");
        return false;
    }
    m_profileLease = CreateFileW(leasePath.c_str(), GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (m_profileLease == INVALID_HANDLE_VALUE) {
        *error = winError("opening the AppContainer profile lease file");
        return false;
    }
    const bool soleUser = lockFileRange(m_profileLease, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY);
    if (!soleUser && GetLastError() != ERROR_LOCK_VIOLATION) {
        *error = winError("locking the AppContainer profile lease file");
        return false;
    }
    if (soleUser) {
        DeleteAppContainerProfile(kContainerName);
        unlockFileRange(m_profileLease);
    }
    if (!lockFileRange(m_profileLease, LOCKFILE_FAIL_IMMEDIATELY)) {
        *error = winError("acquiring shared AppContainer profile lease");
        return false;
    }
    m_profileLocked = true;
    HRESULT result = CreateAppContainerProfile(kContainerName, kContainerDisplayName, kContainerDisplayName,
                                               nullptr, 0, &m_containerSid);
    if (result == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) {
        result = DeriveAppContainerSidFromAppContainerName(kContainerName, &m_containerSid);
    }
    if (FAILED(result) || !m_containerSid) {
        *error = winError("creating the AppContainer profile", static_cast<DWORD>(result));
        return false;
    }
    return true;
}

void WindowsConfinement::releaseProfile()
{
    if (m_profileLease == INVALID_HANDLE_VALUE) return;
    if (m_profileLocked) {
        const ProfileLock lock;
        unlockFileRange(m_profileLease);
        m_profileLocked = false;
        if (lock.locked() && lockFileRange(m_profileLease, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY)) {
            DeleteAppContainerProfile(kContainerName);
            unlockFileRange(m_profileLease);
        }
    }
    CloseHandle(m_profileLease);
    m_profileLease = INVALID_HANDLE_VALUE;
}

bool WindowsConfinement::prepareSecurity(QString* error)
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        *error = winError("OpenProcessToken");
        return false;
    }
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    m_tokenUser.resize(size);
    const bool haveUser = size > 0 && GetTokenInformation(token, TokenUser, m_tokenUser.data(), size, &size);
    CloseHandle(token);
    if (!haveUser) {
        *error = winError("GetTokenInformation");
        return false;
    }
    const PSID user = reinterpret_cast<const TOKEN_USER*>(m_tokenUser.data())->User.Sid;
    DWORD systemSize = static_cast<DWORD>(m_systemSid.size());
    if (!CreateWellKnownSid(WinLocalSystemSid, nullptr, m_systemSid.data(), &systemSize)) {
        *error = winError("CreateWellKnownSid");
        return false;
    }
    const PSID instance = m_instanceSid.data();
    const DWORD aclSize = sizeof(ACL) + 3 * (sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD))
        + GetLengthSid(user) + GetLengthSid(m_systemSid.data()) + GetLengthSid(instance);
    m_acl.assign((aclSize + sizeof(DWORD) - 1) / sizeof(DWORD), 0);
    auto* acl = reinterpret_cast<PACL>(m_acl.data());
    if (!InitializeAcl(acl, static_cast<DWORD>(m_acl.size() * sizeof(DWORD)), ACL_REVISION)
        || !AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_ALL, user)
        || !AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_ALL, m_systemSid.data())
        || !AddAccessAllowedAce(acl, ACL_REVISION, GENERIC_ALL, instance)
        || !InitializeSecurityDescriptor(&m_descriptor, SECURITY_DESCRIPTOR_REVISION)
        || !SetSecurityDescriptorDacl(&m_descriptor, TRUE, acl, FALSE)) {
        *error = winError("building the process DACL");
        return false;
    }
    for (SECURITY_ATTRIBUTES* attributes : {&m_processSecurity, &m_threadSecurity}) {
        attributes->nLength = sizeof(SECURITY_ATTRIBUTES);
        attributes->lpSecurityDescriptor = &m_descriptor;
        attributes->bInheritHandle = FALSE;
    }
    return true;
}

bool WindowsConfinement::addCapability(WELL_KNOWN_SID_TYPE type)
{
    if (m_capabilityCount >= m_capabilitySids.size() || m_capabilityCount >= m_capabilities.size()) return false;
    auto& bytes = m_capabilitySids[m_capabilityCount];
    DWORD size = static_cast<DWORD>(bytes.size());
    if (!CreateWellKnownSid(type, nullptr, bytes.data(), &size)) return false;
    m_capabilities[m_capabilityCount].Sid = bytes.data();
    m_capabilities[m_capabilityCount].Attributes = SE_GROUP_ENABLED;
    ++m_capabilityCount;
    return true;
}

bool WindowsConfinement::addInstanceCapability()
{
    if (m_capabilityCount >= m_capabilities.size()) return false;
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_APP_PACKAGE_AUTHORITY;
    constexpr BYTE kSubAuthorities = 8;
    PSID sid = m_instanceSid.data();
    if (GetSidLengthRequired(kSubAuthorities) > m_instanceSid.size() || !InitializeSid(sid, &authority, kSubAuthorities)) {
        return false;
    }
    *GetSidSubAuthority(sid, 0) = SECURITY_CAPABILITY_BASE_RID;
    *GetSidSubAuthority(sid, 1) = SECURITY_CAPABILITY_APP_RID;
    for (DWORD i = 2; i < kSubAuthorities; ++i) *GetSidSubAuthority(sid, i) = QRandomGenerator::system()->generate();
    if (!IsValidSid(sid)) return false;
    m_capabilities[m_capabilityCount].Sid = sid;
    m_capabilities[m_capabilityCount].Attributes = SE_GROUP_ENABLED;
    ++m_capabilityCount;
    return true;
}

bool WindowsConfinement::createJob(QString* error)
{
    m_job = CreateJobObjectW(nullptr, nullptr);
    if (!m_job) {
        *error = winError("CreateJobObject");
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS
        | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    limits.BasicLimitInformation.ActiveProcessLimit = 1;
    JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
    ui.UIRestrictionsClass = JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS
        | JOB_OBJECT_UILIMIT_EXITWINDOWS | JOB_OBJECT_UILIMIT_GLOBALATOMS | JOB_OBJECT_UILIMIT_HANDLES
        | JOB_OBJECT_UILIMIT_READCLIPBOARD | JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS
        | JOB_OBJECT_UILIMIT_WRITECLIPBOARD;
    if (!SetInformationJobObject(m_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
        || !SetInformationJobObject(m_job, JobObjectBasicUIRestrictions, &ui, sizeof(ui))) {
        *error = winError("SetInformationJobObject");
        return false;
    }
    return true;
}

bool WindowsConfinement::fill(QProcess::CreateProcessArguments* args)
{
    if (!m_attributes || !args->startupInfo || m_handlesSet) return false;
    DWORD count = 0;
    for (HANDLE handle :
         {args->startupInfo->hStdInput, args->startupInfo->hStdOutput, args->startupInfo->hStdError}) {
        if (!handle || handle == INVALID_HANDLE_VALUE) return false;
        bool seen = false;
        for (DWORD i = 0; i < count; ++i) seen = seen || m_handles[i] == handle;
        if (!seen) m_handles[count++] = handle;
    }
    if (!UpdateProcThreadAttribute(m_attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, m_handles.data(),
                                   count * sizeof(HANDLE), nullptr, nullptr)) {
        return false;
    }
    m_handlesSet = true;
    m_startup.StartupInfo = *args->startupInfo;
    m_startup.StartupInfo.cb = sizeof(m_startup);
    m_startup.lpAttributeList = m_attributes;
    args->startupInfo = &m_startup.StartupInfo;
    args->flags &= ~static_cast<DWORD>(CREATE_NO_WINDOW | CREATE_NEW_CONSOLE);
    args->flags |= EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT | DETACHED_PROCESS | CREATE_SUSPENDED;
    args->inheritHandles = TRUE;
    args->environment = m_environment.data();
    args->currentDirectory = m_directory.c_str();
    args->processAttributes = &m_processSecurity;
    args->threadAttributes = &m_threadSecurity;
    m_processInformation = args->processInformation;
    return true;
}

void SuspendedStart::onStarted()
{
    m_confinement->resume();
}

} // namespace

PeerConfinement::~PeerConfinement() = default;

bool PeerConfinement::isSupported()
{
    return true;
}

QStringList PeerConfinement::requiredMechanisms(Reach reach)
{
    QStringList names;
    for (const char* name : P2p::Schema::Sandbox::kWindowsMechanisms) {
        names << QString::fromLatin1(name);
    }
    if (reach == Reach::Internet) {
        names << QString::fromLatin1(P2p::Schema::Sandbox::kWindowsInternetExtra);
    }
    return names;
}

std::unique_ptr<PeerConfinement> PeerConfinement::apply(QProcess* process, const QString& executable, Reach reach,
                                                        QString* error, bool relayOnly)
{
    Q_UNUSED(relayOnly)
    auto confinement = std::make_unique<WindowsConfinement>();
    if (!confinement->prepare(executable, reach, error)) return nullptr;
    WindowsConfinement* raw = confinement.get();
    process->setCreateProcessArgumentsModifier(
        [raw](QProcess::CreateProcessArguments* args) { raw->modify(args); });
    QObject::connect(process, &QProcess::started, raw->startReceiver(), &SuspendedStart::onStarted);
    return confinement;
}

#endif // Q_OS_WIN
