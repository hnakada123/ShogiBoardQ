#ifndef TSUMERETROGRADECHECKPOINT_H
#define TSUMERETROGRADECHECKPOINT_H

/// @file tsumeretrogradecheckpoint.h
/// @brief 逆算生成の途中保存（チェックポイント）ファイルの形式と読み書き

#include "tsumeretrogradesettings.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QString>

#include <optional>

/**
 * @brief 逆算生成の途中保存ファイル
 *
 * ファイルの版・生成の条件の記録と、再開のときの照合（条件の違うチェックポイントからは再開しない）、
 * 原子的な保存を受け持つ。探索の状態そのものは TsumeRetrogradeBeam、進行中の厳密証明は
 * TsumeCertificationPipeline（TsumeCertificationSerializer 経由）が自分の分を書く。
 */
class TsumeRetrogradeCheckpoint
{
    Q_DECLARE_TR_FUNCTIONS(TsumeRetrogradeCheckpoint)

public:
    /// 版と生成の条件を書いた、チェックポイントの根（ここに探索の状態を足していく）
    static QJsonObject begin(const TsumeRetrogradeSettings& settings);
    /// path へ原子的に保存する（フォルダが無ければ作る）。保存先がシンボリックリンクなら断る
    static bool save(const QString& path, const QJsonObject& root, QString* errorMessage = nullptr);
    /// path の名前を bytes の中身のファイルで原子的に置き換える。Unix では、同じフォルダに一時ファイルを
    /// O_EXCL・O_NOFOLLOW で作って書き、renameat で名前を置き換える（名前にリンクがあってもたどらず、
    /// リンクそのものを置き換える。前の通常のファイルの権限は引き継ぐ）。フォルダは作らない
    static bool writeFile(const QString& path, const QByteArray& bytes, QString* errorMessage = nullptr);
    /// path を読み、版と条件が settings に合えば根を返す。合わなければ nullopt（理由は errorMessage）
    static std::optional<QJsonObject> load(const QString& path, const TsumeRetrogradeSettings& settings,
                                           QString* errorMessage = nullptr);
};

#endif // TSUMERETROGRADECHECKPOINT_H
