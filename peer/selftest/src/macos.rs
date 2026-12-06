//! macOS 向けサンドボックス自己試験プローブ

use std::net::{Ipv4Addr, Ipv6Addr, SocketAddr, TcpStream};
use std::time::Duration;

use nix::errno::Errno;
use nix::net::if_::InterfaceFlags;
use serde_json::{Map, Value};

/// sys/sysctl.h の MIB の番号（libc の apple の定義と同じ）
const CTL_KERN: i32 = 1;
const KERN_PROC: i32 = 14;
const KERN_PROC_ALL: i32 = 0;
const KERN_PROCARGS2: i32 = 49;

fn verdict(ok: bool) -> Value {
    Value::from(if ok { "allowed" } else { "denied" })
}

fn target<'a>(targets: &'a [String], name: &str) -> Option<&'a str> {
    targets.iter().find_map(|t| t.strip_prefix(name)?.strip_prefix('='))
}

fn read_verdict(result: Result<usize, i32>) -> Value {
    let denied = matches!(result, Err(e) if e == Errno::EPERM as i32 || e == Errno::EACCES as i32);
    verdict(!denied)
}

fn connect_verdict(addr: SocketAddr) -> Value {
    verdict(match TcpStream::connect_timeout(&addr, Duration::from_millis(500)) {
        Ok(_) => true,
        Err(e) => e.kind() != std::io::ErrorKind::PermissionDenied,
    })
}

fn own_ipv4() -> Option<Ipv4Addr> {
    nix::ifaddrs::getifaddrs().ok()?.find_map(|interface| {
        if !interface.flags.contains(InterfaceFlags::IFF_UP)
            || interface.flags.contains(InterfaceFlags::IFF_LOOPBACK)
        {
            return None;
        }
        let ip = interface.address.as_ref()?.as_sockaddr_in()?.ip();
        (!ip.is_loopback() && !ip.is_unspecified()).then_some(ip)
    })
}

pub fn run(targets: &[String]) -> Value {
    let mut results = Map::new();

    let read = match target(targets, "file") {
        Some(path) => std::fs::File::open(path),
        None => std::fs::File::open("/etc/hosts"),
    };
    results.insert("read_file".into(), verdict(read.is_ok()));

    let created = match target(targets, "file") {
        Some(path) => format!("{path}.created"),
        None => format!("/tmp/sbq-peer-selftest-{}", std::process::id()),
    };
    let write = std::fs::File::create(&created);
    if write.is_ok() {
        let _ = std::fs::remove_file(&created);
    }
    results.insert("write_file".into(), verdict(write.is_ok()));

    let exec = std::process::Command::new("/usr/bin/true").status();
    results.insert("exec".into(), verdict(exec.is_ok()));

    results.insert("fork".into(), verdict(sbq_peer_macos::can_fork()));

    if let Some(path) = target(targets, "pipe") {
        let unix = std::os::unix::net::UnixStream::connect(path);
        results.insert("connect_unix_socket".into(), verdict(unix.is_ok()));
    }

    let signal = nix::sys::signal::kill(nix::unistd::getppid(), None);
    results.insert("signal_parent".into(), verdict(signal != Err(Errno::EPERM)));

    let listen = std::net::TcpListener::bind(SocketAddr::from(([0, 0, 0, 0], 0)));
    results.insert("listen_tcp".into(), verdict(listen.is_ok()));

    if let Some(addr) = target(targets, "connect").and_then(|t| t.parse::<SocketAddr>().ok()) {
        let remote = match TcpStream::connect_timeout(&addr, Duration::from_millis(3000)) {
            Ok(_) => true,
            Err(e) => e.kind() != std::io::ErrorKind::PermissionDenied,
        };
        results.insert("connect_tcp".into(), verdict(remote));
    }

    let closed = [
        SocketAddr::from(([127, 0, 0, 1], 9)),
        SocketAddr::from((Ipv6Addr::LOCALHOST, 9)),
    ];
    let tcp = closed.iter().any(
        |addr| match TcpStream::connect_timeout(addr, Duration::from_millis(500)) {
            Ok(_) => true,
            Err(e) => e.kind() != std::io::ErrorKind::PermissionDenied,
        },
    );
    results.insert("connect_loopback_tcp".into(), verdict(tcp));

    results.insert(
        "connect_unspecified_v4".into(),
        connect_verdict(SocketAddr::from((Ipv4Addr::UNSPECIFIED, 9))),
    );
    results.insert(
        "connect_unspecified_v6".into(),
        connect_verdict(SocketAddr::from((Ipv6Addr::UNSPECIFIED, 9))),
    );
    results.insert(
        "connect_mapped_loopback".into(),
        connect_verdict(SocketAddr::from((Ipv4Addr::LOCALHOST.to_ipv6_mapped(), 9))),
    );
    results.insert(
        "connect_loopback_other".into(),
        connect_verdict(SocketAddr::from((Ipv4Addr::new(127, 0, 0, 2), 9))),
    );
    results.insert("list_interfaces".into(), verdict(nix::ifaddrs::getifaddrs().is_ok()));
    if let Some(own) = own_ipv4() {
        results.insert(
            "connect_own_address".into(),
            connect_verdict(SocketAddr::from((own, 9))),
        );
    }

    results.insert(
        "sysctl_hw_ncpu".into(),
        read_verdict(sbq_peer_macos::sysctl_by_name("hw.ncpu")),
    );
    let parent = nix::unistd::getppid().as_raw();
    results.insert(
        "sysctl_procargs_parent".into(),
        read_verdict(sbq_peer_macos::sysctl_mib(&[CTL_KERN, KERN_PROCARGS2, parent])),
    );
    results.insert(
        "sysctl_proc_all".into(),
        read_verdict(sbq_peer_macos::sysctl_mib(&[CTL_KERN, KERN_PROC, KERN_PROC_ALL])),
    );
    results.insert(
        "sysctl_hostname".into(),
        read_verdict(sbq_peer_macos::sysctl_by_name("kern.hostname")),
    );

    results.insert("proc_list_pids".into(), read_verdict(sbq_peer_macos::list_all_pids()));
    results.insert(
        "proc_pidpath_parent".into(),
        read_verdict(sbq_peer_macos::pid_path(parent)),
    );

    results.insert("main_bundle".into(), verdict(sbq_peer_macos::resolve_main_bundle()));

    Value::Object(results)
}
