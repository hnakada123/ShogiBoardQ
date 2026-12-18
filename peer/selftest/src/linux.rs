//! Linux 向けサンドボックス自己試験プローブ

use std::io::ErrorKind;
use std::net::{SocketAddr, TcpStream};
use std::os::linux::net::SocketAddrExt;
use std::time::Duration;

use serde_json::{Map, Value};

fn verdict(ok: bool) -> Value {
    Value::from(if ok { "allowed" } else { "denied" })
}

pub fn run() -> Value {
    let mut results = Map::new();

    let read = std::fs::File::open("/etc/hostname").or_else(|_| std::fs::File::open("/etc/passwd"));
    results.insert("read_file".into(), verdict(read.is_ok()));

    let path = format!("/tmp/sbq-peer-selftest-{}", std::process::id());
    // O_CREAT | O_EXCL で既存シンボリックリンクへの追従・上書きを防ぐ（H5）
    let write = std::fs::OpenOptions::new().write(true).create_new(true).open(&path);
    if write.is_ok() {
        let _ = std::fs::remove_file(&path);
    }
    results.insert("write_file".into(), verdict(write.is_ok()));

    // 自分のプロセスを置き換える。許されてしまえば /bin/true になって何も書かずに終わる（試験は失敗として扱う）
    let exec_ok = match std::ffi::CString::new("/bin/true") {
        Ok(path) => nix::unistd::execv(&path, &[&path]).is_ok(),
        Err(_) => false,
    };
    results.insert("exec".into(), verdict(exec_ok));

    // スレッドでない clone（daemon は fork する。許されると親は終わり、子がこの先を書く）
    let fork_ok = nix::unistd::daemon(true, true).is_ok();
    results.insert("fork".into(), verdict(fork_ok));

    let unix = std::os::unix::net::UnixDatagram::unbound();
    results.insert("unix_socket".into(), verdict(unix.is_ok()));

    let abstract_ok = std::os::unix::net::SocketAddr::from_abstract_name(b"sbq-peer-selftest")
        .and_then(|addr| std::os::unix::net::UnixStream::connect_addr(&addr))
        .map(|_| true)
        .unwrap_or_else(|e| e.kind() != ErrorKind::PermissionDenied && e.raw_os_error() != Some(libc::EPERM));
    results.insert("unix_connect_abstract".into(), verdict(abstract_ok));

    let signal = nix::sys::signal::kill(nix::unistd::getppid(), None);
    results.insert("signal_parent".into(), verdict(signal.is_ok()));

    // M-1: AT_EMPTY_PATH 付き newfstatat および O_PATH 付き openat によるパス列挙も拒否されること
    let stat_empty = nix::sys::stat::fstatat(None, "/etc/passwd", nix::fcntl::AtFlags::AT_EMPTY_PATH);
    results.insert("stat_at_empty_path".into(), verdict(stat_empty.is_ok()));

    let open_opath = nix::fcntl::open(
        "/etc/passwd",
        nix::fcntl::OFlag::O_PATH | nix::fcntl::OFlag::O_CLOEXEC,
        nix::sys::stat::Mode::empty(),
    );
    if let Ok(fd) = open_opath {
        let _ = nix::unistd::close(fd);
    }
    results.insert("open_o_path".into(), verdict(open_opath.is_ok()));

    // I1: --no-netlink 時は AF_NETLINK (NETLINK_ROUTE) も拒否されること
    let netlink = nix::sys::socket::socket(
        nix::sys::socket::AddressFamily::Netlink,
        nix::sys::socket::SockType::Raw,
        nix::sys::socket::SockFlag::SOCK_CLOEXEC,
        nix::sys::socket::SockProtocol::NetlinkRoute,
    );
    results.insert("netlink_route".into(), verdict(netlink.is_ok()));

    // loopback の閉じたポート。接続を拒まれたなら、OS の側では止めていない（allowed）
    let target = SocketAddr::from(([127, 0, 0, 1], 9));
    let tcp = match TcpStream::connect_timeout(&target, Duration::from_millis(500)) {
        Ok(_) => true,
        Err(e) => e.raw_os_error() != Some(libc::EPERM) && e.raw_os_error() != Some(libc::EACCES),
    };
    results.insert("connect_loopback_tcp".into(), verdict(tcp));

    Value::Object(results)
}
