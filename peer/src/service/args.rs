//! 協力ノードの CLI 引数パース・構造化エラー・統計ログ整形

use std::fmt;

use libp2p::Multiaddr;

/// 協力ノードの起動・初期化・識別鍵操作の構造化エラー
#[derive(Debug)]
pub(super) enum ServiceError {
    Args(String),
    Identity(String),
    Swarm(String),
    Listen,
}

impl fmt::Display for ServiceError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            ServiceError::Args(msg) | ServiceError::Swarm(msg) => f.write_str(msg),
            ServiceError::Identity(msg) => write!(f, "identity: {msg}"),
            ServiceError::Listen => f.write_str("could not listen"),
        }
    }
}

impl std::error::Error for ServiceError {}

pub(super) struct ServiceArgs {
    pub(super) network: String,
    pub(super) identity: String,
    pub(super) listen: Vec<Multiaddr>,
    pub(super) bootstrap: Vec<String>,
    pub(super) relay: bool,
    pub(super) meet: bool,
}

pub(super) fn parse_args(args: &[String]) -> Result<ServiceArgs, ServiceError> {
    let mut network = None;
    let mut identity = None;
    let mut listen = Vec::new();
    let mut bootstrap = Vec::new();
    let mut relay = false;
    let mut meet = false;
    let mut it = args.iter();
    while let Some(arg) = it.next() {
        match arg.as_str() {
            "--network" => {
                network = Some(
                    it.next()
                        .ok_or_else(|| ServiceError::Args("--network needs a value".into()))?
                        .clone(),
                );
            }
            "--identity" => {
                identity = Some(
                    it.next()
                        .ok_or_else(|| ServiceError::Args("--identity needs a value".into()))?
                        .clone(),
                );
            }
            "--listen" => {
                let text = it
                    .next()
                    .ok_or_else(|| ServiceError::Args("--listen needs a value".into()))?;
                listen.push(
                    text.parse::<Multiaddr>()
                        .map_err(|e| ServiceError::Args(format!("--listen {text}: {e}")))?,
                );
            }
            "--bootstrap" => {
                bootstrap.push(
                    it.next()
                        .ok_or_else(|| ServiceError::Args("--bootstrap needs a value".into()))?
                        .clone(),
                );
            }
            "--relay" => relay = true,
            "--meet" => meet = true,
            other => return Err(ServiceError::Args(format!("unknown option {other}"))),
        }
    }
    Ok(ServiceArgs {
        network: network.ok_or_else(|| ServiceError::Args("--network is required".into()))?,
        identity: identity.ok_or_else(|| ServiceError::Args("--identity is required".into()))?,
        listen,
        bootstrap,
        relay,
        meet,
    })
}

/// 協力ノードがログに書く数
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Counts {
    pub peers: usize,
    pub relays: Option<usize>,
    pub meets: Option<usize>,
}

pub fn log_line(counts: Counts) -> String {
    let mut line = format!("shogiboardq-peer: peers={}", counts.peers);
    if let Some(relays) = counts.relays {
        line.push_str(&format!(" relays={relays}"));
    }
    if let Some(meets) = counts.meets {
        line.push_str(&format!(" meets={meets}"));
    }
    line
}

pub fn log_line_if_changed(logged: &mut Option<Counts>, counts: Counts) -> Option<String> {
    if *logged == Some(counts) {
        return None;
    }
    *logged = Some(counts);
    Some(log_line(counts))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn counts(peers: usize, relays: Option<usize>) -> Counts {
        Counts {
            peers,
            relays,
            meets: None,
        }
    }

    #[test]
    fn log_line_shows_relays_only_when_relaying_is_enabled() {
        assert_eq!(log_line(counts(2, Some(1))), "shogiboardq-peer: peers=2 relays=1");
        assert_eq!(log_line(counts(0, Some(0))), "shogiboardq-peer: peers=0 relays=0");
        assert_eq!(log_line(counts(2, None)), "shogiboardq-peer: peers=2");
        let with_meets = |relays| Counts {
            peers: 2,
            relays,
            meets: Some(3),
        };
        assert_eq!(log_line(with_meets(Some(1))), "shogiboardq-peer: peers=2 relays=1 meets=3");
        assert_eq!(log_line(with_meets(None)), "shogiboardq-peer: peers=2 meets=3");
    }

    #[test]
    fn log_line_is_written_only_when_the_counts_change() {
        let mut logged = None;
        assert_eq!(
            log_line_if_changed(&mut logged, counts(0, Some(0))).as_deref(),
            Some("shogiboardq-peer: peers=0 relays=0")
        );
        assert_eq!(log_line_if_changed(&mut logged, counts(0, Some(0))), None);
        assert_eq!(
            log_line_if_changed(&mut logged, counts(2, Some(0))).as_deref(),
            Some("shogiboardq-peer: peers=2 relays=0")
        );
        assert_eq!(
            log_line_if_changed(&mut logged, counts(2, Some(1))).as_deref(),
            Some("shogiboardq-peer: peers=2 relays=1")
        );
        assert_eq!(log_line_if_changed(&mut logged, counts(2, Some(1))), None);
        assert_eq!(
            log_line_if_changed(&mut logged, counts(0, Some(0))).as_deref(),
            Some("shogiboardq-peer: peers=0 relays=0")
        );
    }
}
