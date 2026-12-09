#ifndef MATEBACKEND_H
#define MATEBACKEND_H

/// @file matebackend.h
/// @brief 詰将棋探索の同期バックエンド抽象（ISyncMateBackend / LocalDfpnBackend / SyncMateQueryDriver）

#include "mateoracle.h"
#include "matequeryloop.h"
#include "tsumemateoutcome.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>

/**
 * @brief 詰み問い合わせの同期バックエンド抽象（内蔵 df-pn 等）
 */
class ISyncMateBackend
{
public:
    virtual ~ISyncMateBackend() = default;
    virtual MateAnswer query(const MateQuery& req, const std::atomic_bool& stop) = 0;
};

/**
 * @brief 任意の MateQuerySource を同期バックエンドで完了まで駆動する共通ドライバ
 */
class SyncMateQueryDriver
{
public:
    explicit SyncMateQueryDriver(ISyncMateBackend& backend)
        : m_backend(backend)
    {
    }

    void drive(MateQuerySource& source, const std::atomic_bool& stop)
    {
        while (!source.isDone()) {
            if (stop.load(std::memory_order_relaxed)) {
                source.abort();
                return;
            }
            const std::optional<MateQuery> query = source.nextQuery();
            if (!query) {
                if (source.isDone()) break;
                continue;
            }
            const auto t0 = std::chrono::steady_clock::now();
            const MateAnswer answer = m_backend.query(*query, stop);
            if (stop.load(std::memory_order_relaxed)) {
                source.abort();
                return;
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
            source.submit(answer, elapsed);
        }
    }

private:
    ISyncMateBackend& m_backend;
};

/**
 * @brief queryMate() を備えるローカルソルバを ISyncMateBackend へ適合させるテンプレートアダプタ
 */
template <typename SolverT>
class LocalDfpnBackend final : public ISyncMateBackend
{
public:
    LocalDfpnBackend(SolverT& solver, int perQueryTimeoutMs = 0)
        : m_solver(solver)
        , m_perQueryTimeoutMs(perQueryTimeoutMs)
    {
    }

    MateAnswer query(const MateQuery& req, const std::atomic_bool& stop) override
    {
        const int timeoutMs = req.limitMs > 0
            ? (m_perQueryTimeoutMs > 0 ? std::min(m_perQueryTimeoutMs, req.limitMs) : req.limitMs)
            : m_perQueryTimeoutMs;
        return m_solver.queryMate(req.sfen, req.maxPlies, timeoutMs, stop);
    }

private:
    SolverT& m_solver;
    int m_perQueryTimeoutMs = 0;
};

#endif // MATEBACKEND_H
