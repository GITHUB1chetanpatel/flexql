# FlexQL

A simplified SQL-like database driver implementing a client-server architecture in C++17.

## Quick Start

```bash
# 1. Build
make

# 2. Start server (Terminal 1)
./bin/flexql-server 9000

# 3. Start client (Terminal 2)
./bin/flexql-client 127.0.0.1 9000
```

## File Structure

```
flexql/
├── Makefile
├── README.md
├── DESIGN.md
├── bin/                        ← compiled binaries go here
├── scripts/
│   └── benchmark.py            ← performance benchmark
├── include/
│   ├── common/
│   │   ├── flexql.h            ← PUBLIC API (the 4 required functions)
│   │   └── protocol.h          ← wire protocol constants
│   ├── storage/storage.h
│   ├── parser/parser.h
│   ├── query/query.h
│   ├── cache/cache.h
│   └── network/
│       ├── server_net.h
│       └── client_net.h
└── src/
    ├── client/
    │   ├── client.cpp           ← flexql_open/close/exec/free implementation
    │   └── client_main.cpp      ← REPL entry point
    ├── server/
    │   └── server_main.cpp      ← server entry point
    ├── network/
    │   ├── server_net.cpp
    │   └── client_net.cpp
    ├── parser/parser.cpp
    ├── query/query.cpp
    ├── storage/storage.cpp
    └── cache/cache.cpp
```

## Supported SQL

```sql
CREATE TABLE t (id DECIMAL PRIMARY KEY NOT NULL, name VARCHAR NOT NULL);
INSERT INTO t VALUES (1, 'Alice');
INSERT INTO t VALUES (2, 'Bob') EXPIRES 3600;   -- expires in 1 hour
SELECT * FROM t;
SELECT id, name FROM t;
SELECT * FROM t WHERE id = 1;
SELECT * FROM t INNER JOIN t2 ON t.id = t2.tid;
```

## Benchmark

```bash
# Start server first, then:
python3 scripts/benchmark.py 127.0.0.1 9000 1000000
```
