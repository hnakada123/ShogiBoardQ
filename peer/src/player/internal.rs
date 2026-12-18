//! プレイヤー通信プロセスのバックグラウンドタスクから主ループへの内部通知型

use libp2p::{PeerId, Stream};
use sbq_protocol::frame::FrameHeader;
use sbq_protocol::secret::wipe_slice;

use super::ipc;

/// 合言葉を付け終えた招待（createInvite の応答を、合言葉の鍵を作ってから返す）
pub(super) struct ReadyInvite {
    pub(super) request_id: String,
    pub(super) epoch: u64,
    pub(super) invite: String,
    pub(super) token: [u8; 32],
    pub(super) expires_at: u64,
    pub(super) address_count: usize,
    pub(super) code: String,
    pub(super) code_key: Option<[u8; 32]>,
    pub(super) meet_slot: Option<[u8; 32]>,
}

impl Drop for ReadyInvite {
    fn drop(&mut self) {
        wipe_slice(&mut self.token);
        if let Some(key) = &mut self.code_key {
            wipe_slice(key);
        }
        let mut invite_bytes = std::mem::take(&mut self.invite).into_bytes();
        wipe_slice(&mut invite_bytes);
        let mut code_bytes = std::mem::take(&mut self.code).into_bytes();
        wipe_slice(&mut code_bytes);
    }
}

/// 協力ノードからの招待引き取りの結果
pub(super) enum MeetOutcome {
    Found(Vec<u8>),
    NotFound,
    NoAnswer,
    Own,
}

impl Drop for MeetOutcome {
    fn drop(&mut self) {
        if let MeetOutcome::Found(body) = self {
            wipe_slice(body);
        }
    }
}

/// 引き取りのタスクから主ループへの知らせ
pub(super) struct MeetFetchResult {
    pub(super) secret: u64,
    pub(super) fetch_id: u64,
    pub(super) outcome: MeetOutcome,
}

/// 着信した未認証ストリームの先頭フレーム（主ループの内部タスク通知とは別チャンネルで渡す）
pub(super) struct InboundStream {
    pub(super) peer: PeerId,
    pub(super) stream: Stream,
    pub(super) header: FrameHeader,
    pub(super) first: Vec<u8>,
}

/// 主ループへの知らせ（接続を開くタスク・鍵を作るタスク・協力ノードとやり取りするタスクから）
pub(super) enum Internal {
    OutboundOpened {
        conn: u64,
        stream: Stream,
    },
    OutboundFailed {
        conn: u64,
        reason: ipc::CloseReason,
    },
    InviteReady(ReadyInvite),
    CodeKey {
        conn: u64,
        key: Option<[u8; 32]>,
    },
    MeetFetched(MeetFetchResult),
    MeetPutDone {
        request_id: String,
        stored: usize,
    },
    MeetGot {
        request_id: String,
        blobs: Vec<Vec<u8>>,
    },
}
