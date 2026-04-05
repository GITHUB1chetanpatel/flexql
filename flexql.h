#pragma once
#ifndef FLEXQL_H
#define FLEXQL_H

#ifdef __cplusplus
extern "C" {
#endif

/* ─── Error codes ─────────────────────────────────────────────── */
#define FLEXQL_OK    0
#define FLEXQL_ERROR 1

/* ─── Opaque database handle ──────────────────────────────────── */
typedef struct FlexQL FlexQL;

/* ─── Callback prototype ──────────────────────────────────────── */
/*
 * int callback(void *data, int columnCount,
 *              char **values, char **columnNames);
 *  Returns 0 to continue, 1 to abort.
 */
typedef int (*flexql_callback)(void*, int, char**, char**);

/* ─── Public API ──────────────────────────────────────────────── */

/**
 * flexql_open  – Connect to FlexQL server.
 * @host   Hostname or IP ("127.0.0.1", "localhost", …)
 * @port   Port number (e.g. 9000)
 * @db     Out-param: initialised handle on success
 * @return FLEXQL_OK or FLEXQL_ERROR
 */
int flexql_open(const char *host, int port, FlexQL **db);

/**
 * flexql_close – Close connection and free all resources.
 * @db     Handle obtained from flexql_open
 * @return FLEXQL_OK or FLEXQL_ERROR
 */
int flexql_close(FlexQL *db);

/**
 * flexql_exec  – Execute an SQL statement.
 * @db       Open connection handle
 * @sql      Null-terminated SQL string
 * @callback Invoked once per result row (may be NULL)
 * @arg      Forwarded verbatim as first arg to callback
 * @errmsg   *errmsg is set to a malloc'd error string on failure
 * @return   FLEXQL_OK or FLEXQL_ERROR
 */
int flexql_exec(
    FlexQL           *db,
    const char       *sql,
    flexql_callback   callback,
    void             *arg,
    char            **errmsg
);

/**
 * flexql_free – Free memory allocated by the FlexQL API.
 * @ptr  Pointer returned by the API (e.g. *errmsg)
 */
void flexql_free(void *ptr);

#ifdef __cplusplus
}
#endif

#endif /* FLEXQL_H */
