# Persistent Key-Value Store

A command-line key-value database written in C++17. It uses an append-only
`data.db` log and rebuilds its in-memory index by replaying the log at startup.
The primary key-value index uses a vector and linear scans; it does not use
`map` or `unordered_map`.

## Build

```bash
make
```

Or:

```bash
g++ -std=c++17 -Wall -Wextra -Wpedantic -O2 main.cpp -o database
```

## Run

```bash
./database
```

The database reads one command per line from standard input. Use `EXIT` to quit.

## Commands

```text
SET <key> <value>
GET <key>
DEL <key>
EXISTS <key>
MSET <k1> <v1> [k2 v2 ...]
MGET <k1> [k2 ...]
EXPIRE <key> <seconds>
TTL <key>
RANGE <start> <end>
BEGIN
COMMIT
ABORT
HSET <hash> <field> <value>
HGET <hash> <field>
HGETALL <hash>
LPUSH <key> <value>
RPUSH <key> <value>
LRANGE <key> <start> <stop>
INCR <key>
DECR <key>
FLUSHDB
EXIT
```

`SET`, hash values, and list values may contain spaces. `MSET` uses
space-separated single-token keys and values. `MGET` accepts multiple keys.

`RANGE` is inclusive and sorts keys lexicographically. `LRANGE` uses
zero-based inclusive indexes and supports negative indexes (`-1` is the last
element). `TTL` returns `-2` for a missing/expired key and `-1` for a key
without an expiration.

Transactions stage writes in memory. `COMMIT` appends the staged operations to
the log; `ABORT` discards them. An uncommitted transaction is discarded on exit.

## Persistence format

Each log record contains an operation name and hexadecimal-encoded arguments.
This preserves spaces and special characters and makes each record line-safe.
The log is append-only; startup replays records in order, so later writes win.

## Tests

```bash
make test
```

## Notes

This is an educational implementation, not a production database. The in-memory
index is intentionally simple and uses linear scans. For production use, the
log would need stronger crash-consistency guarantees, compaction, checksums,
locking, and more extensive transaction recovery.
