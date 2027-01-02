//! The whole line in one process, linked against the app's own libcrypto:
//! a door with a stand-in shell and screen, and the app's side against it
//! (pairing, a wrong and a right password, the picture, tiles, coming back
//! by the saved keys, and what must be refused). src/remote/line/src/check.rs.
#[tokio::test(flavor = "multi_thread", worker_threads = 2)]
async fn the_whole_line() {
    // (each wait in it has a deadline of its own; this is the backstop)
    let report = tokio::time::timeout(std::time::Duration::from_secs(300), line::check::run()).await.expect("the whole line: no end in 300 s");
    for (ok, l) in &report {
        eprintln!("{} {l}", if *ok { "ok" } else { "NO" });
    }
    assert!(!report.is_empty());
    assert!(report.iter().all(|(ok, _)| *ok));
}
