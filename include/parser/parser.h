#pragma once
#ifndef PARSER_H
#define PARSER_H

#include <string>
#include <vector>

enum class StmtType { CREATE_TABLE, INSERT, SELECT, DELETE, UNKNOWN };

struct ParsedColDef {
    std::string col_name;
    std::string type_str;
    bool        not_null    = false;
    bool        primary_key = false;
};

struct WhereClause {
    bool        present = false;
    std::string col;
    std::string op;   /* =, >, <, >=, <= */
    std::string val;
};

struct OrderBy {
    bool        present = false;
    std::string col;
    bool        desc    = false;
};

struct JoinClause {
    bool        present = false;
    std::string right_table;
    std::string left_col;
    std::string right_col;
    std::string op = "=";
};

struct Statement {
    StmtType type = StmtType::UNKNOWN;

    /* CREATE TABLE */
    std::string               table_name;
    std::vector<ParsedColDef> col_defs;
    bool                      if_not_exists = false;

    /* INSERT – multi-row */
    std::vector<std::vector<std::string>> value_rows;
    long long                             expires_seconds = 0;

    /* SELECT / DELETE */
    std::vector<std::string> select_cols;
    bool                     select_all = false;
    JoinClause               join;
    WhereClause              where;
    OrderBy                  order_by;
};

bool parse_sql(const std::string &sql, Statement &out, std::string &err);
std::string trim(const std::string &s);
std::string to_upper(std::string s);
std::vector<std::string> split_csv(const std::string &s);

#endif
