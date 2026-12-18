//! 接続済みピア間の軽量カスタムプロトコル・ストリーム Behaviour（M11）
//!
//! `libp2p-stream = "=0.4.0-alpha"` に存在する `Shared::senders` 永続リークおよび
//! 未接続ピアへの暗黙ダイヤル経路（M8 の迂回経路）を排除するため、接続済みピア専用かつ
//! `ConnectionClosed`・`Handler::drop` の双方で確実に状態を回収する最小実装を提供する。

use std::collections::HashMap;
use std::convert::Infallible;
use std::future::{ready, Ready};
use std::io;
use std::pin::Pin;
use std::sync::{Arc, Mutex, MutexGuard};
use std::task::{Context, Poll};

use libp2p::core::transport::PortUse;
use libp2p::core::{Endpoint, InboundUpgrade, OutboundUpgrade, UpgradeInfo};
use libp2p::swarm::handler::{
    ConnectionEvent, DialUpgradeError, FullyNegotiatedInbound, FullyNegotiatedOutbound,
};
use libp2p::swarm::{
    ConnectionDenied, ConnectionHandler, ConnectionHandlerEvent, ConnectionId, FromSwarm,
    NetworkBehaviour, Stream, StreamProtocol, StreamUpgradeError, SubstreamProtocol, THandler,
    THandlerInEvent, THandlerOutEvent, ToSwarm,
};
use libp2p::{Multiaddr, PeerId};
use tokio::sync::{mpsc, oneshot};

/// 1 接続あたりの未処理送信要求キュー上限
const OUTBOUND_QUEUE_CAPACITY: usize = 16;
/// 1 プロトコルあたりの未受取着信ストリームキュー上限
const INBOUND_QUEUE_CAPACITY: usize = 64;

/// 同一プロトコルの二重登録エラー
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AlreadyRegistered;

impl std::fmt::Display for AlreadyRegistered {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str("stream protocol is already registered")
    }
}

impl std::error::Error for AlreadyRegistered {}

/// ストリーム開設失敗の理由
#[derive(Debug)]
pub enum OpenStreamError {
    NotConnected,
    UnsupportedProtocol(StreamProtocol),
    Io(io::Error),
}

impl std::fmt::Display for OpenStreamError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            OpenStreamError::NotConnected => f.write_str("peer is not connected"),
            OpenStreamError::UnsupportedProtocol(p) => write!(f, "unsupported protocol: {p}"),
            OpenStreamError::Io(e) => write!(f, "stream io error: {e}"),
        }
    }
}

impl std::error::Error for OpenStreamError {}

struct NewStream {
    protocol: StreamProtocol,
    sender: oneshot::Sender<Result<Stream, OpenStreamError>>,
}

#[derive(Default)]
struct Shared {
    inbound: HashMap<StreamProtocol, mpsc::Sender<(PeerId, Stream)>>,
    connections: HashMap<ConnectionId, PeerId>,
    senders: HashMap<ConnectionId, mpsc::Sender<NewStream>>,
}

impl Shared {
    fn lock(shared: &Arc<Mutex<Shared>>) -> MutexGuard<'_, Shared> {
        match shared.lock() {
            Ok(guard) => guard,
            Err(poisoned) => poisoned.into_inner(),
        }
    }

    fn supported_inbound_protocols(&self) -> Vec<StreamProtocol> {
        self.inbound.keys().cloned().collect()
    }

    fn register_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
    ) -> mpsc::Receiver<NewStream> {
        let (tx, rx) = mpsc::channel(OUTBOUND_QUEUE_CAPACITY);
        self.connections.insert(connection_id, peer);
        self.senders.insert(connection_id, tx);
        rx
    }

    fn remove_connection(&mut self, connection_id: ConnectionId) {
        self.connections.remove(&connection_id);
        self.senders.remove(&connection_id);
    }

    fn sender_for_peer(&mut self, peer: PeerId) -> Option<mpsc::Sender<NewStream>> {
        let mut stale = Vec::new();
        let mut chosen = None;
        for (&conn_id, &conn_peer) in &self.connections {
            if conn_peer != peer {
                continue;
            }
            if let Some(tx) = self.senders.get(&conn_id) {
                if tx.is_closed() {
                    stale.push(conn_id);
                } else {
                    chosen = Some(tx.clone());
                    break;
                }
            } else {
                stale.push(conn_id);
            }
        }
        for conn_id in stale {
            self.remove_connection(conn_id);
        }
        chosen
    }

    fn on_inbound_stream(&mut self, peer: PeerId, stream: Stream, protocol: StreamProtocol) {
        if let Some(tx) = self.inbound.get(&protocol) {
            if matches!(tx.try_send((peer, stream)), Err(mpsc::error::TrySendError::Closed(_))) {
                self.inbound.remove(&protocol);
            }
        }
    }
}

/// 着信ストリームのストリーム型
pub struct IncomingStreams {
    receiver: mpsc::Receiver<(PeerId, Stream)>,
}

impl futures::Stream for IncomingStreams {
    type Item = (PeerId, Stream);

    fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
        self.receiver.poll_recv(cx)
    }
}

/// 非同期タスクからストリームの開設・受付を行う操作ハンドル
#[derive(Clone)]
pub struct Control {
    shared: Arc<Mutex<Shared>>,
}

impl Control {
    /// 指定プロトコルの着信ストリーム受付を登録する
    pub fn accept(
        &mut self,
        protocol: StreamProtocol,
    ) -> Result<IncomingStreams, AlreadyRegistered> {
        let mut shared = Shared::lock(&self.shared);
        if shared.inbound.contains_key(&protocol) {
            return Err(AlreadyRegistered);
        }
        let (tx, rx) = mpsc::channel(INBOUND_QUEUE_CAPACITY);
        shared.inbound.insert(protocol, tx);
        Ok(IncomingStreams { receiver: rx })
    }

    /// 既に確立済みの接続を使って新しいサブストリームを開く（暗黙ダイヤルは行わない）
    pub async fn open_stream(
        &mut self,
        peer: PeerId,
        protocol: StreamProtocol,
    ) -> Result<Stream, OpenStreamError> {
        let sender = Shared::lock(&self.shared)
            .sender_for_peer(peer)
            .ok_or(OpenStreamError::NotConnected)?;
        let (tx, rx) = oneshot::channel();
        sender
            .send(NewStream { protocol, sender: tx })
            .await
            .map_err(|_| OpenStreamError::NotConnected)?;
        rx.await.map_err(|_| OpenStreamError::NotConnected)?
    }
}

/// `StreamProtocol` をそのままネゴシエーションして `Stream` を返すアップグレード
pub struct Upgrade {
    supported_protocols: Vec<StreamProtocol>,
}

impl UpgradeInfo for Upgrade {
    type Info = StreamProtocol;
    type InfoIter = std::vec::IntoIter<StreamProtocol>;

    fn protocol_info(&self) -> Self::InfoIter {
        self.supported_protocols.clone().into_iter()
    }
}

impl InboundUpgrade<Stream> for Upgrade {
    type Output = (Stream, StreamProtocol);
    type Error = Infallible;
    type Future = Ready<Result<Self::Output, Self::Error>>;

    fn upgrade_inbound(self, socket: Stream, info: Self::Info) -> Self::Future {
        ready(Ok((socket, info)))
    }
}

impl OutboundUpgrade<Stream> for Upgrade {
    type Output = (Stream, StreamProtocol);
    type Error = Infallible;
    type Future = Ready<Result<Self::Output, Self::Error>>;

    fn upgrade_outbound(self, socket: Stream, info: Self::Info) -> Self::Future {
        ready(Ok((socket, info)))
    }
}

/// 接続ごとのハンドラ（破棄時に必ず `Shared` から `connections` と `senders` を回収する）
pub struct Handler {
    remote: PeerId,
    connection_id: ConnectionId,
    shared: Arc<Mutex<Shared>>,
    receiver: mpsc::Receiver<NewStream>,
    pending_upgrade: Option<(StreamProtocol, oneshot::Sender<Result<Stream, OpenStreamError>>)>,
}

impl Drop for Handler {
    fn drop(&mut self) {
        Shared::lock(&self.shared).remove_connection(self.connection_id);
    }
}

impl ConnectionHandler for Handler {
    type FromBehaviour = Infallible;
    type ToBehaviour = Infallible;
    type InboundProtocol = Upgrade;
    type OutboundProtocol = Upgrade;
    type InboundOpenInfo = ();
    type OutboundOpenInfo = ();

    fn listen_protocol(&self) -> SubstreamProtocol<Self::InboundProtocol> {
        SubstreamProtocol::new(
            Upgrade {
                supported_protocols: Shared::lock(&self.shared).supported_inbound_protocols(),
            },
            (),
        )
    }

    fn poll(
        &mut self,
        cx: &mut Context<'_>,
    ) -> Poll<ConnectionHandlerEvent<Self::OutboundProtocol, (), Self::ToBehaviour>> {
        if self.pending_upgrade.is_some() {
            return Poll::Pending;
        }
        match self.receiver.poll_recv(cx) {
            Poll::Ready(Some(new_stream)) => {
                self.pending_upgrade = Some((new_stream.protocol.clone(), new_stream.sender));
                Poll::Ready(ConnectionHandlerEvent::OutboundSubstreamRequest {
                    protocol: SubstreamProtocol::new(
                        Upgrade {
                            supported_protocols: vec![new_stream.protocol],
                        },
                        (),
                    ),
                })
            }
            Poll::Ready(None) | Poll::Pending => Poll::Pending,
        }
    }

    fn on_behaviour_event(&mut self, event: Self::FromBehaviour) {
        match event {}
    }

