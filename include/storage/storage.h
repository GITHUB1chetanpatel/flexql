#pragma once
#ifndef STORAGE_H
#define STORAGE_H

#include <string>
#include <vector>
#include <unordered_map>
#include <ctime>

enum class ColType { DECIMAL, VARCHAR };

ColType     coltype_from_string(const std::string &s);
std::string coltype_to_string(ColType t);

struct ColDef {
    std::string name;
    ColType     type;
    bool        not_null    = false;
    bool        primary_key = false;
};

using CellValue = std::string;

struct Row {
    std::vector<CellValue> cells;
    time_t                 expires_at = 0;
};

struct Table {
    std::string         name;
    std::vector<ColDef> schema;
    std::vector<Row>    rows;
    std::unordered_map<std::string, std::size_t> pk_index;
    int pk_col = -1;

    int  col_index(const std::string &col_name) const;
    bool validate_row(const std::vector<CellValue> &cells, std::string &err) const;
};

struct Database {
    std::unordered_map<std::string, Table> tables;
    std::string data_dir = "./data/tables";   /* persistent storage path */
};

#endif
