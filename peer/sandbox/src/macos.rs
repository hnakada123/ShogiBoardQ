//! macOS 向け権限の制限（Seatbelt SBPL + PT_DENY_ATTACH + kqueue 親死活監視）

use nix::errno::Errno;
use nix::sys::event::{EventFilter, EventFlag, FilterFlag, KEvent, Kqueue};
use nix::sys::resource::{setrlimit, Resource};
use nix::sys::signal::{kill, Signal};
use nix::unistd::{getppid, Pid};

use crate::SandboxReport;
use sbq_protocol::schema_generated::sandbox::{mech, os};

/// サンドボックスの規則（SBPL）。既定ですべて拒否し、通信プロセスが使うものだけを許す
const PROFILE: &str = r#"(version 1)
(deny default)
(deny dynamic-code-generation)
(deny system-info (with no-log) (info-type "net.link.addr"))
(allow signal (target self))
(allow sysctl-read
  (sysctl-name-prefix "net.routetable")
  (sysctl-name-prefix "hw.")
  (sysctl-name-prefix "kern.os")
  (sysctl-name "kern.version")
  (sysctl-name "kern.maxfilesperproc")
  (sysctl-name "kern.maxfiles")
  (sysctl-name "kern.usrstack64")
  (sysctl-name "sysctl.proc_cputype"))
(deny process-info*)
(allow process-info* (target self))
(allow mach-lookup (global-name "com.apple.SystemConfiguration.configd"))
(allow network-bind (local tcp "*:*") (local udp "*:*"))
(allow network-inbound (local tcp "*:*") (local udp "*:*"))
(allow network-outbound (remote tcp "*:*") (remote udp "*:*"))
"#;

/// loopback への発信を OS の側でも止める規則（後ろの規則が勝つので、上の許可の後ろに足す）。
/// 注: Seatbelt の "localhost:*" は 127.0.0.1 / ::1 を対象とし、127.0.0.0/8 のその他アドレスは
/// アプリ側の AddrPolicy（FilteredTransport / OutboundAddrGuard）で併せて拒否する（L11）。
const NO_LOOPBACK: &str = r#"(deny network-outbound (remote ip "localhost:*"))
"#;

/// 親の終了の知らせ（kqueue の NOTE_EXIT）を登録する。親がすでに終わっていれば失敗する
fn watch_parent(ppid: i32) -> Result<Kqueue, String> {
    let ident = usize::try_from(ppid).map_err(|_| "invalid parent".to_owned())?;
    let queue = Kqueue::new().map_err(|e| format!("kqueue: {e}"))?;
    let change = KEvent::new(
        ident,
        EventFilter::EVFILT_PROC,
        EventFlag::EV_ADD | EventFlag::EV_ONESHOT,
        FilterFlag::NOTE_EXIT,
        0,
        0,
    );
    queue
        .kevent(&[change], &mut [], None)
        .map_err(|e| format!("watching the parent: {e}"))?;
    if getppid().as_raw() != ppid {
        return Err("parent already exited".to_owned());
    }
    Ok(queue)
}

/// 親が終わるまで待ち、終わったらこのプロセスを終わらせる（Linux の PR_SET_PDEATHSIG と同じく SIGKILL）
fn die_with_parent(queue: Kqueue) {
    loop {
        let mut events = [KEvent::new(
            0,
            EventFilter::EVFILT_PROC,
            EventFlag::empty(),
            FilterFlag::empty(),
            0,
            0,
        )];
        match queue.kevent(&[], &mut events, None) {
            Ok(0) | Err(Errno::EINTR) => continue,
            // 親の終了の知らせか、見張れなくなった（どちらでも、親なしでは動き続けない）
            Ok(_) | Err(_) => break,
        }
    }
    let _ = kill(Pid::this(), Signal::SIGKILL);
    // SIGKILL 到達前の極短区間のフォールバック（親プロセス喪失時の強制終了）
    std::process::exit(1);
}

pub fn apply(initial_ppid: Option<i32>, no_loopback: bool) -> Result<SandboxReport, String> {
    let mut mechanisms = Vec::new();

    let parent_watch = match initial_ppid {
        Some(ppid) => Some(watch_parent(ppid)?),
        None => None,
    };

    setrlimit(Resource::RLIMIT_CORE, 0, 0).map_err(|e| format!("RLIMIT_CORE: {e}"))?;
    mechanisms.push(mech::NO_CORE_DUMP);
    sbq_peer_macos::deny_attach().map_err(|e| format!("PT_DENY_ATTACH: {e}"))?;
    mechanisms.push(mech::DENY_ATTACH);

    // CoreFoundation の主バンドルを、掛ける前に作っておく
    let _ = sbq_peer_macos::resolve_main_bundle();

    let profile = if no_loopback {
        [PROFILE, NO_LOOPBACK].concat()
    } else {
        PROFILE.to_owned()
    };
    sbq_peer_macos::apply_profile(&profile).map_err(|e| format!("sandbox_init: {e}"))?;
    if !sbq_peer_macos::is_sandboxed() {
        return Err("the sandbox is not in effect".to_owned());
    }
    mechanisms.push(mech::SEATBELT);
    if no_loopback {
        mechanisms.push(mech::SEATBELT_NO_LOOPBACK);
    }

    if let Some(queue) = parent_watch {
        std::thread::Builder::new()
            .name("parent-watch".to_owned())
            .spawn(move || die_with_parent(queue))
            .map_err(|e| format!("parent watch: {e}"))?;
        mechanisms.push(mech::PARENT_DEATH_WATCH);
    }

    Ok(SandboxReport {
        applied: true,
        os: os::MACOS,
        mechanisms,
        landlock_abi: 0,
    })
}
