#pragma once
#ifndef QUERY_H
#define QUERY_H

#include "parser/parser.h"
#include "storage/storage.h"
#include <functional>
#include <string>

using RowCallback = std::function<bool(
    const std::vector<std::string>& col_names,
    const std::vector<std::string>& values
)>;

bool execute(Database &db, const Statement &stmt,
             RowCallback callback, std::string &err);

/* Persistence helpers */
bool save_table(const Database &db, const std::string &table_name, std::string &err);
bool load_all_tables(Database &db, std::string &err);

#endif
