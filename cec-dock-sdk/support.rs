//! Windows x64 build dependency for the single-executable Support host.
//! Does not build, install, register or replace a shared workspace DLL.
use std::{env, fs, path::Path};

pub fn compile_support() -> String {
    assert_eq!(env::var("TARGET").unwrap(), "x86_64-pc-windows-msvc");
    let sdk = Path::new(env!("CARGO_MANIFEST_DIR"));
    cc::Build::new()
        .cpp(true)
        .file(sdk.join("CECDock.cpp"))
        .define("UNICODE", None)
        .define("_UNICODE", None)
        .define("_WIN32_WINNT", "0x0A00")
        .define("CEC_FRAME_FONTS", None)
        .define("CEC_EMBEDDED_SUPPORT", None)
        .flags([
            "/std:c++20",
            "/EHsc",
            "/utf-8",
            "/permissive-",
            "/Zc:__cplusplus",
        ])
        .compile("cec_dock");

    let out = env::var_os("OUT_DIR").unwrap();
    fs::write(Path::new(&out).join("drawer.cjs"), worker()).unwrap();

    // Tauri builds the final executable's resource table. Keep the same
    // IDs, faces, icon and font license as the shared frame.
    let fonts = sdk.join("fonts").to_str().unwrap().replace('\\', "/");
    include_str!("fonts/workspace.rc")
        .lines()
        .map(|line| line.replacen('"', &format!("\"{fonts}/"), 1))
        .collect::<Vec<_>>()
        .join("\n")
}

// Inline both CommonJS modules. Only builtins and our pinned feed are
// resolvable. No files are written next to the app or loaded from the cwd.
fn worker() -> String {
    format!(
        r#"'use strict';
const feed = {{exports: {{}}}}, updater = {{exports: {{}}}};
(function(module, require) {{
{}
}})(feed, require);
(function(module, require) {{
{}
}})(updater, name => name === './feed.cjs' ? feed.exports : require(name));
const report = line => process.stdout.write(line + '\n');
updater.exports.prepare(process.argv[2],
    require('node:path').join(process.env.LOCALAPPDATA, 'CEC Workspace', 'Packages'),
    report, {{setup: true}})
  .then(info => report('verified ' + info.name + ' ' + info.digest))
  .catch(err => {{report(err.reason || 'offline'); process.exitCode = 1;}});
"#,
        include_str!("marketplace/feed.cjs"),
        include_str!("marketplace/updater.cjs"),
    )
}
