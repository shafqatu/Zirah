Real signatures for the signature tests (src/signed.rs), all public: the same files as
usb-maker/core/tests/fixtures (see its README.md).

- `dev-SHA256SUMS`, `.gpg`, `.mldsa`: a development update list from 15 Dec 2026,
  signed by `scripts/publish.sh` with GnuPG and OpenSSL (ML-DSA-65, context
  `zirah-updates`) using Zirah's development keys.
- `dev-pubring.gpg`, `dev-mldsa.pem`: those development public keys.

The release keys must refuse them; the development keys must accept them.
