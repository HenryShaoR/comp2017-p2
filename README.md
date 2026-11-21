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
