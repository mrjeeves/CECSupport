//! Preparation only. The native drawer owns consent, the package lock and
//! Windows setup. This process never initializes a GUI, service or AMS node.
use anyhow::{ensure, Context, Result};
use sha2::{Digest, Sha256};
use std::{
    env,
    ffi::OsString,
    fs::{self, File, OpenOptions},
    io::{self, Write},
    os::windows::{fs::OpenOptionsExt, process::CommandExt},
    path::{Path, PathBuf},
    process::{Command, ExitCode, Stdio},
    time::Duration,
};

const RUNTIME: &str = "Node-24.18.0-x64";
const URL: &str = "https://nodejs.org/dist/v24.18.0/win-x64/node.exe";
const SHA256: &str = "9a4eb5f1c29c6a2e93852ead46b999e284a6a5ca8bab4d4e241d587d025a52de";
const SIZE: u64 = 92_534_088;
const WORKER: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/drawer.cjs"));

fn product(mut args: impl Iterator<Item = OsString>) -> Option<OsString> {
    let key = args.next()?;
    if args.next().is_some() {
        return None;
    }
    match key.to_str()? {
        "drift" | "criticalrgb" | "criticalsound" | "criticalvideo" | "readycheck"
        | "criticalstudio" => Some(key),
        _ => None,
    }
}

pub fn prepare(args: impl Iterator<Item = OsString>) -> ExitCode {
    let Some(key) = product(args) else {
        return ExitCode::FAILURE;
    };
    let Some(local) = dirs::data_local_dir() else {
        return ExitCode::FAILURE;
    };
    match run(key, &local) {
        Ok(true) => ExitCode::SUCCESS,
        Ok(false) => ExitCode::FAILURE, // The SDK already reported the reason.
        Err(_) => {
            println!("source");
            ExitCode::FAILURE
        }
    }
}

// Refuse links and keep the verified image locked against replacement until
// the child exits. A present but damaged shared runtime must fail closed.
fn verified(path: &Path) -> Result<File> {
    let mut file = OpenOptions::new()
        .read(true)
        .share_mode(1) // FILE_SHARE_READ
        .custom_flags(0x0020_0000) // FILE_FLAG_OPEN_REPARSE_POINT
        .open(path)?;
    let meta = file.metadata()?;
    ensure!(meta.is_file() && meta.len() == SIZE, "unexpected runtime");
    let mut hash = Sha256::new();
    io::copy(&mut file, &mut hash)?;
    ensure!(format!("{:x}", hash.finalize()) == SHA256, "runtime digest");
    Ok(file)
}

fn runtime(local: &Path) -> Result<(PathBuf, File)> {
    let shared = local.join("CEC Shared").join(RUNTIME).join("node.exe");
    if shared.try_exists()? {
        let lock = verified(&shared)?;
        return Ok((shared, lock));
    }
    // Support can be the first suite app. Fetch only after an explicit
    // Install click and keep our cache separate from the MSI-owned runtime.
    let folder = local.join("CEC Support").join("Tools").join(RUNTIME);
    let cached = folder.join("node.exe");
    if !cached.try_exists()? {
        fs::create_dir_all(&folder)?;
        println!("downloading");
        tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()?
            .block_on(download(&folder, &cached))?;
    }
    let lock = verified(&cached)?;
    Ok((cached, lock))
}

async fn download(folder: &Path, cached: &Path) -> Result<()> {
    let mut response = reqwest::Client::builder()
        .timeout(Duration::from_secs(180))
        .redirect(reqwest::redirect::Policy::none())
        .build()?
        .get(URL)
        .send()
        .await?;
    ensure!(
        response.status() == reqwest::StatusCode::OK,
        "runtime unavailable"
    );
    let mut tmp = tempfile::NamedTempFile::new_in(folder)?;
    let mut remaining = SIZE;
    let mut hash = Sha256::new();
    while let Some(bytes) = response.chunk().await? {
        remaining = remaining.checked_sub(bytes.len() as u64).context("size")?;
        tmp.write_all(&bytes)?;
        hash.update(&bytes);
    }
    ensure!(
        remaining == 0 && format!("{:x}", hash.finalize()) == SHA256,
        "runtime integrity"
    );
    if let Err(err) = tmp.persist_noclobber(cached) {
        // Another product's setup can have won the race. Verify either way.
        if err.error.kind() != io::ErrorKind::AlreadyExists {
            return Err(err.into());
        }
    }
    Ok(())
}

fn run(key: OsString, local: &Path) -> Result<bool> {
    let system = env::var_os("SystemRoot").context("system root")?;
    let (exe, _lock) = runtime(local)?;
    let mut child = Command::new(exe)
        .env_clear() // No NODE_OPTIONS, preload scripts or alternate trust roots.
        .env("SystemRoot", &system)
        .env("LOCALAPPDATA", local)
        .current_dir(Path::new(&system).join("System32"))
        .creation_flags(0x0800_0000) // CREATE_NO_WINDOW
        .args(["--input-type=commonjs", "-"])
        .arg(key)
        .stdin(Stdio::piped())
        .stdout(Stdio::inherit())
        .stderr(Stdio::null())
        .spawn()?;
    let sent = child
        .stdin
        .take()
        .context("worker input")?
        .write_all(WORKER);
    let status = child.wait()?;
    sent?;
    Ok(status.success())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_one_registered_product_can_be_prepared() {
        for key in [
            "drift",
            "criticalrgb",
            "criticalsound",
            "criticalvideo",
            "readycheck",
            "criticalstudio",
        ] {
            assert!(product([key.into()].into_iter()).is_some());
        }
        for key in [
            "support",
            "allmystuff",
            "--eval",
            "C:\\setup.exe",
            "https://example.com",
        ] {
            assert!(product([key.into()].into_iter()).is_none());
        }
        assert!(product(["drift".into(), "extra".into()].into_iter()).is_none());
        assert!(product(std::iter::empty()).is_none());
    }

    #[test]
    #[ignore = "downloads the pinned Node runtime and signed setup into a disposable directory"]
    fn prepares_from_an_empty_machine_without_running_setup() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let local = tmp.path();
        assert!(run("criticalrgb".into(), local)?);
        let packages = local.join("CEC Workspace/Packages");
        assert!(fs::read_dir(packages)?.flatten().any(|entry| {
            let name = entry.file_name();
            let name = name.to_string_lossy();
            name.starts_with("CriticalRGB-") && name.ends_with("-Setup-x64.exe")
        }));
        // Recheck the cached setup using the shared-runtime path too.
        let shared = local.join("CEC Shared").join(RUNTIME);
        fs::create_dir_all(&shared)?;
        fs::copy(
            local
                .join("CEC Support/Tools")
                .join(RUNTIME)
                .join("node.exe"),
            shared.join("node.exe"),
        )?;
        assert!(run("criticalrgb".into(), local)?);
        Ok(())
    }

    #[test]
    fn invalid_shared_image_never_runs_or_falls_back_to_download() {
        let tmp = tempfile::tempdir().unwrap();
        let folder = tmp.path().join("CEC Shared").join(RUNTIME);
        fs::create_dir_all(&folder).unwrap();
        fs::write(folder.join("node.exe"), b"invalid").unwrap();
        assert!(runtime(tmp.path()).is_err());
        assert!(!tmp.path().join("CEC Support").exists());
    }
}
