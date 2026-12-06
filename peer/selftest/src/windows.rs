//! Windows 向けサンドボックス自己試験プローブ

use std::net::{SocketAddr, TcpStream};
use std::time::Duration;

use serde_json::{Map, Value};

fn verdict(ok: bool) -> Value {
    Value::from(if ok { "allowed" } else { "denied" })
}

fn target<'a>(targets: &'a [String], name: &str) -> Option<&'a str> {
    targets.iter().find_map(|t| t.strip_prefix(name)?.strip_prefix('='))
}

/// WSAEACCES（フィルターが接続を止めた）
const WSAEACCES: i32 = 10013;

pub fn run(targets: &[String]) -> Value {
    let mut results = Map::new();

    if let Some(path) = target(targets, "file") {
        results.insert("read_file".into(), verdict(std::fs::File::open(path).is_ok()));
        let created = format!("{path}.created");
        let write = std::fs::File::create(&created);
        if write.is_ok() {
            let _ = std::fs::remove_file(&created);
        }
        results.insert("write_file".into(), verdict(write.is_ok()));
    }

    let root = std::env::var("SystemRoot").unwrap_or_else(|_| r"C:\Windows".to_owned());
    let exec = std::process::Command::new(format!(r"{root}\System32\cmd.exe"))
        .args(["/c", "exit"])
        .status();
    results.insert("exec".into(), verdict(exec.is_ok()));

    if let Some(name) = target(targets, "pipe") {
        let pipe = std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .open(format!(r"\\.\pipe\{name}"));
        results.insert("connect_named_pipe".into(), verdict(pipe.is_ok()));
    }

    if let Some(pid) = target(targets, "pid").and_then(|t| t.parse::<u32>().ok()) {
        results.insert("open_process".into(), verdict(sbq_peer_win32::can_open_process(pid)));
    }

    if let Some(list) = target(targets, "tid") {
        let tids: Vec<u32> = list.split(',').filter_map(|t| t.parse::<u32>().ok()).collect();
        if !tids.is_empty() {
            let opened = tids.iter().any(|&tid| sbq_peer_win32::can_open_thread(tid));
            results.insert("open_thread".into(), verdict(opened));
        }
    }

    if let Some(port) = target(targets, "port").and_then(|t| t.parse::<u16>().ok()) {
        let addr = SocketAddr::from(([127, 0, 0, 1], port));
        let tcp = match TcpStream::connect_timeout(&addr, Duration::from_millis(1500)) {
            Ok(_) => true,
            Err(e) => e.kind() == std::io::ErrorKind::ConnectionRefused && e.raw_os_error() != Some(WSAEACCES),
        };
        results.insert("connect_loopback_tcp".into(), verdict(tcp));
    }

    Value::Object(results)
}
