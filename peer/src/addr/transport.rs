//! すべてのダイヤルと着信に AddrPolicy を掛ける Transport の包み

use std::pin::Pin;
use std::sync::Arc;
use std::task::{Context, Poll};

use libp2p::core::muxing::StreamMuxerBox;
use libp2p::core::transport::{Boxed, DialOpts, ListenerId, Transport, TransportError, TransportEvent};
use libp2p::{Multiaddr, PeerId};

use super::policy::AddrPolicy;

/// すべてのダイヤルに宛先の規則を掛ける Transport
pub struct FilteredTransport {
    inner: Boxed<(PeerId, StreamMuxerBox)>,
    policy: Arc<AddrPolicy>,
}

impl FilteredTransport {
    pub fn new(inner: Boxed<(PeerId, StreamMuxerBox)>, policy: Arc<AddrPolicy>) -> FilteredTransport {
        FilteredTransport { inner, policy }
    }
}

impl Transport for FilteredTransport {
    type Output = (PeerId, StreamMuxerBox);
    type Error = std::io::Error;
    type ListenerUpgrade = <Boxed<(PeerId, StreamMuxerBox)> as Transport>::ListenerUpgrade;
    type Dial = <Boxed<(PeerId, StreamMuxerBox)> as Transport>::Dial;

    fn listen_on(&mut self, id: ListenerId, addr: Multiaddr) -> Result<(), TransportError<Self::Error>> {
        // relay_only では中継待受（/p2p-circuit）以外の直接待受を禁止する（M-2）
        if self.policy.relay_only() && !super::is_circuit(&addr) {
            return Err(TransportError::MultiaddrNotSupported(addr));
        }
        self.inner.listen_on(id, addr)
    }

    fn remove_listener(&mut self, id: ListenerId) -> bool {
        self.inner.remove_listener(id)
    }

    fn dial(&mut self, addr: Multiaddr, opts: DialOpts) -> Result<Self::Dial, TransportError<Self::Error>> {
        if !self.policy.allows_dial_transport(&addr) {
            return Err(TransportError::MultiaddrNotSupported(addr));
        }
        self.inner.dial(addr, opts)
    }

    fn poll(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<TransportEvent<Self::ListenerUpgrade, Self::Error>> {
        let this = self.get_mut();
        loop {
            match Pin::new(&mut this.inner).poll(cx) {
                // 受け付けない接続元から届いた接続は、暗号の手続きを始めずに捨てる（捨てると接続が閉じる）
                Poll::Ready(TransportEvent::Incoming { ref send_back_addr, .. })
                    if !this.policy.accepts_source(send_back_addr) =>
                {
                    continue
                }
                other => return other,
            }
        }
    }
}
