# Epoll High-Performance Web Server

A lightweight, high-concurrency web server built from scratch using Linux Epoll ET mode, thread pool, and HTTP/1.1 protocol.

## Architecture

```
┌─────────────────────────────────────────────────────┐
│                   Main Thread                        │
│              (Epoll Event Loop)                      │
│   - Listen socket accept()                          │
│   - Epoll ET I/O multiplexing                      │
│   - Task dispatch to thread pool                   │
└──────────────────┬──────────────────────────────────┘
                   │
         ┌─────────▼─────────┐
         │   Thread Pool     │
         │  (N worker threads)│
         │  - Request handle │
         │  - Static file    │
         │  - JSON API       │
         └───────────────────┘
```

## Features

- **Epoll ET mode** — edge-triggered, non-blocking I/O for maximum throughput
- **Thread pool** — pre-created threads avoid per-request fork overhead
- **HTTP/1.1** — keep-alive, GET/POST, Content-Type auto-detection
- **Static file serving** — MIME types auto-detected from file extension
- **JSON REST API** — `/api/status`, `/api/health`
- **Logging system** — rotating log with level filtering
- **Signal handling** — graceful shutdown on SIGINT/SIGTERM

## Build

```bash
make clean && make
```

## Run

```bash
# Default (port 8080, www/, 4 threads)
./bin/server

# Custom port
./bin/server -p 9000

# Custom web root
./bin/server -w /var/www/html

# Custom thread count
./bin/server -t 8

# Help
./bin/server -h
```

## Project Structure

```
epoll-web-server/
├── Makefile
├── README.md
├── include/
│   ├── epoll_server.h
│   ├── http_parser.h
│   ├── log.h
│   ├── threadpool.h
│   └── util.h
├── src/
│   ├── main.c          # Entry point & signal handling
│   ├── epoll_server.c # Core event loop
│   ├── http_parser.c  # HTTP protocol parser
│   ├── threadpool.c   # Thread pool implementation
│   ├── log.c          # Logging system
│   └── util.c         # Utility functions
├── www/               # Web root directory
│   ├── index.html
│   └── (your static files)
├── log/               # Log output directory
└── bin/               # Compiled binary output
```

## API Endpoints

| Endpoint       | Method | Description           |
|----------------|--------|-----------------------|
| `/`            | GET    | Serve index.html     |
| `/*.html`      | GET    | Serve HTML files     |
| `/*.css`       | GET    | Serve CSS files      |
| `/*.js`        | GET    | Serve JS files       |
| `/*.json`      | GET    | Serve JSON files     |
| `/api/status`  | GET    | Server status JSON   |
| `/api/health`  | GET    | Health check JSON    |

## Testing

```bash
# Start server in one terminal
./bin/server

# In another terminal, test with curl
curl http://localhost:8080/
curl http://localhost:8080/api/status
curl http://localhost:8080/api/health
```

## Performance Tuning

| Parameter       | Default | Recommendation                        |
|-----------------|---------|---------------------------------------|
| `MAX_EVENTS`    | 1024    | Scale with expected concurrent clients |
| `BUF_SIZE`      | 8192    | Increase for large file transfers     |
| `thread_num`    | 4       | Match CPU core count for CPU-bound     |
| `listen backlog`| 128     | Increase for high burst connections    |

## License

MIT
