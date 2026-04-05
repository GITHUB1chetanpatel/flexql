/*
 * query.cpp – Executor v2
 * New features: DELETE, ORDER BY, >=/<=/>/< operators, multi-row INSERT,
 * column existence validation for SELECT, INNER JOIN as CROSS JOIN.
 * Persistence: every INSERT appends to disk; DELETE rewrites data file.
 */

#include "query/query.h"
#include "storage/storage.h"
#include "parser/parser.h"
#include <ctime>
#include <algorithm>
#include <stdexcept>
#include <cmath>

/* ── external persistence helpers (defined in storage.cpp) ──────── */
bool save_schema(const std::string &dir, const Table &tbl, std::string &err);
bool append_row_to_disk(const std::string &dir, const std::string &tbl_name,
                        const Row &row, std::string &err);
bool rewrite_data_file(const std::string &dir, const std::string &tbl_name,
                       const std::vector<Row> &rows, std::string &err);

/* ── helpers ─────────────────────────────────────────────────────── */

static bool row_expired(const Row &r){
    if(r.expires_at==0)return false;
    return std::time(nullptr)>=r.expires_at;
}

/* Compare two cell values using the given operator.
   Tries numeric comparison first, falls back to string. */
static bool compare_vals(const std::string &a, const std::string &op,
                          const std::string &b){
    /* try numeric */
    try{
        double da=std::stod(a), db=std::stod(b);
        if(op=="=")  return da==db;
        if(op==">")  return da> db;
        if(op=="<")  return da< db;
        if(op==">=") return da>=db;
        if(op=="<=") return da<=db;
    }catch(...){}
    /* string comparison */
    if(op=="=")  return a==b;
    if(op==">")  return a> b;
    if(op=="<")  return a< b;
    if(op==">=") return a>=b;
    if(op=="<=") return a<=b;
    return false;
}

static bool row_matches(const Table &tbl, const Row &row, const WhereClause &w){
    if(!w.present)return true;
    int ci=tbl.col_index(w.col);
    if(ci<0)return false;
    return compare_vals(row.cells[(std::size_t)ci],w.op,w.val);
}

static void collect_row(const Table &tbl, const Row &row,
                         const std::vector<std::string> &want,
                         bool all,
                         std::vector<std::string> &names_out,
                         std::vector<std::string> &vals_out){
    if(all||want.empty()){
        for(std::size_t i=0;i<tbl.schema.size();++i){
            names_out.push_back(tbl.schema[i].name);
            vals_out .push_back(row.cells[i]);
        }
    }else{
        for(const auto &cn:want){
            int ci=tbl.col_index(cn);
            names_out.push_back(cn);
            vals_out .push_back(ci>=0?row.cells[(std::size_t)ci]:"");
        }
    }
}

/* ── CREATE TABLE ────────────────────────────────────────────────── */
static bool exec_create(Database &db, const Statement &s, std::string &err){
    if(db.tables.count(s.table_name)){
        if(s.if_not_exists)return true;
        err="Table '"+s.table_name+"' already exists";return false;
    }
    Table tbl; tbl.name=s.table_name;
    for(const auto &cd:s.col_defs){
        ColDef def;
        def.name=cd.col_name;
        def.type=coltype_from_string(cd.type_str);
        def.not_null=cd.not_null;
        def.primary_key=cd.primary_key;
        if(def.primary_key)tbl.pk_col=(int)tbl.schema.size();
        tbl.schema.push_back(def);
    }
    /* persist schema */
    if(!save_schema(db.data_dir,tbl,err))return false;
    db.tables[s.table_name]=std::move(tbl);
    return true;
}

