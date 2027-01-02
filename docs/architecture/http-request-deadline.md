# HTTP request completion deadline

Core [#36204](https://github.com/bitcoin/bitcoin/pull/36204) (commits `bf3e83c53a8187d775d74367ae47cc97d7208f0d` and
`c2f6c84e1b0fab51a1bb2f6badd07df5481a6340`) adds a deadline to
`HTTPRemoteClient`, a class of the socket-based HTTP server that replaced
libevent in Core. This branch has no such class: `src/httpserver.cpp` serves
HTTP with libevent's evhttp, which owns the sockets, parses the requests and
hands over a request only once it is complete. The behavior is therefore
implemented again on top of libevent.

## What libevent does

`evhttp_set_timeout` sets the read and write timeouts of each connection's
bufferevent. The read timeout is restarted by every read. These are the only
timeouts of a server connection in the sources of libevent 2.1.8, 2.1.12 and
2.1.13; nothing limits the time a whole request may take. A node built
with libevent 2.1.12 and started with `-rpcservertimeout=2` kept a client that
sent one byte of a request every half second connected for more than 20
seconds, when the test gave up. See the
[migration report](../migration-report.md#http-request-completion-deadline-task-20261222-0010-01).

## Deadline

`InitHTTPServer` registers `http_bevcb` with `evhttp_set_bevcb` when
`-rpcservertimeout` is positive. libevent calls it for every accepted
connection. It creates the bufferevent with the options libevent uses itself
and adds `http_input_cb` as a callback of its input buffer. All of this code
runs in the HTTP event loop thread.

- At the first bytes of a request, `http_input_cb` records the time in
  `g_request_starts`. libevent has just restarted the read timeout, which then
  ends at the deadline.
- At every later read of the same request it sets the read timeout to the time
  that is left until the deadline. When that timeout ends, libevent closes the
  connection as it does for an idle one.
- If bytes are read after the deadline, before libevent processed the read
  timeout, it queues a timeout event for the bufferevent with
  `bufferevent_trigger_event`. libevent runs the event from the event loop and
  closes the connection as for the read timeout, whatever arrives in between.
- `http_request_cb` receives the complete request and removes the entry. If
  the deadline has passed, it does not hand the request to a worker thread and
  answers it with status 408, after which libevent closes the connection.
  Otherwise it restores both timeouts to `-rpcservertimeout`, so the next
  request on the connection starts with a whole idle timeout.
- When a response is complete, bytes that were read along with its request
  are the beginning of the next request. libevent reads the rest from then on,
  so the completion callback of the response records the time as the start of
  that request.

Both checks compare the same start time with a clock that does not go back.
A request for which the timeout event is queued is therefore never handed to
a worker thread.

The read timeout serves as the deadline timer because libevent owns it and
removes it with the connection. libevent does not tell when it closes a
connection whose request is not complete, so a timer of the node's own could
run for a connection that is gone.

libevent 2.1.9 and later do not read from a connection while a complete
request is being handled, and for earlier versions `http_request_cb` already
disables reading. The connection then has neither an entry nor a running read
timeout, so the deadline cannot end while a worker thread handles the request.
Requests that libevent rejects itself, such as oversized headers,
are answered with `Connection: close`.

## Entries of closed connections

libevent does not report that it closed a connection whose request was not
complete, so the entry of such a connection stays in `g_request_starts`.
`http_bevcb` removes an entry for the address of a new bufferevent, so a new
connection never takes over the start time of an earlier one. Entries older
than twice the timeout are removed when a request starts, at most once per
timeout. A connection that is still open has no entry that old.

## Differences from upstream

- libevent closes the connection, so there is no log message for it.
- libevent reads its clock once per loop iteration, and that clock can be a
  coarse one, so the connection can close a few milliseconds before the deadline.
- Upstream restarts the deadline of a partly received request while a response
  goes out. Here it starts when the response is complete.
- A request whose last bytes are read after the deadline gets status 408 if
  libevent sends it before it closes the connection. Upstream sends nothing.
- This branch has no `-rpcmaxconnections`.
