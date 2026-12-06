/// @file tsumeretrogradecheckpoint.cpp
/// @brief 逆算生成の途中保存（チェックポイント）ファイルの形式と読み書きの実装

#include "tsumeretrogradecheckpoint.h"

#include "boundedfile.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

#ifdef Q_OS_UNIX
#include <QRandomGenerator>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <QSaveFile>
#endif

namespace {
/// v2: allowTrimOnReject・active_certifier_allow_trim・トップレベル strict_cache・
/// mt19937_64 内部状態・64bit 文字列整数・add_remaining_to_defender_hand / strict_min_length 照合
constexpr int kCheckpointVersion = 2;

#ifdef Q_OS_UNIX
/// fd へ bytes をすべて書く（シグナルで割り込まれても続ける）。失敗したら errno を返し、書けたら 0
int writeAll(int fd, const QByteArray& bytes)
{
    const char* data = bytes.constData();
    qsizetype left = bytes.size();
    while (left > 0) {
        const ssize_t written = ::write(fd, data, static_cast<size_t>(left));
        if (written < 0) {
            if (errno == EINTR) continue;
            return errno;
        }
        data += written;
        left -= written;
    }
    return 0;
}

/// 置き換えに使う一時ファイルを、名前を変えながら O_EXCL・O_NOFOLLOW で作る（既にある名前・リンクは使わない）
int createTemporary(int dirFd, const QByteArray& name, QByteArray* tempName)
{
    for (int attempt = 0; attempt < 16; ++attempt) {
        *tempName = QByteArrayLiteral(".") + name + '.'
            + QByteArray::number(QRandomGenerator::system()->generate64(), 16) + QByteArrayLiteral(".tmp");
        const int fd = ::openat(dirFd, tempName->constData(),
                                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
        if (fd >= 0 || errno != EEXIST) return fd;
    }
    errno = EEXIST;
    return -1;
}
#endif
} // namespace

QJsonObject TsumeRetrogradeCheckpoint::begin(const TsumeRetrogradeGenerator::Settings& settings)
{
    QJsonObject root;
    root[QStringLiteral("checkpoint_version")] = kCheckpointVersion;

    QJsonObject cfg;
    cfg[QStringLiteral("target_moves")] = settings.targetMoves;
    cfg[QStringLiteral("max_positions")] = settings.maxPositionsToFind;
    cfg[QStringLiteral("beam_width")] = settings.beamWidth;
    cfg[QStringLiteral("branch_factor")] = settings.branchFactor;
    cfg[QStringLiteral("max_attack_pieces")] = settings.maxAttackPieces;
    cfg[QStringLiteral("max_defend_pieces")] = settings.maxDefendPieces;
    cfg[QStringLiteral("max_total_board_pieces")] = settings.maxTotalBoardPieces;
    cfg[QStringLiteral("add_remaining_to_defender_hand")] = settings.addRemainingToDefenderHand;
    cfg[QStringLiteral("allow_final_move_alternatives")] = settings.allowFinalMoveAlternatives;
    cfg[QStringLiteral("require_no_surplus")] = settings.requireNoSurplus;
    cfg[QStringLiteral("strict_min_length")] = settings.strictMinLength;
    root[QStringLiteral("settings")] = cfg;
    return root;
}

bool TsumeRetrogradeCheckpoint::save(const QString& path, const QJsonObject& root, QString* errorMessage)
{
    const QFileInfo info(path);
    // 保存先がシンボリックリンクなら断る（CLI の出力先の検査と同じ）。共有のフォルダに置いた途中保存は、
    // 最初の保存（約30秒後）までにほかの利用者がリンクを置けるので、開始のときだけでなく保存のたびに確かめる
    if (info.isSymLink()) {
        if (errorMessage) *errorMessage = tr("チェックポイントの保存先がシンボリックリンクなので、保存しません。");
        return false;
    }
    if (!info.dir().exists() && !QDir().mkpath(info.dir().absolutePath())) {
        if (errorMessage) *errorMessage = tr("チェックポイント保存先ディレクトリを作成できませんでした。");
        return false;
    }
    // 確かめた後に置かれたリンクも、書くときにたどらない（writeFile は名前を置き換える）
    return writeFile(path, QJsonDocument(root).toJson(QJsonDocument::Compact), errorMessage);
}

bool TsumeRetrogradeCheckpoint::writeFile(const QString& path, const QByteArray& bytes, QString* errorMessage)
{
#ifdef Q_OS_UNIX
    const QFileInfo info(path);
    const auto fail = [errorMessage](int error) {
        if (errorMessage) *errorMessage = tr("チェックポイントを保存できませんでした: %1").arg(qt_error_string(error));
        return false;
    };
    const int dirFd = ::open(QFile::encodeName(info.absolutePath()).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd < 0) return fail(errno);
    const QByteArray name = QFile::encodeName(info.fileName());
    QByteArray tempName;
    const int fd = createTemporary(dirFd, name, &tempName);
    if (fd < 0) {
        const int error = errno;
        ::close(dirFd);
        return fail(error);
    }
    // 前の途中保存が通常のファイルなら、その権限を引き継ぐ（QSaveFile と同じ。リンクはたどらない）
    struct stat previous {};
    if (::fstatat(dirFd, name.constData(), &previous, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(previous.st_mode)) {
        const int chmodResult = ::fchmod(fd, previous.st_mode & 07777);
        Q_UNUSED(chmodResult)
    }
    int error = writeAll(fd, bytes);
    if (error == 0 && ::fsync(fd) != 0) error = errno;
    if (::close(fd) != 0 && error == 0) error = errno;
    // rename は名前のリンクをたどらず、名前そのものを置き換える（ほかの利用者のリンクを置き換えられない
    // 共有のフォルダ（スティッキービット）では失敗し、リンク先は書き換わらない）
    if (error == 0 && ::renameat(dirFd, tempName.constData(), dirFd, name.constData()) != 0) error = errno;
    if (error != 0) ::unlinkat(dirFd, tempName.constData(), 0);
    ::close(dirFd);
    return error == 0 || fail(error);
#else
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorMessage) *errorMessage = file.errorString();
        return false;
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (errorMessage) *errorMessage = file.errorString();
        return false;
    }
    return true;
#endif
}

