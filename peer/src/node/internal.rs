//! プレイヤー通信プロセスのバックグラウンドタスクから主ループへの内部通知型

use libp2p::{PeerId, Stream};
use sbq_protocol::frame::FrameHeader;

use crate::ipc;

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

/// 協力ノードからの招待引き取りの結果
pub(super) enum MeetOutcome {
    Found(Vec<u8>),
    NotFound,
    NoAnswer,
    Own,
}

/// 引き取りのタスクから主ループへの知らせ
pub(super) struct MeetFetchResult {
    pub(super) secret: u64,
    pub(super) outcome: MeetOutcome,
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
    Inbound {
        peer: PeerId,
        stream: Stream,
        header: FrameHeader,
        first: Vec<u8>,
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
