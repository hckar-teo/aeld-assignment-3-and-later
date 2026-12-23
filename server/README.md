# `aesdsocket`: a beginner's guide

This directory contains a small TCP server written in C. It listens on port
`9000`, accepts text from clients, saves complete lines to
`/var/tmp/aesdsocketdata`, and sends the accumulated file contents back.

## Socket basics

A **socket** is an endpoint that a program can use to communicate. This server
uses a TCP stream socket:

- **TCP** provides a reliable, ordered byte stream between two programs.
- A **stream** is not a sequence of messages. One `recv()` may return part of a
  line, one whole line, or several lines together. The program uses newline
  characters to decide where its messages end.
- A **port** identifies which network service should receive a connection.
  This server uses port `9000`.
- A **file descriptor** is a small integer the operating system gives a
  process for an open file, socket, or other resource. The server socket,
  each accepted client socket, and each open data file have their own
  descriptors.

The client and server need to agree on a message boundary. Here, a line ending
in `\n` is one complete packet. For example, TCP might deliver `hello\n` as
`hel` and then `lo\n`; the server buffers those bytes until it sees the
newline.

## Server lifecycle

The main flow in `aesdsocket.c` is:

```text
create socket -> bind to port 9000 -> listen
                                  |
                            accept client
                                  |
              receive bytes until newline(s) arrive
                                  |
            append each complete line to data file
                                  |
              send the whole data file to client
                                  |
                       close client socket
                                  |
                     accept another client
```

The implementation handles one client at a time. It keeps accepting clients
until it receives `SIGINT` or `SIGTERM`.

### Creating and listening on the server socket

`create_listening_socket()` performs the setup:

1. `getaddrinfo()` prepares the local IPv4 address and port.
2. `socket()` creates a TCP socket.
3. `setsockopt(..., SO_REUSEADDR, ...)` makes it easier to restart the server
   soon after it exits.
4. `bind()` reserves port `9000` for this socket.
5. `listen()` marks it as ready for incoming connection requests.

`accept()` waits for a client. It returns a **new** socket descriptor for that
client; the original listening socket stays open so the server can accept
more clients.

### Receiving, saving, and replying

`handle_client()` reads chunks with `recv()`. It adds each byte to a
dynamically allocated packet buffer. When it reaches `\n`, the packet is
complete:

1. `append_packet()` opens the data file with `O_APPEND` and writes the
   complete packet. It loops because a `write()` is allowed to write fewer
   bytes than requested.
2. `send_file_to_client()` reads the data file in fixed-size chunks and sends
   them to the client. It does not load the entire file into RAM, so the file
   can grow beyond the process's available heap.
3. The packet buffer is reused for the next line from that client.

`send_all()` also loops: `send()` may write fewer bytes than requested. If a
client sends several newline-terminated packets on one connection, the server
replies with the whole accumulated file after each packet.

The server closes a client connection when the client disconnects. It logs
`Accepted connection from ...` and `Closed connection from ...` to syslog.

### Signals and cleanup

The signal handler only records that `SIGINT` or `SIGTERM` arrived. It does
not do file or logging work inside the handler; those operations are performed
later by the normal server code.

When the main loop sees the signal, the server logs `Caught signal, exiting`,
closes the listening socket, and removes `/var/tmp/aesdsocketdata`.
`SIGPIPE` is ignored so a client disconnecting while the server is replying
does not terminate the whole server.

### Daemon mode

Run without arguments to keep the server attached to the terminal. Run with
`-d` to daemonize it. The server creates, binds, and listens on port `9000`
**before** it forks. The child calls `setsid()` and redirects standard input,
output, and error to `/dev/null`; the parent exits.

## Build and try it

Build natively:

```sh
cd server
make
```

The `all` and `default` targets both build `server/aesdsocket`. To build for an
ARM toolchain, pass its compiler prefix:

```sh
make clean
make CROSS_COMPILE=aarch64-none-linux-gnu-
```

To try the server manually, open two terminals. In the first:

```sh
cd server
./aesdsocket
```

In the second, send a newline-terminated line:

```sh
printf 'hello from a client\n' | nc localhost 9000
```

The client should receive the contents saved so far. Send another line in a
new connection; the reply will contain both lines. Stop the foreground server
with Ctrl+C. It should remove `/var/tmp/aesdsocketdata` when it exits.

For daemon mode, start it with `./aesdsocket -d`, run the provided
`assignment-autotest/test/assignment5/sockettest.sh`, then send `SIGTERM` to
the daemon PID. The same cleanup should occur. The course's `./full-test.sh`
also tests daemon mode and the socket responses.

## Useful terms

| Term | Meaning here |
| --- | --- |
| `bind` | Claim a local address and port for a socket. |
| `listen` | Mark a bound TCP socket as ready for connection requests. |
| `accept` | Wait for a client and get a socket for communicating with it. |
| `recv` | Read available bytes from a connected socket. |
| `send` | Write bytes to a connected socket. |
| `SIGINT` / `SIGTERM` | Requests to stop the server cleanly. |
| Daemon | A process that runs in the background without a terminal. |