std::optional<QJsonObject> TsumeRetrogradeCheckpoint::load(const QString& path,
                                                           const TsumeRetrogradeGenerator::Settings& settings,
                                                           QString* errorMessage)
{
    // 通常のファイルだけを上限まで読む（/dev/zero・FIFO へのリンクや大きすぎるファイルで止まらない）
    QByteArray bytes;
    const BoundedFile::Result read = BoundedFile::read(path, BoundedFile::kMaxCollectionBytes, bytes);
    if (read != BoundedFile::Result::Ok) {
        if (errorMessage) {
            *errorMessage = tr("チェックポイントファイルを開けません: %1")
                                .arg(BoundedFile::describe(read, path, BoundedFile::kMaxCollectionBytes));
        }
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) *errorMessage = tr("チェックポイントファイルの JSON が不正です: %1").arg(parseError.errorString());
        return std::nullopt;
    }

    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("checkpoint_version")).toInt() != kCheckpointVersion) {
        if (errorMessage) *errorMessage = tr("未対応のチェックポイントバージョンです。");
        return std::nullopt;
    }

    const QJsonObject cfg = root.value(QStringLiteral("settings")).toObject();
    if (cfg.value(QStringLiteral("target_moves")).toInt() != settings.targetMoves) {
        if (errorMessage) {
            *errorMessage = tr("チェックポイントの目標手数 (%1) が指定 (%2) と一致しません。")
                                .arg(cfg.value(QStringLiteral("target_moves")).toInt())
                                .arg(settings.targetMoves);
        }
        return std::nullopt;
    }
    if (cfg.value(QStringLiteral("allow_final_move_alternatives")).toBool() != settings.allowFinalMoveAlternatives
        || cfg.value(QStringLiteral("require_no_surplus")).toBool() != settings.requireNoSurplus
        || cfg.value(QStringLiteral("add_remaining_to_defender_hand")).toBool() != settings.addRemainingToDefenderHand
        || cfg.value(QStringLiteral("strict_min_length")).toBool() != settings.strictMinLength) {
        if (errorMessage) {
            *errorMessage = tr("チェックポイントの厳密検証条件（最終手許容・駒余り禁止）が指定と一致しません。");
        }
        return std::nullopt;
    }
    return root;
}
