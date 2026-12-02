# PointerPro Animate Service

**PointerPro Animate Service** is a concurrent client–server animation engine written in C11, enabling multiple client processes to collaborate on a shared sprite canvas in real time and render MP4 animations via `libanimate` and FFmpeg.

## System Architecture

- **IPC & Signals**: Bidirectional Linux Named Pipes (`FIFO_C2S_<pid>` and `FIFO_S2C_<pid>`) paired with `SIGUSR1` / `SIGUSR2` handshakes and `epoll` event multiplexing.
- **Concurrency**: Custom POSIX thread pool (`pthread_mutex_t`, `pthread_cond_t`) dispatching client RPC commands across worker threads.
- **Promise State Machine**: Asynchronous promise lifecycle (`PENDING`, `RUNNING`, `EFFECTIVE`, `RESOLVED`) for deferred command execution and barrier synchronization (`barrier_issued`).
- **Rendering**: Integrates with `libanimate` (`COMP2017-P1`) and `ffmpeg` to rasterize ARGB32 BMPv5 sprites on a multi-layered canvas into MP4 video output.
- **Memory & Signal Safety**: Graceful `SIGINT` / `SIGTERM` teardown (`server_shutdown.c`) unlinking FIFOs, joining worker threads, and freeing heap allocations cleanly under Valgrind (`-Wall -Wextra`).

## Key Features

- **Multi-Client Collaboration**: Concurrent `animate_client` sessions authenticating against `users.txt` and editing a shared canvas.
- **Sprite & Layer Management**: Load 32-bit ARGB BMPv5 sprites, position and reorder layers, and coordinate atomic frame updates.
- **Video Generation**: Export animated sequences directly to `.mp4` files.

## Setup & Running

### Build

Running `make` automatically clones and builds `libanimate` if not already present, then compiles `animate_server` and `animate_client`:

```bash
make
```

Targets:

- `make` / `make all` — build `libanimate`, `animate_server`, and `animate_client`
- `make clean` — remove compiled binaries
- `make rm_tmp` — remove binaries, FIFOs, `.dat`, `.log`, and `.mp4` artifacts

### Run

Start the server with a worker thread pool size (reading `users.txt` from the working directory):

```bash
./animate_server <pool_size>
```

Connect one or more clients using the printed `Server PID`:

```bash
./animate_client <server_pid>
```

## Connection & Login

1. The server prints `Server PID: <pid>`.
2. The client sends `SIGUSR1` to the server. The server creates `FIFO_C2S_<client_pid>` and `FIFO_S2C_<client_pid>`, then replies with `SIGUSR2`.
3. The user types `Login <username>`. The server looks the user up in `users.txt` (one `<username> <balance>` per line).

| Case | Server → Client | Client prints |
|---|---|---|
| User exists and balance > 0 | `<balance>` | `Welcome <username>. Your balance is <balance>` |
| User exists and balance ≤ 0 | `Reject BALANCE` | `Reject BALANCE` |
| User not found | `Reject UNAUTHORISED` | `Reject UNAUTHORISED` |
| Any RPC sent before logging in | *(not sent)* | `Not logged in` |

After a rejection, the server waits about 1 second, then closes and deletes both FIFOs.

## Supported Operations (RPC)

Each command is one line: the function name without the `animate_` prefix, then its arguments as decimal values. A command that creates an object returns a `uint64_t` handle (`0` is never a valid handle). The server checks that the client owns each handle, or that it has been shared with them.

The table lists every line the client can print to stdout for each command, and what causes it. Some replies apply to every command, so they are left out of the table:

- **Not logged in:** sending any command below (other than `Login` / `Disconnect`) before logging in prints `Not logged in`. The client prints this itself and does not send the command.
- **`RPC Failed`:** the command name is unknown, or the command has the wrong number of arguments.
- **`Internal error`:** the server could not parse the command line, or ran out of memory.

