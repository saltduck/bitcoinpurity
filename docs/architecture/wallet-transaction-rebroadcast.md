# Manual wallet transaction rebroadcast

The wallet RPC and Qt wallet interface call `CWallet::RebroadcastSingleTransaction`.
It looks up the original transaction in the selected wallet and holds the wallet
lock through eligibility checking and submission. The Qt menu uses the same
eligibility checks when enabling the action for a single selected row.

The wallet submits the transaction through its existing chain interface with
relay enabled. The node applies normal mempool policy and the wallet's maximum
fee for a new submission. For a transaction already in the mempool, the node
announces the mempool entry using its actual witness transaction ID, subject
to normal peer inventory filtering. Periodic wallet rebroadcast and startup
mempool resubmission retain their existing scheduling and relay behavior.

See the [RPC contract](../api/wallet-transaction-rebroadcast.md).
