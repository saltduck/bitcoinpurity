# Bitcoin Purity Software Updates

This document describes the signed `releases.json` manifest used by the
bitcoin-qt GUI update checker and the operational workflow for publishing it.

## Overview

The GUI periodically fetches:

```text
https://downloads.bitcoinpurity.org/releases.json
```

The manifest is signed with the same ECDSA scheme as official datadir package
manifests (`contrib/official-packages/sign-manifest.py`). The client verifies the
signature before comparing versions or downloading artifacts.

User flow:

1. Detect a newer signed release for the current platform.
2. Prompt the user in the GUI.
3. Download the archive to the system Downloads folder.
4. Verify `archive_sha256` from the manifest.
5. Show platform-specific manual install instructions.

The client does **not** replace installed binaries automatically.

## Manifest schema (`schema: 1`)

```json
{
  "schema": 1,
  "latest": {
    "version": "1.0.1",
    "released_at": "2026-09-02T00:00:00Z",
    "urgency": "optional",
    "release_notes_url": "https://github.com/saltduck/bitcoinpurity/releases/tag/v1.0.1",
    "artifacts": [
      {
        "platform": "linux-x86_64",
        "download_uri": "https://github.com/saltduck/bitcoinpurity/releases/download/v1.0.1/bitcoin-purity-1.0.1-x86_64-linux-gnu.tar.gz",
        "archive_sha256": "<hex>",
        "archive_size_bytes": 123456789
      }
    ]
  },
  "signature": "<base64>"
}
```

### Fields

| Field | Description |
|---|---|
| `version` | Bitcoin Purity release version (`MAJOR.MINOR.PATCH`, optional `rcN`) |
| `released_at` | ISO-8601 UTC timestamp |
| `urgency` | `optional`, `recommended`, or `required` |
| `release_notes_url` | Link shown to the user |
| `artifacts[].platform` | `linux-x86_64`, `linux-arm64`, `macos-arm64`, or `windows-x86_64` |
| `artifacts[].download_uri` | HTTPS URL (GitHub Releases or downloads.bitcoinpurity.org) |
| `artifacts[].archive_sha256` | SHA-256 of the release archive |
| `artifacts[].archive_size_bytes` | Expected file size in bytes |

## Publishing workflow

### 1. Generate the unsigned manifest

After GitHub Actions builds release archives, generate `releases.json`:

```bash
python3 contrib/official-packages/generate-releases-manifest.py \
  --version v1.0.1 \
  --artifacts-dir release-artifacts \
  --repo saltduck/bitcoinpurity \
  --output releases.json
```

`--version` must match the version embedded in every artifact filename, for example
`bitcoin-purity-1.0.0rc1-arm64-apple-darwin.zip` or
`bitcoin-win64-setup-1.0.0rc1-x86_64-w64-mingw32.exe` requires `--version 1.0.0rc1`
(or `v1.0.0rc1`). The script rejects mismatches such as `--version rc1`.

Recognized Windows packages include both `bitcoin-purity-*-win64.zip` (CI zip) and
`bitcoin-win64-setup-*-x86_64-w64-mingw32.exe` (cmake `deploy` NSIS installer).

When the artifacts directory contains multiple versions, only files matching
`--version` are included; other archives are skipped with a warning.

The release workflow runs this step automatically when a `v*` tag is pushed.

### 2. Sign the manifest

```bash
python3 contrib/official-packages/sign-manifest.py \
  --sign releases.json \
  --key manifest-sign.pem
```

GitHub Actions signs automatically when the `RELEASES_MANIFEST_SIGNING_KEY`
secret contains the PEM private key. The publishing job runs in the `release`
environment, so the secret can be an environment secret, and the protection
rules of that environment (for example required reviewers) apply before the
job signs and publishes. Without the secret the manifest is published
unsigned, to be signed as above.

### 3. Upload to the CDN

Publish the signed file to:

```text
https://downloads.bitcoinpurity.org/releases.json
```

The unsigned manifest is also attached to the GitHub Release for auditability.

## Key rotation

The embedded verification public key lives in
`src/kernel/software_updates.cpp` (`SOFTWARE_UPDATES_SIGNING_PUBKEY_HEX`).

To rotate keys:

1. Generate a new keypair: `./sign-manifest.py --generate-keypair releases-sign.pem`
2. Update the embedded public key in `software_updates.cpp`
3. Re-sign and publish `releases.json`
4. Ship a client release containing the new public key before retiring the old key

The current release uses the same key as official datadir package manifests.

## Client configuration

| Option | Default | Description |
|---|---|---|
| `-checkforupdates` | `1` | Enable automatic GUI update checks (`-nocheckforupdates` disables) |
| `-updatesmanifest=<url>` | CDN default | Override manifest URL (testing) |

Automatic checks are skipped for development builds (`-dev` suffix) and at most
once every day unless the user chooses **Help → Check for Updates…**.

## Security model

1. Manifest must be fetched from `downloads.bitcoinpurity.org` (or a local file
   when using `LOCAL` trust policy in tests).
2. Duplicate JSON keys are invalid at every depth (including objects in arrays),
   even when values are identical or key spellings use JSON escapes. The parsed
   DOM is checked before canonicalization, signature verification and use. The
   signature is then verified with the embedded secp256k1 public key.
3. Artifact downloads require HTTPS. `github.com` is limited to the case-sensitive
   `/saltduck/bitcoinpurity/releases/download/` namespace. The official download
   host and the confirmed GitHub Release CDN `release-assets.githubusercontent.com`
   remain allowed. `objects.githubusercontent.com` is not enabled without evidence
   that an official artifact requires it. Userinfo, ports, misleading
   hosts, dot path components, backslashes and percent-escaped paths are
   rejected. Encoded CDN query parameters remain allowed for signed asset URLs.
   Qt requests operator-independent programmatic approval for each redirect;
   the same URI policy is checked before following it and again on the final URL.
4. Downloads must match both `archive_size_bytes` and `archive_sha256` from the
   signed manifest. SHA256 authenticity derives from that manifest signature;
   there is no independent artifact signing system. The updater downloads and
   verifies only; installation remains manual.
