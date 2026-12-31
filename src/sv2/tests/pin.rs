// Commit of the SRI release tag v1.14.0. Update together with Cargo.toml and
// contrib/devtools/gen-sv2-crates-mk.py.
const SRI_REV: &str = "1b04bb2941c9496aed06bf78c8071ee9f7c29cb8";

#[test]
fn sri_protocol_libraries_are_pinned_to_release_1_14_0() {
    let expected = format!(
        "source = \"git+https://github.com/stratum-mining/stratum?rev={SRI_REV}#{SRI_REV}\""
    );
    let sources: Vec<&str> = include_str!("../Cargo.lock")
        .lines()
        .filter(|line| line.starts_with("source = \"git+"))
        .collect();
    assert!(!sources.is_empty());
    for source in sources {
        assert_eq!(source, expected);
    }
}
