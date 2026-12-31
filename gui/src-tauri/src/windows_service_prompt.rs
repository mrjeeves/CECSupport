//! Ask Windows to run only CEC Support's existing service verb. The desktop
//! and the Toolbox webview keep their original user token.
use std::os::windows::ffi::OsStrExt;
use std::os::windows::io::{AsRawHandle, FromRawHandle, OwnedHandle};
use std::path::Path;

use serde_json::{json, Value};
use windows_sys::Win32::{
    Foundation::{ERROR_CANCELLED, WAIT_OBJECT_0},
    System::Threading::{GetExitCodeProcess, WaitForSingleObject, INFINITE},
    UI::{
        Shell::{
            ShellExecuteExW, SEE_MASK_FLAG_NO_UI, SEE_MASK_NOASYNC, SEE_MASK_NOCLOSEPROCESS,
            SHELLEXECUTEINFOW,
        },
        WindowsAndMessaging::SW_HIDE,
    },
};

fn launch(verb: &str) -> Result<OwnedHandle, String> {
    super::service_cmd(verb).ok_or("Unknown service action.")?;
    let exe = std::env::current_exe().map_err(|e| format!("Locating Critical Support: {e}"))?;
    let profile = dirs::home_dir().ok_or("Could not locate your Windows profile.")?;
    let home = super::default_cec_home();
    let sid = super::current_windows_user_sid()?;
    // With over-the-shoulder credentials the administrator can be a different
    // account. Carry the original customer's profile and SID across UAC.
    let parameters = parameters(verb, &profile, &home, &sid)?;
    let file: Vec<_> = exe.as_os_str().encode_wide().chain(Some(0)).collect();
    let runas: Vec<_> = "runas\0".encode_utf16().collect();
    let args: Vec<_> = parameters.encode_utf16().chain(Some(0)).collect();
    let mut info = SHELLEXECUTEINFOW {
        cbSize: std::mem::size_of::<SHELLEXECUTEINFOW>() as u32,
        fMask: SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI,
        lpVerb: runas.as_ptr(),
        lpFile: file.as_ptr(),
        lpParameters: args.as_ptr(),
        nShow: SW_HIDE,
        ..Default::default()
    };
    // SAFETY: the three nul-terminated buffers remain valid for this synchronous call.
    if unsafe { ShellExecuteExW(&mut info) } == 0 {
        let error = std::io::Error::last_os_error();
        return Err(if error.raw_os_error() == Some(ERROR_CANCELLED as i32) {
            "Administrator approval was cancelled.".into()
        } else {
            format!("Windows could not request administrator approval: {error}")
        });
    }
    if info.hProcess.is_null() {
        return Err("Windows did not return a service setup process.".into());
    }
    // SAFETY: SEE_MASK_NOCLOSEPROCESS transfers this process handle to us.
    Ok(unsafe { OwnedHandle::from_raw_handle(info.hProcess) })
}

fn parameters(verb: &str, profile: &Path, home: &Path, sid: &str) -> Result<String, String> {
    let quote = |path: &Path| {
        let value = path.to_str().ok_or("Invalid Windows profile path.")?;
        if value.contains(['"', '\0']) {
            return Err("Invalid Windows profile path.");
        }
        // A trailing backslash must not escape the closing quote.
        let slashes = value.len() - value.trim_end_matches('\\').len();
        Ok(format!("\"{value}{}\"", "\\".repeat(slashes)))
    };
    if !sid.starts_with("S-1-") || !sid[4..].bytes().all(|c| c.is_ascii_digit() || c == b'-') {
        return Err("Invalid Windows account SID.".into());
    }
    Ok(format!(
        "--service-do {verb} --service-profile {} --service-home {} --service-sid {sid}",
        quote(profile)?,
        quote(home)?
    ))
}

pub(super) fn run(verb: &str, approved: impl FnOnce()) -> Result<Value, String> {
    let process = launch(verb)?;
    approved();
    let mut code = 0;
    // SAFETY: the owned process handle outlives both calls and code is writable.
    unsafe {
        if WaitForSingleObject(process.as_raw_handle(), INFINITE) != WAIT_OBJECT_0
            || GetExitCodeProcess(process.as_raw_handle(), &mut code) == 0
        {
            return Err(format!(
                "Checking service setup: {}",
                std::io::Error::last_os_error()
            ));
        }
    }
    Ok(json!({
        "ok": code == 0,
        "output": if code == 0 {
            format!("service {verb}: done")
        } else {
            format!("Critical Support service {verb} failed (exit {code}).")
        },
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn profile_arguments_preserve_spaces_and_apostrophes_without_a_shell() {
        let args = parameters(
            "install",
            Path::new(r"C:\Users\Pat O'Brien"),
            Path::new(r"D:\CEC Support\"),
            "S-1-5-21-101",
        )
        .unwrap();
        assert_eq!(
            args,
            r#"--service-do install --service-profile "C:\Users\Pat O'Brien" --service-home "D:\CEC Support\\" --service-sid S-1-5-21-101"#
        );
    }

    #[test]
    fn rejected_launch_never_releases_the_running_node() {
        assert!(run("unknown", || panic!("no approval")).is_err());
    }
}
