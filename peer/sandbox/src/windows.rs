//! Windows 向け権限の制限の検査（起動側が掛けた AppContainer・ジョブ・緩和ポリシーを検証）

use crate::SandboxReport;

/// 起動する側が掛けた制限を確かめる。必須のものが1つでも掛かっていなければ理由を返す
pub fn apply(with_parent: bool) -> Result<SandboxReport, String> {
    if !with_parent {
        // 協力ノードは識別鍵のファイルを自分で読むので、起動の時点でファイルを読めなくする AppContainer とは合わない
        return Err("the service mode is not supported on Windows".to_owned());
    }
    let c = sbq_peer_win32::confinement()?;
    let mut mechanisms = Vec::new();
    if !c.app_container {
        return Err("not running in an AppContainer".to_owned());
    }
    mechanisms.push("appcontainer");
    if !c.in_job || !c.kill_on_job_close {
        return Err("not in a job that ends with the parent".to_owned());
    }
    mechanisms.push("job_kill_on_close");
    if c.active_process_limit != Some(1) {
        return Err("the job does not limit the number of processes to one".to_owned());
    }
    mechanisms.push("job_single_process");
    if !c.no_child_process {
        return Err("child processes are not forbidden".to_owned());
    }
    mechanisms.push("no_child_process");
    if !c.die_on_unhandled_exception {
        return Err("the job does not suppress the error reporting dialog".to_owned());
    }
    mechanisms.push("no_error_dialog");
    // ここからは、起動した側が起動の条件と照らす（どれが要るかは起動の条件で決まるので、ここでは断らない）。
    if !c.private_network {
        mechanisms.push("no_private_network");
    }
    // 起動した側が掛ける緩和ポリシー（読めなかったものは入れない）
    for (on, name) in [
        (c.no_dynamic_code, "no_dynamic_code"),
        (c.no_win32k, "no_win32k"),
        (c.no_untrusted_images, "no_untrusted_images"),
        (c.prefer_system32_images, "prefer_system32_images"),
        (c.no_extension_points, "no_extension_points"),
        (c.no_non_system_fonts, "no_non_system_fonts"),
    ] {
        if on {
            mechanisms.push(name);
        }
    }
    Ok(SandboxReport {
        applied: true,
        os: "windows",
        mechanisms,
        landlock_abi: 0,
    })
}
