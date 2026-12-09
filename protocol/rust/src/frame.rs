//! 対局フレームの外枠（protocol/README.md 2章）
//!
//! 通信プロセスは外枠だけをゼロアロケーションで確かめ、payload の意味は読まない。例外は INVITE_TOKEN。

use crate::cbor::{encode, validate, Cursor, Value};
use crate::schema_generated::frame as schema;

/// 対局フレームの libp2p プロトコル
pub const GAME_PROTOCOL: &str = schema::GAME_PROTOCOL;
/// フレームの長さの上限（長さの前置き4バイトを含めない）
pub const MAX_FRAME_BYTES: usize = schema::MAX_FRAME_BYTES;
/// 外枠の version
pub const FRAME_VERSION: u64 = schema::FRAME_VERSION;

pub const TYPE_HELLO: u16 = schema::TYPE_HELLO;
pub const TYPE_START_AGREEMENT: u16 = schema::TYPE_START_AGREEMENT;
pub const TYPE_START_SIGNATURE: u16 = schema::TYPE_START_SIGNATURE;
pub const TYPE_STATE_PROPOSE: u16 = schema::TYPE_STATE_PROPOSE;
pub const TYPE_STATE_ACCEPT: u16 = schema::TYPE_STATE_ACCEPT;
pub const TYPE_CONTROL: u16 = schema::TYPE_CONTROL;
pub const TYPE_SYNC_REQUEST: u16 = schema::TYPE_SYNC_REQUEST;
pub const TYPE_SYNC_CHUNK: u16 = schema::TYPE_SYNC_CHUNK;
pub const TYPE_RESULT_SIGNATURE: u16 = schema::TYPE_RESULT_SIGNATURE;
pub const TYPE_REJECT: u16 = schema::TYPE_REJECT;
pub const TYPE_INVITE_TOKEN: u16 = schema::TYPE_INVITE_TOKEN;

/// 外枠を確かめたフレーム（ゼロアロケーション・Copy）
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct FrameHeader {
    pub frame_type: u16,
    pub request_id: u64,
    pub game_id: [u8; 32],
    invite_token: Option<[u8; 32]>,
}

/// 外枠の誤り
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum FrameError {
    Empty,
    TooLarge,
    NotCbor,
    BadShape,
    BadVersion,
    BadType,
    BadGameId,
}

impl std::fmt::Display for FrameError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        let s = match self {
            FrameError::Empty => "empty frame",
            FrameError::TooLarge => "frame too large",
            FrameError::NotCbor => "not deterministic cbor",
            FrameError::BadShape => "frame is not a 5-element array",
            FrameError::BadVersion => "unsupported frame version",
            FrameError::BadType => "unknown frame type",
            FrameError::BadGameId => "gameId is not 32 bytes",
        };
        f.write_str(s)
    }
}

impl std::error::Error for FrameError {}

/// フレームの外枠をゼロアロケーションで確かめる
pub fn check(bytes: &[u8]) -> Result<FrameHeader, FrameError> {
    if bytes.is_empty() {
        return Err(FrameError::Empty);
    }
    if bytes.len() > MAX_FRAME_BYTES {
        return Err(FrameError::TooLarge);
    }
    validate(bytes).map_err(|_| FrameError::NotCbor)?;

    let mut cur = Cursor::new(bytes);
    if cur.next_array_len() != Some(5) {
        return Err(FrameError::BadShape);
    }
    let version = cur.next_uint().ok_or(FrameError::BadShape)?;
    if version != FRAME_VERSION {
        return Err(FrameError::BadVersion);
    }
    let frame_type = cur.next_uint().ok_or(FrameError::BadShape)?;
    let frame_type = u16::try_from(frame_type).map_err(|_| FrameError::BadType)?;
    if !(TYPE_HELLO..=TYPE_INVITE_TOKEN).contains(&frame_type) {
        return Err(FrameError::BadType);
    }
    let request_id = cur.next_uint().ok_or(FrameError::BadShape)?;
    let game_id_slice = cur.next_bytes().ok_or(FrameError::BadShape)?;
    let game_id = <[u8; 32]>::try_from(game_id_slice).map_err(|_| FrameError::BadGameId)?;
    let payload_len = cur.next_array_len().ok_or(FrameError::BadShape)?;

    let invite_token = if frame_type == TYPE_INVITE_TOKEN
        && request_id == 0
        && game_id == [0u8; 32]
        && payload_len == 1
    {
        cur.next_bytes().and_then(|b| <[u8; 32]>::try_from(b).ok())
    } else {
        None
    };

    Ok(FrameHeader {
        frame_type,
        request_id,
        game_id,
        invite_token,
    })
}

/// フレームを組み立てる
pub fn build(frame_type: u16, request_id: u64, game_id: &[u8; 32], payload: Vec<Value>) -> Vec<u8> {
    encode(&Value::Array(vec![
        Value::Uint(FRAME_VERSION),
        Value::Uint(u64::from(frame_type)),
        Value::Uint(request_id),
        Value::bytes(game_id),
        Value::Array(payload),
    ]))
}

/// INVITE_TOKEN のフレーム `[1, 11, 0, zero32, [token]]`
pub fn invite_token_frame(token: &[u8; 32]) -> Vec<u8> {
    build(TYPE_INVITE_TOKEN, 0, &[0u8; 32], vec![Value::bytes(token)])
}

/// INVITE_TOKEN のフレームならトークンを返す（形が違えば None）
pub fn invite_token(header: &FrameHeader) -> Option<[u8; 32]> {
    header.invite_token
}

#[cfg(test)]
#[allow(clippy::unwrap_used)]
mod tests {
    use super::*;

    /// INVITE_TOKEN は `[1, 11, 0, zero32, [token]]` の形だけを読む（protocol/README.md 2.1節）
    #[test]
    fn invite_token_round_trip_and_shape() {
        let token = [7u8; 32];
        let header = check(&invite_token_frame(&token)).unwrap();
        assert_eq!(header.frame_type, TYPE_INVITE_TOKEN);
        assert_eq!(invite_token(&header), Some(token));
        // 型・requestId・gameId・payload の形が違えば読まない
        let other_type = check(&build(1, 0, &[0u8; 32], vec![Value::bytes(&token)])).unwrap();
        assert_eq!(invite_token(&other_type), None);
        let with_request = check(&build(TYPE_INVITE_TOKEN, 1, &[0u8; 32], vec![Value::bytes(&token)])).unwrap();
        assert_eq!(invite_token(&with_request), None);
        let with_game = check(&build(TYPE_INVITE_TOKEN, 0, &[1u8; 32], vec![Value::bytes(&token)])).unwrap();
        assert_eq!(invite_token(&with_game), None);
        let short = check(&build(TYPE_INVITE_TOKEN, 0, &[0u8; 32], vec![Value::bytes(&[7u8; 31])])).unwrap();
        assert_eq!(invite_token(&short), None);
        let two = check(&build(
            TYPE_INVITE_TOKEN,
            0,
            &[0u8; 32],
            vec![Value::bytes(&token), Value::bytes(&token)],
        ))
        .unwrap();
        assert_eq!(invite_token(&two), None);
    }
}
