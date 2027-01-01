# mldsa-native

`mldsa/` is the `mldsa` directory of
[mldsa-native](https://github.com/pq-code-package/mldsa-native) at tag `v2.1.0`
(commit `c9999d77599a9f0f0281ad745ad59a83f177b22c`), copied without changes.
`LICENSE` is the license file from the root of the same commit. This file is
not part of the upstream sources.

Do not edit anything under `mldsa/`. The build glue is
[cmake/mldsa.cmake](../../cmake/mldsa.cmake), the configuration is
[src/crypto/mldsa65_config.h](../crypto/mldsa65_config.h) and the only code
using the library is [src/crypto/mldsa65.cpp](../crypto/mldsa65.cpp).

To check that the copy is unmodified, compare git tree hashes. Both commands
must print `f332284ede1a3cd8da6cfdbda2e07f06cee136ba`:

```
git rev-parse HEAD:src/mldsa-native/mldsa
git -C <mldsa-native clone> rev-parse v2.1.0:mldsa
```

To update, replace `mldsa/` with the same directory of the new tag and update
the tag, commit and tree hash above.
