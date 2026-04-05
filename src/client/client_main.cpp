/*
 * client_main.cpp – FlexQL interactive terminal (REPL).
 *
 * Usage: ./flexql-client <host> <port>
 *        Example: ./flexql-client 127.0.0.1 9000
 *
 * Commands:
 *   Any SQL statement (terminated with ';' or multi-line until ';')
 *   .exit   – Close connection and quit
 *   .help   – Print usage help
 */

#include "common/flexql.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <iostream>

/* ─── Default callback: prints each row ──────────────────────── */

static int print_row(void * /*data*/, int col_count,
                     char **values, char **col_names) {
    for (int i = 0; i < col_count; ++i) {
        printf("%s = %s\n",
               col_names[i],
               values[i] ? values[i] : "NULL");
    }
    printf("\n");
    return 0;   /* continue */
}

/* ─── REPL ────────────────────────────────────────────────────── */

static void repl(FlexQL *db) {
    std::string buf;
    while (true) {
        /* Prompt */
        if (buf.empty()) printf("flexql> ");
        else             printf("     -> ");
        fflush(stdout);

        std::string line;
        if (!std::getline(std::cin, line)) {
            /* EOF (Ctrl-D) */
            printf("\n");
            break;
        }

        /* Meta-commands */
        if (line == ".exit" || line == ".quit") {
            printf("Connection closed\n");
            break;
        }
        if (line == ".help") {
            printf("Commands:\n"
                   "  <SQL>;   – Execute an SQL statement\n"
                   "  .exit    – Close connection\n"
                   "  .tables  – List all tables\n");
            continue;
        }
        if (line == ".tables") {
            line = "SELECT * FROM __TABLES__;";   /* server will error gracefully */
        }

        buf += line;
        buf += ' ';

        /* Execute only once we see a ';' */
        auto semi = buf.find(';');
        if (semi == std::string::npos) continue;

        std::string sql = buf.substr(0, semi + 1);
        buf.clear();

        char *errmsg = nullptr;
        int rc = flexql_exec(db, sql.c_str(), print_row, nullptr, &errmsg);
        if (rc != FLEXQL_OK) {
            fprintf(stderr, "Error: %s\n", errmsg ? errmsg : "(unknown)");
            flexql_free(errmsg);
        }
    }
}

/* ─── main ────────────────────────────────────────────────────── */

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <host> <port>\n", argv[0]);
        return 1;
    }

    const char *host = argv[1];
    int         port = std::atoi(argv[2]);

    FlexQL *db = nullptr;
    int rc = flexql_open(host, port, &db);
    if (rc != FLEXQL_OK) {
        fprintf(stderr, "Cannot connect to FlexQL server at %s:%d\n", host, port);
        return 1;
    }

    printf("Connected to FlexQL server\n");
    repl(db);
    flexql_close(db);
    return 0;
}
