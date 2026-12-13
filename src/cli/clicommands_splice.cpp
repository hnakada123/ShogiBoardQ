/// @file clicommands_splice.cpp
/// @brief shogiboardq-cli の splice-tsume コマンド（引数解釈・JSON 出力・TsumeSpliceRunner 呼び出し）

#include "clicommands.h"

#include "cliargs.h"
#include "clioutput.h"
#include "clistopwatcher.h"
#include "fieldspec.h"
#include "outputpath.h"
#include "tsumeclifields.h"
#include "tsumecollectionwriter.h"
#include "tsumegeneratorlimits.h"
#include "tsumesplicerunner.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>

#include <atomic>
#include <cmath>
#include <optional>
#include <utility>

namespace {

/// splice-tsume の停止要求・共有抗体受信を橋渡しする受信役
class SpliceStopBridge : public QObject
{
    Q_OBJECT
public:
    SpliceStopBridge(std::atomic_bool* stopFlag, TsumeSpliceRunner& runner, bool enableImmune)
        : m_stopFlag(stopFlag)
        , m_runner(runner)
        , m_enableImmune(enableImmune)
    {
    }

public slots:
    void onStopRequested()
    {
        if (m_stopFlag) m_stopFlag->store(true, std::memory_order_relaxed);
    }

