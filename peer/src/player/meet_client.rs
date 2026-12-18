//! 待ち合わせのクライアント側（プレイヤー通信プロセスから協力ノードへ要求を並列送信。protocol/README.md 2.2節）

use std::sync::Arc;
use std::time::Duration;

use futures::stream::FuturesUnordered;
use futures::{AsyncWriteExt, StreamExt};
use libp2p::{PeerId, Stream, StreamProtocol};
use sbq_protocol::meet::{Request, Response, MAX_MESSAGE_BYTES, MEET_PROTOCOL};
use tokio::sync::Semaphore;

use crate::stream;
use crate::wire;

/// 要求1つを終えるまでの時間（頼む側）
const EXCHANGE_TIMEOUT: Duration = Duration::from_secs(5);
/// 並列ファンアウト時の同時ストリーム開設上限
const MAX_CONCURRENT_FANOUT: usize = 8;

async fn read_message(stream: &mut Stream) -> Option<Vec<u8>> {
    wire::read(stream, MAX_MESSAGE_BYTES).await.ok()
}

async fn write_message(stream: &mut Stream, body: &[u8]) -> Option<()> {
    wire::write(stream, body).await.ok()
}

async fn exchange_encoded(control: &mut stream::Control, node: PeerId, body: &[u8]) -> Option<Response> {
    tokio::time::timeout(EXCHANGE_TIMEOUT, async {
        let mut stream = control
            .open_stream(node, StreamProtocol::new(MEET_PROTOCOL))
            .await
            .ok()?;
        write_message(&mut stream, body).await?;
        let response = read_message(&mut stream).await?;
        let _ = stream.close().await;
        Response::decode(&response)
    })
    .await
    .ok()
    .flatten()
}

/// 要求を協力ノードへ並列ファンアウトで送る（同時実行数制限＋全体 5 秒上限）。
/// 応答を返した協力ノードごとに `on_response` を呼び、真を返したら残りを即座に中断する
pub async fn ask_nodes(
    control: &mut stream::Control,
    nodes: &[PeerId],
    request: &Request,
    mut on_response: impl FnMut(Response) -> bool,
) {
    if nodes.is_empty() {
        return;
    }
    let body = Arc::new(request.encode());
    let sem = Arc::new(Semaphore::new(MAX_CONCURRENT_FANOUT));
    let mut pending = FuturesUnordered::new();
    for &node in nodes {
        let mut ctrl = control.clone();
        let body = body.clone();
        let sem = sem.clone();
        pending.push(async move {
            let Ok(_permit) = sem.acquire_owned().await else {
                return None;
            };
            exchange_encoded(&mut ctrl, node, &body).await
        });
    }
    let _ = tokio::time::timeout(EXCHANGE_TIMEOUT, async {
        while let Some(resp) = pending.next().await {
            if let Some(response) = resp {
                if on_response(response) {
                    break;
                }
            }
        }
    })
    .await;
}