    fn on_connection_event(
        &mut self,
        event: ConnectionEvent<Self::InboundProtocol, Self::OutboundProtocol>,
    ) {
        match event {
            ConnectionEvent::FullyNegotiatedInbound(FullyNegotiatedInbound {
                protocol: (stream, protocol),
                info: (),
            }) => {
                Shared::lock(&self.shared).on_inbound_stream(self.remote, stream, protocol);
            }
            ConnectionEvent::FullyNegotiatedOutbound(FullyNegotiatedOutbound {
                protocol: (stream, _actual_protocol),
                info: (),
            }) => {
                if let Some((_expected, sender)) = self.pending_upgrade.take() {
                    let _ = sender.send(Ok(stream));
                }
            }
            ConnectionEvent::DialUpgradeError(DialUpgradeError { error, info: () }) => {
                if let Some((protocol, sender)) = self.pending_upgrade.take() {
                    let mapped = match error {
                        StreamUpgradeError::Timeout => {
                            OpenStreamError::Io(io::Error::from(io::ErrorKind::TimedOut))
                        }
                        StreamUpgradeError::Apply(v) => match v {},
                        StreamUpgradeError::NegotiationFailed => {
                            OpenStreamError::UnsupportedProtocol(protocol)
                        }
                        StreamUpgradeError::Io(io_err) => OpenStreamError::Io(io_err),
                    };
                    let _ = sender.send(Err(mapped));
                }
            }
            _ => {}
        }
    }
}

/// 接続済みピア間のストリーム仲介 Behaviour
#[derive(Default)]
pub struct Behaviour {
    shared: Arc<Mutex<Shared>>,
}

impl Behaviour {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn new_control(&self) -> Control {
        Control {
            shared: Arc::clone(&self.shared),
        }
    }
}

impl NetworkBehaviour for Behaviour {
    type ConnectionHandler = Handler;
    type ToSwarm = Infallible;

    fn handle_established_inbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        _local_addr: &Multiaddr,
        _remote_addr: &Multiaddr,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        let receiver = Shared::lock(&self.shared).register_connection(connection_id, peer);
        Ok(Handler {
            remote: peer,
            connection_id,
            shared: Arc::clone(&self.shared),
            receiver,
            pending_upgrade: None,
        })
    }

    fn handle_established_outbound_connection(
        &mut self,
        connection_id: ConnectionId,
        peer: PeerId,
        _addr: &Multiaddr,
        _role_override: Endpoint,
        _port_use: PortUse,
    ) -> Result<THandler<Self>, ConnectionDenied> {
        let receiver = Shared::lock(&self.shared).register_connection(connection_id, peer);
        Ok(Handler {
            remote: peer,
            connection_id,
            shared: Arc::clone(&self.shared),
            receiver,
            pending_upgrade: None,
        })
    }

    fn on_swarm_event(&mut self, event: FromSwarm) {
        if let FromSwarm::ConnectionClosed(closed) = event {
            Shared::lock(&self.shared).remove_connection(closed.connection_id);
        }
    }

    fn on_connection_handler_event(
        &mut self,
        _peer_id: PeerId,
        _connection_id: ConnectionId,
        event: THandlerOutEvent<Self>,
    ) {
        match event {}
    }

    fn poll(
        &mut self,
        _cx: &mut Context<'_>,
    ) -> Poll<ToSwarm<Self::ToSwarm, THandlerInEvent<Self>>> {
        Poll::Pending
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 接続終了および Handler 破棄の双方で connections / senders が完全に回収されリークしない（M11）
    #[test]
    fn connection_close_and_handler_drop_release_senders() {
        let mut behaviour = Behaviour::new();
        let peer = PeerId::random();
        let c1 = ConnectionId::new_unchecked(1);
        let c2 = ConnectionId::new_unchecked(2);
        let addr = Multiaddr::empty();

        let h1 = behaviour
            .handle_established_inbound_connection(c1, peer, &addr, &addr)
            .ok();
        let h2 = behaviour
            .handle_established_outbound_connection(c2, peer, &addr, Endpoint::Dialer, PortUse::Reuse)
            .ok();
        assert!(h1.is_some());
        assert!(h2.is_some());
        {
            let guard = Shared::lock(&behaviour.shared);
            assert_eq!(guard.connections.len(), 2);
            assert_eq!(guard.senders.len(), 2);
        }

        // c1 は Handler::drop だけで回収される（他 Behaviour の拒否経路を模擬）
        drop(h1);
        {
            let guard = Shared::lock(&behaviour.shared);
            assert_eq!(guard.connections.len(), 1);
            assert_eq!(guard.senders.len(), 1);
            assert!(guard.senders.contains_key(&c2));
        }

        // c2 は ConnectionClosed 相当の remove_connection で回収される
        Shared::lock(&behaviour.shared).remove_connection(c2);
        drop(h2);
        {
            let guard = Shared::lock(&behaviour.shared);
            assert!(guard.connections.is_empty());
            assert!(guard.senders.is_empty());
        }
    }

    /// 同一プロトコルの二重 accept は AlreadyRegistered で拒否される
    #[test]
    fn duplicate_accept_is_rejected() {
        let behaviour = Behaviour::new();
        let mut control = behaviour.new_control();
        let proto = StreamProtocol::new("/sbq/test/1");
        assert!(control.accept(proto.clone()).is_ok());
        assert_eq!(control.accept(proto).err(), Some(AlreadyRegistered));
    }
}