    void onControlLine(const QString& line)
    {
        if (line.startsWith(QLatin1String("exclude "))) {
            m_runner.addExcludeLine(line.mid(8).trimmed());
        } else if (m_enableImmune && line.startsWith(QLatin1String("epitope "))) {
            m_runner.immuneLibrary().addSerialized(line.mid(8).trimmed());
        }
    }

private:
    std::atomic_bool* m_stopFlag = nullptr;
    TsumeSpliceRunner& m_runner;
    bool m_enableImmune;
};

std::optional<int> parseSpliceConfig(const QJsonObject& params, TsumeSpliceRunner::Config& config,
                                     QString& outputPathOut)
{
    FieldSpecs::unpack(TsumeCliFields::spliceFields(), params, config);
    if (config.targetMoves != 0 && !TsumeGeneratorLimits::isTargetMoves(config.targetMoves)) {
        return CliOutput::failEvent(ErrorKind::InvalidArgument,
                                    QStringLiteral("target_moves must be 0 or an odd number"));
    }
    if (config.minTargetMoves > config.maxTargetMoves) {
        return CliOutput::failEvent(ErrorKind::InvalidArgument,
                                    QStringLiteral("min_target_moves must be <= max_target_moves"));
    }
    if (config.minPrefixPlies > config.maxPrefixPlies) {
        return CliOutput::failEvent(ErrorKind::InvalidArgument,
                                    QStringLiteral("min_prefix_plies must be <= max_prefix_plies"));
    }

    outputPathOut = params.value(QStringLiteral("output_path")).toString();
    if (!outputPathOut.isEmpty()) {
        if (const auto failure = OutputPath::check(outputPathOut, true, QString())) {
            return CliOutput::failEvent(failure->kind, failure->message);
        }
    }
    if (const auto failed = CliArgs::appendInputLines(params.value(QStringLiteral("suffix_file")).toString(),
                                                      QStringLiteral("suffix_file"), config.suffixLines)) {
        return *failed;
    }
    const QString donorPath = params.value(QStringLiteral("donor_file")).toString();
    if (!donorPath.isEmpty()) {
        if (const auto failed = CliArgs::appendInputLines(donorPath, QStringLiteral("donor_file"),
                                                          config.donorLines)) {
            return *failed;
        }
    }
    if (const auto failed = CliArgs::appendInputLines(params.value(QStringLiteral("exclude_file")).toString(),
                                                      QStringLiteral("exclude_file"), config.excludeLines)) {
        return *failed;
    }
    return std::nullopt;
}

QJsonObject buildStartedJson(const TsumeSpliceRunner::Config& meta, const TsumeSpliceRunner::IndexSummary& s,
                             const QString& outputPath)
{
    QJsonObject started;
    started[QStringLiteral("suffixes")] = s.suffixes;
    started[QStringLiteral("donors")] = s.donors;
    started[QStringLiteral("exons")] = s.exons;
    started[QStringLiteral("zero_loss_exons")] = s.zeroLossExons;
    started[QStringLiteral("introns")] = s.introns;
    started[QStringLiteral("junction_keys")] = s.junctionKeys;
    FieldSpecs::writeStarted(TsumeCliFields::spliceFields(), meta, started);
    started[QStringLiteral("iterations")] = s.effectiveIterations;
    if (!outputPath.isEmpty()) started[QStringLiteral("output_path")] = outputPath;
    return started;
}

QJsonObject buildPositionJson(const TsumeSpliceRunner::FoundRecord& rec)
{
    QJsonObject posObj;
    posObj[QStringLiteral("index")] = rec.index;
    posObj[QStringLiteral("round")] = rec.round;
    posObj[QStringLiteral("sfen")] = rec.sfen;
    if (rec.verified) {
        const double eff = rec.attackPieces > 0
            ? static_cast<double>(rec.plies) / static_cast<double>(rec.attackPieces)
            : 0.0;
        posObj[QStringLiteral("pv")] = QJsonArray::fromStringList(rec.pv);
        posObj[QStringLiteral("plies")] = rec.plies;
        posObj[QStringLiteral("attack_pieces")] = rec.attackPieces;
        posObj[QStringLiteral("efficiency")] = std::round(eff * 100.0) / 100.0;
        if (rec.mdlBits) posObj[QStringLiteral("mdl_bits")] = *rec.mdlBits;
        if (rec.logicalDepth) posObj[QStringLiteral("logical_depth")] = *rec.logicalDepth;
    } else {
        posObj[QStringLiteral("expected_plies")] = rec.candidate.expectedPlies;
    }
    posObj[QStringLiteral("prefix_plies")] = rec.candidate.prefixPlies;
    posObj[QStringLiteral("suffix_plies")] = rec.candidate.suffixPlies;
    posObj[QStringLiteral("net_attack_delta")] = rec.candidate.netAttackDelta;
    posObj[QStringLiteral("splice_mode")] = rec.candidate.spliceMode;
    posObj[QStringLiteral("hops")] = rec.candidate.hops;
    if (rec.candidate.infixCutPly > 0) posObj[QStringLiteral("infix_cut_ply")] = rec.candidate.infixCutPly;
    posObj[QStringLiteral("cross_lineage")] = rec.candidate.crossLineage;
    posObj[QStringLiteral("mirrored_donor")] = rec.candidate.mirroredDonor;
    if (rec.verified) {
        posObj[QStringLiteral("removed_pieces")] = rec.removedPieces;
        posObj[QStringLiteral("verify_queries")] = rec.verifyQueries;
    } else {
        posObj[QStringLiteral("expected_prefix")] = QJsonArray::fromStringList(rec.candidate.expectedPrefix);
    }
    posObj[QStringLiteral("elapsed_ms")] = static_cast<double>(rec.elapsedMs);
    return posObj;
}

} // namespace

