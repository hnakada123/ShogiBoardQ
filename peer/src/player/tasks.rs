//! プレイヤー通信プロセスのバックグラウンドタスク管理（`TaskPool`）
//!
//! accept / open / meet / KDF 用の汎用 `JoinSet`、接続 ID ごとの即時中断ハンドル、
//! 終了時ドレイン対象の対局ストリームの送受信タスク（`stream_tasks`）・待ち合わせ削除タスク（`delete_tasks`）、
//! および Argon2id 鍵導出の同時実行制限セマフォ（`kdf_limit`）を一元管理する。

use std::collections::HashMap;
use std::future::Future;
use std::sync::Arc;
use std::time::Duration;

use futures::StreamExt;
use libp2p::Swarm;
use tokio::sync::Semaphore;
use tokio::task::{AbortHandle, JoinSet};

use super::swarm::PlayerBehaviour;

/// 同時に走らせる Argon2id 鍵導出の上限（1件 64 MiB のため同時実行数を制限）
const MAX_CONCURRENT_KDF: usize = 2;

/// 同時実行数を制限しつつ Argon2id 鍵導出などを blocking スレッドプールで実行する
pub(super) async fn run_kdf<T, F>(kdf_limit: &Semaphore, f: F) -> Option<T>
where
    T: Send + 'static,
    F: FnOnce() -> Option<T> + Send + 'static,
{
    let _permit = kdf_limit.acquire().await.ok()?;
    tokio::task::spawn_blocking(f).await.ok().flatten()
}

/// プレイヤー通信プロセスが所有する非同期タスク群と KDF 並列制限
pub(super) struct TaskPool {
    kdf_limit: Arc<Semaphore>,
    /// バックグラウンドタスク（accept / open / meet / KDF）の一元管理
    bg: JoinSet<()>,
    /// 接続 ID ごとの進行中タスク中断ハンドル（closeConnection で即時キャンセル）
    conn_tasks: HashMap<u64, AbortHandle>,
    /// 対局ストリームの送受信タスク（終了時に、送ったフレーム（中断の知らせなど）を相手が読み終えるまで待つ）
    stream_tasks: JoinSet<()>,
    /// 協力ノードの待ち合わせ削除タスク（終了時に短時間だけ完了を待つ）
    delete_tasks: JoinSet<()>,
}

impl TaskPool {
    pub(super) fn new() -> Self {
        Self {
            kdf_limit: Arc::new(Semaphore::new(MAX_CONCURRENT_KDF)),
            bg: JoinSet::new(),
            conn_tasks: HashMap::new(),
            stream_tasks: JoinSet::new(),
            delete_tasks: JoinSet::new(),
        }
    }

    pub(super) fn kdf_limit(&self) -> Arc<Semaphore> {
        self.kdf_limit.clone()
    }

    /// 汎用バックグラウンドタスク（accept / open / meet / KDF）を起動する
    pub(super) fn spawn_bg<F>(&mut self, task: F) -> AbortHandle
    where
        F: Future<Output = ()> + Send + 'static,
    {
        self.bg.spawn(task)
    }

    /// 接続 ID に紐づくバックグラウンドタスクを起動して登録する（既存があれば先に中断）
    pub(super) fn spawn_conn<F>(&mut self, conn: u64, task: F)
    where
        F: Future<Output = ()> + Send + 'static,
    {
        let handle = self.bg.spawn(task);
        if let Some(prev) = self.conn_tasks.insert(conn, handle) {
            prev.abort();
        }
    }

    /// 接続 ID のタスク追跡を外す（完了・失敗時）
    pub(super) fn untrack_conn(&mut self, conn: u64) {
        self.conn_tasks.remove(&conn);
    }

    /// 接続 ID に紐づく進行中タスクを即時中断する
    pub(super) fn abort_conn(&mut self, conn: u64) {
        if let Some(handle) = self.conn_tasks.remove(&conn) {
            handle.abort();
        }
    }

    /// 終了時ドレイン対象の、対局ストリームの送受信タスクを起動する
    pub(super) fn spawn_stream<F>(&mut self, task: F)
    where
        F: Future<Output = ()> + Send + 'static,
    {
        self.stream_tasks.spawn(task);
    }

    /// 終了時ドレイン対象の待ち合わせ削除タスクを起動する
    pub(super) fn spawn_delete<F>(&mut self, task: F)
    where
        F: Future<Output = ()> + Send + 'static,
    {
        self.delete_tasks.spawn(task);
    }

    /// 完了済みのバックグラウンドタスクを回収してメモリ蓄積を防ぐ
    pub(super) fn reap_finished(&mut self) {
        while self.bg.try_join_next().is_some() {}
        while self.stream_tasks.try_join_next().is_some() {}
        while self.delete_tasks.try_join_next().is_some() {}
        self.conn_tasks.retain(|_, handle| !handle.is_finished());
    }

    /// 全タスクを即時中断する（異常終了時）
    pub(super) fn abort_all(&mut self) {
        self.bg.abort_all();
        self.conn_tasks.clear();
        self.stream_tasks.abort_all();
        self.delete_tasks.abort_all();
    }

    /// 正常終了時のグレースフルドレイン（汎用タスクを止め、対局ストリームの送受信・削除タスクを上限時間まで待つ）
    pub(super) async fn drain_shutdown(&mut self, swarm: &mut Swarm<PlayerBehaviour>, timeout: Duration) {
        self.conn_tasks.clear();
        self.bg.abort_all();
        self.reap_finished();
        if !self.stream_tasks.is_empty() || !self.delete_tasks.is_empty() {
            let now = tokio::time::Instant::now();
            let deadline = now.checked_add(timeout).unwrap_or(now);
            while !self.stream_tasks.is_empty() || !self.delete_tasks.is_empty() {
                tokio::select! {
                    _ = tokio::time::sleep_until(deadline) => break,
                    _ = swarm.select_next_some() => {}
                    Some(_) = self.stream_tasks.join_next(), if !self.stream_tasks.is_empty() => {}
                    Some(_) = self.delete_tasks.join_next(), if !self.delete_tasks.is_empty() => {}
                }
            }
        }
        self.stream_tasks.abort_all();
        self.delete_tasks.abort_all();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[tokio::test]
    async fn track_and_abort_conn_tasks_and_reap_finished() {
        let mut pool = TaskPool::new();
        let (tx, rx) = tokio::sync::oneshot::channel::<()>();
        pool.spawn_conn(1, async move {
            let _ = rx.await;
        });
        assert!(pool.conn_tasks.contains_key(&1));
        pool.abort_conn(1);
        assert!(!pool.conn_tasks.contains_key(&1));
        drop(tx);

        pool.spawn_conn(2, async {});
        tokio::task::yield_now().await;
        while !pool.conn_tasks.get(&2).is_none_or(AbortHandle::is_finished) {
            tokio::task::yield_now().await;
        }
        pool.reap_finished();
        assert!(pool.conn_tasks.is_empty());
        assert!(pool.bg.is_empty());
    }

    #[tokio::test]
    async fn run_kdf_returns_computed_value() {
        let pool = TaskPool::new();
        let limit = pool.kdf_limit();
        let value = run_kdf(&limit, || Some(42u32)).await;
        assert_eq!(value, Some(42));
    }
}