| Command | Possible stdout output → cause |
|---|---|
| `Login <username>` | `Welcome <username>. Your balance is <balance>` → user is in `users.txt` with balance > 0 (logging in again as the same user prints this again)<br>`Reject BALANCE` → user exists but balance ≤ 0; client exits<br>`Reject UNAUTHORISED` → user not in `users.txt`; client exits<br>`RPC Failed` → the server has no session for this client |
| `create_canvas <height> <width> <bg_color>` | `Success <canvas handle>` → canvas created<br>`Success 0` → libanimate returned NULL (0 = invalid handle)<br>`Value error` → an argument is not a valid unsigned number / colour, or height or width is 0<br>`Internal error` → out of memory while recording the canvas |
| `destroy_canvas <canvas>` | `Success` → canvas, its placements, editor list and barrier list freed<br>`Value error` → handle unparsable or unknown, no access, or another client is still using the canvas |
| `create_sprite <file.bmp>` | `Success <sprite handle>` → sprite loaded<br>`Success 0` → file missing or not a valid ARGB32 BMP (libanimate returned NULL)<br>`Internal error` → out of memory |
| `create_rectangle <width> <height> <color> <filled 0/1>` | `Success <sprite handle>` → sprite created<br>`Success 0` → libanimate returned NULL<br>`Value error` → an argument is invalid<br>`Internal error` → out of memory |
| `create_circle <radius> <color> <filled 0/1>` | `Success <sprite handle>` → sprite created<br>`Success 0` → libanimate returned NULL<br>`Value error` → an argument is invalid<br>`Internal error` → out of memory |
| `destroy_sprite <sprite>` | `Success 0` → sprite destroyed<br>`Success 1` → not destroyed, because placements still use it (the handle stays valid)<br>`Value error` → handle unparsable or unknown, or no access |
| `place_sprite <canvas> <sprite> <x> <y>` | `Success <placement handle>` → sprite placed on the top layer<br>`Success 0` → libanimate returned NULL<br>`Value error` → an argument is invalid, a handle is unknown, or no access to the canvas or sprite<br>`Internal error` → out of memory |
| `placement_up <placement>`<br>`placement_down <placement>`<br>`placement_top <placement>`<br>`placement_bottom <placement>` | `Success` → layer changed (a no-op at the top or bottom layer still prints `Success`)<br>`Value error` → handle unparsable or unknown, or no access |
| `destroy_placement <placement>` | `Success` → placement removed and the sprite's usage count decremented<br>`Value error` → handle unparsable or unknown, or no access |
| `set_animation_params <placement> <vx> <vy> <ax> <ay>` | `Success` → velocity and acceleration set<br>`Value error` → an argument is not a valid signed integer, the handle is unknown, or no access |
| `generate <canvas> <filename> <start> <end> <frame_rate>` | `Success` → `<filename>.dat`, `<filename>.mp4` and `<filename>.log` all written<br>`Data write failed` → `<filename>.dat` could not be opened or written<br>`Movie write failed` → `<filename>.log` could not be opened, or ffmpeg failed or exited with an error<br>`Value error` → an argument is invalid, `frame_rate` is 0, `end < start`, the canvas is unknown, or no access<br>`Internal error` → out of memory, `fork` failed, or the render process hit an internal error |
| `share_canvas <canvas> <username>` | `Success` → access granted (see below), or `<username>` already had access, or you named yourself and already have access<br>`Value error` → canvas unparsable or unknown; you named yourself without access; `<username>` does not exist or is not logged in; or neither you nor `<username>` has access<br>`Internal error` → out of memory |
| `barrier <canvas>` | `Success` → printed once every connected client with access has issued `barrier` (until then, this client's later replies are held back)<br>`Value error` → canvas unparsable or unknown, or no access<br>`Internal error` → out of memory |
| `Disconnect` | *(nothing)*: the client sends the command and exits. The server removes this client's pending barriers, closes and deletes its FIFOs, and frees resources only this client used. If a client exits without sending `Disconnect`, the server notices and does the same cleanup. |

**`share_canvas`:** if you have access to the canvas, this command gives `<username>` access. If you don't, it gives you access, but only if `<username>` already has it. Either way, `<username>` must be logged in.

`set_animation_function`, `frame_size_bytes` and `generate_frame` cannot be called over RPC; sending them prints `RPC Failed`.

Clients can send several commands without waiting for replies. The server runs them in parallel where it can, but always sends each client its replies in the order the commands arrived.

## Responses & Errors

| Cause | Server → Client | Client prints |
|---|---|---|
| Success | `0` | `Success` |
| Success with a return value | `0 <value>` | `Success <value>` |
| Command not recognised or malformed | `-1` | `RPC Failed` |
| Invalid parameter (bad handle, out of range, no access) | `-2` | `Value error` |
| Other server error (e.g. out of memory) | `-3` | `Internal error` |

`generate` uses its own replies:

| Cause | Server → Client | Client prints |
|---|---|---|
| Success | `0 0 0` | `Success` |
| Writing `<filename>.dat` failed | `0 -1` | `Data write failed` |
| Writing `<filename>.mp4` or `<filename>.log` failed | `0 0 -1` | `Movie write failed` |
| RPC / value / internal error | `-1` / `-2` / `-3` | `RPC Failed` / `Value error` / `Internal error` |