int CliCommands::spliceTsume(const QJsonObject& params)
{
    TsumeSpliceRunner::Config config;
    QString outputPath;
    if (const auto failed = parseSpliceConfig(params, config, outputPath)) return *failed;

    TsumeCollectionWriter::Appender appender;
    if (!outputPath.isEmpty()) {
        const QString headerLine = QStringLiteral("# ShogiBoardQ splice-tsume %1 verify=%2 started=%3")
                                       .arg(QStringLiteral(APP_VERSION),
                                            config.verify ? QStringLiteral("true") : QStringLiteral("false"),
                                            QDateTime::currentDateTime().toString(Qt::ISODate));
        QString ioError;
        if (!appender.open(outputPath, {headerLine}, &ioError)) {
            return CliOutput::failEvent(ErrorKind::FileError,
                                        QStringLiteral("Cannot open output_path: %1").arg(ioError));
        }
    }

    const TsumeSpliceRunner::Config meta = config;
    TsumeSpliceRunner runner(std::move(config));

    std::atomic_bool stopFlag{false};
    CliStopWatcher watcher(params.value(QStringLiteral("stdin_control")).toBool());
    SpliceStopBridge stopBridge(&stopFlag, runner, meta.enableImmuneFilter);
    QObject::connect(&watcher, &CliStopWatcher::stopRequested, &stopBridge, &SpliceStopBridge::onStopRequested);
    QObject::connect(&watcher, &CliStopWatcher::lineReceived, &stopBridge, &SpliceStopBridge::onControlLine);

    int ioErrorCode = 0;
    TsumeSpliceRunner::Callbacks cb;
    cb.onPoll = []() { QCoreApplication::processEvents(); };
    cb.onStarted = [&](const TsumeSpliceRunner::IndexSummary& s) {
        CliOutput::printEvent(QStringLiteral("started"), buildStartedJson(meta, s, outputPath));
    };
    cb.onPositionFound = [&](const TsumeSpliceRunner::FoundRecord& rec) {
        if (appender.isOpen()) {
            QString ioErr;
            if (!appender.append(rec.sfen, rec.pv, rec.verified, &ioErr)) {
                ioErrorCode = CliOutput::failEvent(ErrorKind::FileError,
                                                   QStringLiteral("Failed to write output file: %1").arg(ioErr));
                return false;
            }
        }
        CliOutput::printEvent(QStringLiteral("position"), buildPositionJson(rec));
        return true;
    };
    cb.onEpitopeLearned = [](const QString& token) {
        QJsonObject epObj;
        epObj[QStringLiteral("token")] = token;
        CliOutput::printEvent(QStringLiteral("epitope"), epObj);
    };
    cb.onProgress = [](const TsumeSpliceRunner::Stats& st) {
        QJsonObject prog;
        prog[QStringLiteral("generated")] = st.generated;
        prog[QStringLiteral("found")] = st.found;
        prog[QStringLiteral("rejected")] = st.rejected;
        prog[QStringLiteral("skipped_similar")] = st.skippedSimilar;
        prog[QStringLiteral("deferred_similar")] = st.deferredSimilar;
        prog[QStringLiteral("skipped_immune")] = st.skippedImmune;
        prog[QStringLiteral("immune_epitopes")] = st.immuneEpitopes;
        prog[QStringLiteral("elapsed_ms")] = static_cast<double>(st.elapsedMs);
        CliOutput::printEvent(QStringLiteral("progress"), prog);
    };
    cb.onRoundFinished = [](const TsumeSpliceRunner::RoundSummary& r) {
        QJsonObject roundObj;
        roundObj[QStringLiteral("round")] = r.round;
        roundObj[QStringLiteral("round_verified")] = r.roundVerified;
        roundObj[QStringLiteral("total_found")] = r.totalFound;
        roundObj[QStringLiteral("exons")] = r.exons;
        roundObj[QStringLiteral("zero_loss_exons")] = r.zeroLossExons;
        roundObj[QStringLiteral("elapsed_ms")] = static_cast<double>(r.elapsedMs);
        CliOutput::printEvent(QStringLiteral("round_finished"), roundObj);
    };

    const TsumeSpliceRunner::Stats finStats = runner.run(stopFlag, cb);
    if (finStats.abortedByCallback) return ioErrorCode;

    QJsonObject fin;
    fin[QStringLiteral("generated")] = finStats.generated;
    fin[QStringLiteral("found")] = finStats.found;
    fin[QStringLiteral("rejected")] = finStats.rejected;
    fin[QStringLiteral("skipped_similar")] = finStats.skippedSimilar;
    fin[QStringLiteral("deferred_similar")] = finStats.deferredSimilar;
    fin[QStringLiteral("skipped_immune")] = finStats.skippedImmune;
    fin[QStringLiteral("immune_epitopes")] = finStats.immuneEpitopes;
    fin[QStringLiteral("stopped")] = finStats.stopped;
    fin[QStringLiteral("elapsed_ms")] = static_cast<double>(finStats.elapsedMs);
    CliOutput::printEvent(QStringLiteral("finished"), fin);
    return 0;
}

#include "clicommands_splice.moc"
