fn main() {
    // THIRD-PARTY-NOTICES.txt (a resource every build carries) is written by
    // scripts/notices.py, which the build scripts run first; a plain
    // `cargo build` or `tauri dev` before that gets a stand-in, so the
    // resource is there to bundle.
    let notices = std::path::Path::new("THIRD-PARTY-NOTICES.txt");
    if !notices.exists() {
        std::fs::write(
            notices,
            "Not written yet: run python3 scripts/notices.py (the build scripts do).\n",
        )
        .expect("THIRD-PARTY-NOTICES.txt");
    }
    tauri_build::build()
}