/* ── INSERT (multi-row) ──────────────────────────────────────────── */
static bool exec_insert(Database &db, const Statement &s, std::string &err){
    auto it=db.tables.find(s.table_name);
    if(it==db.tables.end()){err="Table '"+s.table_name+"' does not exist";return false;}
    Table &tbl=it->second;

    for(const auto &cells:s.value_rows){
        Row row; row.cells=cells;
        if(!tbl.validate_row(row.cells,err))return false;
        if(s.expires_seconds>0)row.expires_at=std::time(nullptr)+s.expires_seconds;

        if(tbl.pk_col>=0){
            const std::string &pk=row.cells[(std::size_t)tbl.pk_col];
            if(tbl.pk_index.count(pk)){err="Duplicate primary key: "+pk;return false;}
            tbl.pk_index[pk]=tbl.rows.size();
        }
        /* write to disk immediately */
        if(!append_row_to_disk(db.data_dir,tbl.name,row,err))return false;
        tbl.rows.push_back(std::move(row));
    }
    return true;
}

/* ── DELETE ──────────────────────────────────────────────────────── */
static bool exec_delete(Database &db, const Statement &s, std::string &err){
    auto it=db.tables.find(s.table_name);
    if(it==db.tables.end()){err="Table '"+s.table_name+"' does not exist";return false;}
    Table &tbl=it->second;

    /* filter rows */
    std::vector<Row> kept;
    for(auto &row:tbl.rows){
        if(row_expired(row))continue;
        if(s.where.present&&row_matches(tbl,row,s.where))continue; /* delete this row */
        if(!s.where.present)continue; /* DELETE without WHERE = delete all */
        kept.push_back(row);
    }
    tbl.rows=std::move(kept);

    /* rebuild pk_index */
    tbl.pk_index.clear();
    for(std::size_t i=0;i<tbl.rows.size();++i)
        if(tbl.pk_col>=0)
            tbl.pk_index[tbl.rows[i].cells[(std::size_t)tbl.pk_col]]=i;

    /* rewrite data file */
    return rewrite_data_file(db.data_dir,tbl.name,tbl.rows,err);
}

/* ── SELECT helpers ──────────────────────────────────────────────── */

/* Validate that all requested columns exist in the table */
static bool validate_select_cols(const Table &tbl,
                                  const std::vector<std::string> &cols,
                                  std::string &err){
    for(const auto &c:cols){
        if(tbl.col_index(c)<0){
            err="Column '"+c+"' does not exist in table '"+tbl.name+"'";
            return false;
        }
    }
    return true;
}

/* Apply ORDER BY to a result set */
static void apply_order(std::vector<std::pair<std::vector<std::string>,
                                              std::vector<std::string>>> &results,
                         const OrderBy &ob,
                         const std::vector<std::string> &col_names){
    if(!ob.present)return;
    /* find column index in col_names */
    int ci=-1;
    for(std::size_t i=0;i<col_names.size();++i){
        /* match full name or short name after '.' */
        std::string cn=col_names[i];
        auto dot=cn.rfind('.');
        std::string short_cn=(dot!=std::string::npos)?cn.substr(dot+1):cn;
        if(cn==ob.col||short_cn==ob.col){ci=(int)i;break;}
    }
    if(ci<0)return;

    std::stable_sort(results.begin(),results.end(),
        [&](const auto &a, const auto &b){
            const std::string &va=a.second[(std::size_t)ci];
            const std::string &vb=b.second[(std::size_t)ci];
            bool less_than;
            try{
                double da=std::stod(va),db2=std::stod(vb);
                less_than=(da<db2);
            }catch(...){less_than=(va<vb);}
            return ob.desc?!less_than:less_than;
        });
}

