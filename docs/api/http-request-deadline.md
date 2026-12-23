# HTTP request completion deadline compatibility contract

There are no new options, RPCs, REST endpoints or response formats.

`-rpcservertimeout=<n>` (default 30 seconds) now limits two things for RPC and
REST clients:

- as before, the time a connection may stay without the node reading from it
  or writing to it;
- newly, the time from the first bytes of a request to the end of that
  request, including its body.

A client that has not completed its request in time is disconnected without an
HTTP response, like an idle client. A request whose last bytes arrive after the
deadline is not handled: the client is disconnected and may get status 408
first. The time the node takes to answer a complete request is not limited by
this option.

Every request on a persistent connection gets its own deadline. If the first
bytes of a request arrive together with the previous request, its deadline
starts when the previous response is complete.

A client that needs longer than the timeout to upload one request, for example
a large body over a slow link, is now disconnected. Before, it stayed
connected as long as some bytes arrived within each timeout period. Raise
`-rpcservertimeout` for such clients.

With `-rpcservertimeout=0` there is no deadline, and libevent applies no idle
timeout either, as before.

The limits of 8192 bytes for the request line and headers and 32 MiB for the
body are unchanged. The number of connections is not limited.

Rebuild and restart the node to activate the deadline. No data is converted.
