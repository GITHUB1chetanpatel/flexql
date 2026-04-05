#!/usr/bin/env python3
"""
FlexQL Performance Benchmark
Usage: python3 scripts/benchmark.py [host] [port] [rows]
Default: localhost 9000 1000000
"""

import socket
import struct
import time
import sys
import tracemalloc

HOST  = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
PORT  = int(sys.argv[2]) if len(sys.argv) > 2 else 9000
ROWS  = int(sys.argv[3]) if len(sys.argv) > 3 else 1_000_000

# ── Wire protocol helpers ──────────────────────────────────────────

def send_sql(sock, sql: str) -> str:
    data = sql.encode()
    header = struct.pack(">I", len(data))
    sock.sendall(header + data)
    resp = b""
    while True:
        chunk = sock.recv(65536)
        if not chunk:
            break
        resp += chunk
        text = resp.decode(errors="replace")
        if "\nOK\n" in text or text.startswith("OK\n"):
            break
        if "\nERR\t" in text or text.startswith("ERR\t"):
            break
    return resp.decode(errors="replace")

def connect():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.connect((HOST, PORT))
    return s

# ── Benchmark ──────────────────────────────────────────────────────

def main():
    print(f"FlexQL Benchmark | host={HOST} port={PORT} rows={ROWS:,}")
    print("─" * 60)

    sock = connect()

    # Create table
    send_sql(sock, "CREATE TABLE BENCH(ID DECIMAL PRIMARY KEY NOT NULL, VAL VARCHAR NOT NULL);")

    # ── INSERT benchmark ──
    tracemalloc.start()
    t0 = time.perf_counter()

    BATCH = 5000
    for i in range(0, ROWS, BATCH):
        chunk_end = min(i + BATCH, ROWS)
        for j in range(i, chunk_end):
            sql = f"INSERT INTO BENCH VALUES ({j}, 'value_{j}');"
            send_sql(sock, sql)

    t1 = time.perf_counter()
    _, peak_mem = tracemalloc.get_traced_memory()
    tracemalloc.stop()

    insert_time = t1 - t0
    print(f"INSERT {ROWS:,} rows : {insert_time:.3f}s  "
          f"({ROWS/insert_time:,.0f} rows/sec)")
    print(f"Peak memory      : {peak_mem / 1024 / 1024:.1f} MB")

    # ── SELECT benchmark (full table scan) ──
    t2 = time.perf_counter()
    resp = send_sql(sock, "SELECT * FROM BENCH;")
    t3 = time.perf_counter()

    row_count = resp.count("\nROW\t")
    select_time = t3 - t2
    print(f"SELECT * ({row_count:,} rows) : {select_time:.3f}s  "
          f"({row_count/max(select_time,0.001):,.0f} rows/sec)")

    # ── SELECT with WHERE (PK index hit) ──
    t4 = time.perf_counter()
    resp2 = send_sql(sock, f"SELECT * FROM BENCH WHERE ID = {ROWS // 2};")
    t5 = time.perf_counter()
    print(f"SELECT WHERE PK  : {(t5-t4)*1000:.2f} ms")

    sock.close()
    print("─" * 60)
    print("Benchmark complete.")

if __name__ == "__main__":
    main()