/* ── SELECT simple ───────────────────────────────────────────────── */
static bool exec_select_simple(Database &db, const Statement &s,
                                RowCallback cb, std::string &err){
    auto it=db.tables.find(s.table_name);
    if(it==db.tables.end()){err="Table '"+s.table_name+"' does not exist";return false;}
    const Table &tbl=it->second;

    if(!s.select_all&&!s.select_cols.empty())
        if(!validate_select_cols(tbl,s.select_cols,err))return false;

    /* Build full schema col names for ORDER BY lookup */
    std::vector<std::string> full_names;
    for(const auto &cd:tbl.schema) full_names.push_back(cd.name);

    /* Collect results — store both projected row AND full row for sorting */
    struct ResultRow {
        std::vector<std::string> proj_names;
        std::vector<std::string> proj_vals;
        std::vector<std::string> full_vals;   /* all columns, for ORDER BY */
    };
    std::vector<ResultRow> results;

    bool fast_pk = s.where.present && s.where.op=="=" &&
                   tbl.pk_col>=0 &&
                   tbl.schema[(std::size_t)tbl.pk_col].name==s.where.col;

    auto visit=[&](const Row &row)->bool{
        if(row_expired(row))return true;
        if(!row_matches(tbl,row,s.where))return true;
        ResultRow rr;
        collect_row(tbl,row,s.select_cols,s.select_all,rr.proj_names,rr.proj_vals);
        rr.full_vals=row.cells;
        results.push_back(std::move(rr));
        return true;
    };

    if(fast_pk){
        auto pit=tbl.pk_index.find(s.where.val);
        if(pit!=tbl.pk_index.end())visit(tbl.rows[pit->second]);
    }else{
        for(const auto &row:tbl.rows)if(!visit(row))break;
    }

    /* ORDER BY — find sort col index in full schema */
    if(s.order_by.present && !results.empty()){
        int sort_ci = -1;
        for(std::size_t i=0;i<full_names.size();++i){
            if(full_names[i]==s.order_by.col){sort_ci=(int)i;break;}
        }
        if(sort_ci>=0){
            std::stable_sort(results.begin(),results.end(),
                [&](const ResultRow &a,const ResultRow &b){
                    const std::string &va=a.full_vals[(std::size_t)sort_ci];
                    const std::string &vb=b.full_vals[(std::size_t)sort_ci];
                    bool lt;
                    try{double da=std::stod(va),db2=std::stod(vb);lt=(da<db2);}
                    catch(...){lt=(va<vb);}
                    return s.order_by.desc?!lt:lt;
                });
        }
    }

    for(auto &r:results)if(cb&&!cb(r.proj_names,r.proj_vals))break;
    return true;
}

