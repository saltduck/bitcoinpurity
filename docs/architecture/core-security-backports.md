# Core October 2026 security backports

Adaptations also match the official
[Core 29.5 backport](https://github.com/bitcoin/bitcoin/pull/36666).

- [#36665](https://github.com/bitcoin/bitcoin/pull/36665), commit
  `1e0c407377034e9cbb4d52f1f534c06cdf202a36`: add sockets to select's exception
  set only when RECV is requested. This prevents urgent data from bypassing
  receive backpressure. GenerateWaitSockets already honors fPauseRecv here.
  Follow-up [#36716](https://github.com/bitcoin/bitcoin/pull/36716), commit
  `97e3c9562291f5bbc2b03fef1c70e4975eb2a8c6`: the exception set is used only
  when ERR is requested, and ConnectToSocket is the only caller that requests
  it. Established connections no longer wake up for urgent data, which recv()
  never returns. This branch keeps the RECV/SEND/ERR names that predate
  upstream's RecvEvent/SendEvent/ErrorEvent scripted-diff.
- [#36667](https://github.com/bitcoin/bitcoin/pull/36667), commit
  `cc2534cdf7b14d0f1a18928ebaab7f7fdd7e839e`: record false-to-true fPauseSend
  transitions in both PushMessage and SocketSendData. Use this branch's
  GetTime<seconds>/atomic duration convention instead of upstream NodeClock.
  InactivityCheck disconnects after strictly more than TIMEOUT_INTERVAL (20
  minutes), even when other traffic continues. Subsequent queueing does not
  refresh a pause; draining then refilling starts a new interval.
- [#36669](https://github.com/bitcoin/bitcoin/pull/36669), commits
  `17556cb1f52fcbc807f65245101f72e8ec1573d8` and
  `48092a9042d8fcfd6bb7ae5911a1d53b8746d546`: widen FlatFilePos,
  CBlockFileInfo sizes, CBlockIndex offsets and interfaces::BlockInfo::data_pos
  to uint64_t. In this branch these live in chain.h and interfaces/chain.h,
  rather than upstream's blockstorage.h and kernel/chain.h. Widen allocation
  calculations and truncate/allocate offsets; use FileSeek64/FileTell64 and
  Windows _fseeki64/_ftelli64/_chsize_s. Keep the existing allocation rounding.
- [#36906](https://github.com/bitcoin/bitcoin/pull/36906), commits
  `329a79c064fe6e0d5605f3ed2789736bfbf5354c` and
  `326292c00b7e13d55b490752d0719d616524bad9`: UnserializeTransaction reads the
  input and output counts itself, rejects counts above MAX_INPUTS_PER_BLOCK and
  MAX_OUTPUTS_PER_BLOCK, and only then allocates vin and vout. The latter
  constant replaces the one in coins.cpp. TX_WITH_WITNESS_P2P additionally
  rejects empty inputs or outputs, and is used only for transactions received
  in tx, block, cmpctblock and blocktxn messages. This raises the smallest
  transaction a peer can make us allocate from 10 to 60 bytes. Witness stacks
  keep this branch's representation; upstream's serialized CScriptWitness
  (#36895) is not a prerequisite and is not included.

The changes in #36665, #36667 and #36669 implement CVE-2026-117350, CVE-2026-117349 and CVE-2026-117346
mitigations respectively. No dependency source changes are needed.

Regression coverage uses TCP urgent data on select platforms, deterministic
mock-time tests for both send queue paths, VARINT compatibility, and sparse
file operations across 2 GiB and 4 GiB. See TASK-029 for actual validation.

## IPC message contents in debug.log (Core #37036)

[#37036](https://github.com/bitcoin/bitcoin/pull/37036), commit
`4c1c53f55f59ff20af4aa1591dbe4b43f21782b2`: libmultiprocess logs the type of
each call at debug level and the message contents at trace level only.
`IpcLogOptions()` in `src/ipc/capnp/protocol.cpp` requests debug level at most,
for every event loop, so contents are never formatted or logged. The
libmultiprocess source is unchanged.