/* ── SELECT INNER JOIN (implemented as CROSS JOIN + filter) ─────── */
static bool exec_select_join(Database &db, const Statement &s,
                              RowCallback cb, std::string &err){
    auto itA=db.tables.find(s.table_name);
    auto itB=db.tables.find(s.join.right_table);
    if(itA==db.tables.end()){err="Table '"+s.table_name+"' does not exist";return false;}
    if(itB==db.tables.end()){err="Table '"+s.join.right_table+"' does not exist";return false;}
    const Table &tA=itA->second, &tB=itB->second;

    /* Resolve join columns (strip table prefix) */
    auto strip=[](const std::string &s)->std::string{
        auto d=s.rfind('.'); return d!=std::string::npos?s.substr(d+1):s;
    };
    std::string col_a=strip(s.join.left_col);
    std::string col_b=strip(s.join.right_col);
    int ci_a=tA.col_index(col_a), ci_b=tB.col_index(col_b);
    if(ci_a<0){err="JOIN col '"+col_a+"' not in "+tA.name;return false;}
    if(ci_b<0){err="JOIN col '"+col_b+"' not in "+tB.name;return false;}

    /* Build combined col names */
    std::vector<std::string> all_names;
    for(const auto &cd:tA.schema)all_names.push_back(tA.name+"."+cd.name);
    for(const auto &cd:tB.schema)all_names.push_back(tB.name+"."+cd.name);

    std::vector<std::pair<std::vector<std::string>,std::vector<std::string>>> results;
    std::vector<std::vector<std::string>> results_merged; /* full merged rows for ORDER BY */

    for(const auto &rA:tA.rows){
        if(row_expired(rA))continue;
        for(const auto &rB:tB.rows){
            if(row_expired(rB))continue;
            /* ON condition */
            if(!compare_vals(rA.cells[(std::size_t)ci_a],s.join.op,
                             rB.cells[(std::size_t)ci_b]))continue;

            std::vector<std::string> merged;
            merged.insert(merged.end(),rA.cells.begin(),rA.cells.end());
            merged.insert(merged.end(),rB.cells.begin(),rB.cells.end());

            /* WHERE on merged row */
            if(s.where.present){
                bool sat=false;
                for(std::size_t i=0;i<all_names.size();++i){
                    std::string sn=strip(all_names[i]);
                    if(all_names[i]==s.where.col||sn==s.where.col){
                        if(compare_vals(merged[i],s.where.op,s.where.val)){sat=true;break;}
                        else{sat=false;break;}
                    }
                }
                if(!sat)continue;
            }

            /* Projection */
            std::vector<std::string> out_n,out_v;
            if(s.select_all||s.select_cols.empty()){
                out_n=all_names; out_v=merged;
            }else{
                for(const auto &sc:s.select_cols){
                    bool found=false;
                    for(std::size_t i=0;i<all_names.size();++i){
                        std::string sn=strip(all_names[i]);
                        if(all_names[i]==sc||sn==sc){
                            out_n.push_back(all_names[i]);
                            out_v.push_back(merged[i]);
                            found=true; break;
                        }
                    }
                    if(!found){out_n.push_back(sc);out_v.push_back("");}
                }
            }
            results.push_back({out_n,out_v});
            results_merged.push_back(merged); /* full row kept for ORDER BY */
        }
    }

    /* ORDER BY — sort using full merged values (not projected) */
    if(s.order_by.present && !results.empty()){
        int sort_ci = -1;
        for(std::size_t i=0;i<all_names.size();++i){
            std::string sn=strip(all_names[i]);
            if(all_names[i]==s.order_by.col||sn==s.order_by.col){
                sort_ci=(int)i; break;
            }
        }
        if(sort_ci>=0){
            /* Build index array and sort by it */
            std::vector<std::size_t> idx(results.size());
            for(std::size_t i=0;i<idx.size();++i)idx[i]=i;
            std::stable_sort(idx.begin(),idx.end(),
                [&](std::size_t a,std::size_t b){
                    const std::string &va=results_merged[a][(std::size_t)sort_ci];
                    const std::string &vb=results_merged[b][(std::size_t)sort_ci];
                    bool lt;
                    try{double da=std::stod(va),db2=std::stod(vb);lt=(da<db2);}
                    catch(...){lt=(va<vb);}
                    return s.order_by.desc?!lt:lt;
                });
            decltype(results) sorted_r; decltype(results_merged) sorted_m;
            for(auto i:idx){sorted_r.push_back(results[i]);sorted_m.push_back(results_merged[i]);}
            results=std::move(sorted_r);
            results_merged=std::move(sorted_m);
        }
    }

    for(auto &r:results)if(cb&&!cb(r.first,r.second))break;
    return true;
}

/* ── Public entry point ──────────────────────────────────────────── */
bool execute(Database &db, const Statement &s, RowCallback cb, std::string &err){
    switch(s.type){
        case StmtType::CREATE_TABLE: return exec_create(db,s,err);
        case StmtType::INSERT:       return exec_insert(db,s,err);
        case StmtType::DELETE:       return exec_delete(db,s,err);
        case StmtType::SELECT:
            return s.join.present?exec_select_join(db,s,cb,err)
                                 :exec_select_simple(db,s,cb,err);
        default: err="Unsupported statement"; return false;
    }
}

/* save_table shim (called from query.h interface) */
bool save_table(const Database &db, const std::string &table_name, std::string &err){
    auto it=db.tables.find(table_name);
    if(it==db.tables.end()){err="Table not found: "+table_name;return false;}
    return rewrite_data_file(db.data_dir,table_name,it->second.rows,err);
}
