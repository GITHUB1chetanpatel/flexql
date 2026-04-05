/*
 * storage.cpp – Row-major in-memory store with disk persistence.
 *
 * Persistence design:
 *   Each table is saved as a binary file under data_dir/:
 *     <table>.schema  – schema definition (text, one col per line)
 *     <table>.data    – binary packed rows for fast I/O
 *
 *   On INSERT the row is appended to the .data file immediately
 *   (write-through), so the server is fault-tolerant.
 *   On startup all table files are loaded into memory.
 *
 *   Format of .schema:
 *     LINE 0: table_name
 *     LINE 1+: col_name|type|not_null|primary_key|pk_col_index
 *
 *   Format of .data:
 *     [uint32_t row_count]
 *     per row: [uint32_t cell_count][time_t expires_at]
 *              per cell: [uint32_t len][bytes]
 */

#include "storage/storage.h"
#include <algorithm>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>
#include <cstdint>

/* ── ColType helpers ────────────────────────────────────────────── */

ColType coltype_from_string(const std::string &s) {
    std::string u=s;
    std::transform(u.begin(),u.end(),u.begin(),::toupper);
    /* strip size specifier if present */
    auto p=u.find('('); if(p!=std::string::npos)u=u.substr(0,p);
    if(u=="DECIMAL"||u=="INT")return ColType::DECIMAL;
    return ColType::VARCHAR;
}
std::string coltype_to_string(ColType t){
    return (t==ColType::DECIMAL)?"DECIMAL":"VARCHAR";
}

/* ── Table helpers ──────────────────────────────────────────────── */

int Table::col_index(const std::string &n) const {
    for(std::size_t i=0;i<schema.size();++i)
        if(schema[i].name==n)return (int)i;
    return -1;
}

bool Table::validate_row(const std::vector<CellValue> &cells, std::string &err) const {
    if(cells.size()!=schema.size()){
        err="Column count mismatch: expected "+std::to_string(schema.size())+
            ", got "+std::to_string(cells.size());
        return false;
    }
    for(std::size_t i=0;i<schema.size();++i){
        const auto &def=schema[i]; const auto &val=cells[i];
        if(def.not_null&&val.empty()){err="Column '"+def.name+"' cannot be NULL";return false;}
        if(def.type==ColType::DECIMAL&&!val.empty()){
            try{
                std::size_t pos;
                std::stod(val,&pos);
                if(pos!=val.size())throw std::invalid_argument("");
            }catch(...){err="Column '"+def.name+"' expects DECIMAL, got: '"+val+"'";return false;}
        }
    }
    return true;
}

/* ── Directory creation ─────────────────────────────────────────── */
static void ensure_dir(const std::string &path) {
    /* create directory recursively (simple single-level) */
    mkdir(path.c_str(), 0755);
}

/* ── Schema file I/O ────────────────────────────────────────────── */
static std::string schema_path(const std::string &dir, const std::string &tbl){
    return dir+"/"+tbl+".schema";
}
static std::string data_path(const std::string &dir, const std::string &tbl){
    return dir+"/"+tbl+".data";
}

bool save_schema(const std::string &dir, const Table &tbl, std::string &err){
    ensure_dir(dir);
    std::ofstream f(schema_path(dir,tbl.name));
    if(!f){err="Cannot write schema for "+tbl.name+": "+strerror(errno);return false;}
    f<<tbl.name<<"\n";
    f<<tbl.pk_col<<"\n";
    for(const auto &cd:tbl.schema){
        f<<cd.name<<"|"<<coltype_to_string(cd.type)<<"|"
          <<cd.not_null<<"|"<<cd.primary_key<<"\n";
    }
    return true;
}

bool load_schema(const std::string &dir, const std::string &name,
                 Table &tbl, std::string &err){
    std::ifstream f(schema_path(dir,name));
    if(!f){err="Cannot read schema for "+name;return false;}
    std::string line;
    std::getline(f,tbl.name);
    std::getline(f,line); tbl.pk_col=std::stoi(line);
    while(std::getline(f,line)){
        if(line.empty())continue;
        std::istringstream ss(line);
        std::string tok;
        ColDef cd;
        std::getline(ss,tok,'|'); cd.name=tok;
        std::getline(ss,tok,'|'); cd.type=coltype_from_string(tok);
        std::getline(ss,tok,'|'); cd.not_null=(tok=="1");
        std::getline(ss,tok,'|'); cd.primary_key=(tok=="1");
        tbl.schema.push_back(cd);
    }
    return true;
}

/* ── Data file: append one row ──────────────────────────────────── */
bool append_row_to_disk(const std::string &dir,
                        const std::string &tbl_name,
                        const Row &row, std::string &err){
    ensure_dir(dir);
    std::ofstream f(data_path(dir,tbl_name),
                    std::ios::binary|std::ios::app);
    if(!f){err="Cannot write data for "+tbl_name;return false;}

    uint32_t n=(uint32_t)row.cells.size();
    f.write(reinterpret_cast<const char*>(&n),4);
    f.write(reinterpret_cast<const char*>(&row.expires_at),sizeof(time_t));
    for(const auto &cell:row.cells){
        uint32_t len=(uint32_t)cell.size();
        f.write(reinterpret_cast<const char*>(&len),4);
        f.write(cell.data(),(std::streamsize)len);
    }
    return true;
}

/* ── Rewrite entire data file (used after DELETE) ───────────────── */
bool rewrite_data_file(const std::string &dir,
                       const std::string &tbl_name,
                       const std::vector<Row> &rows,
                       std::string &err){
    ensure_dir(dir);
    std::ofstream f(data_path(dir,tbl_name),
                    std::ios::binary|std::ios::trunc);
    if(!f){err="Cannot rewrite data for "+tbl_name;return false;}
    for(const auto &row:rows){
        uint32_t n=(uint32_t)row.cells.size();
        f.write(reinterpret_cast<const char*>(&n),4);
        f.write(reinterpret_cast<const char*>(&row.expires_at),sizeof(time_t));
        for(const auto &cell:row.cells){
            uint32_t len=(uint32_t)cell.size();
            f.write(reinterpret_cast<const char*>(&len),4);
            f.write(cell.data(),(std::streamsize)len);
        }
    }
    return true;
}

/* ── Load all rows from data file ───────────────────────────────── */
bool load_data(const std::string &dir, Table &tbl, std::string &err){
    std::ifstream f(data_path(dir,tbl.name),std::ios::binary);
    if(!f) return true; /* no data file yet = empty table, OK */

    while(f.peek()!=EOF){
        Row row;
        uint32_t n=0;
        if(!f.read(reinterpret_cast<char*>(&n),4))break;
        f.read(reinterpret_cast<char*>(&row.expires_at),sizeof(time_t));
        row.cells.resize(n);
        for(uint32_t i=0;i<n;++i){
            uint32_t len=0;
            if(!f.read(reinterpret_cast<char*>(&len),4))goto done;
            row.cells[i].resize(len);
            if(len>0)f.read(&row.cells[i][0],(std::streamsize)len);
        }
        /* rebuild pk_index */
        if(tbl.pk_col>=0&&(std::size_t)tbl.pk_col<row.cells.size())
            tbl.pk_index[row.cells[(std::size_t)tbl.pk_col]]=tbl.rows.size();
        tbl.rows.push_back(std::move(row));
    }
    done:
    return true;
}

/* ── Load all tables from disk ──────────────────────────────────── */
#include <dirent.h>
bool load_all_tables(Database &db, std::string &err){
    ensure_dir(db.data_dir);
    DIR *d=opendir(db.data_dir.c_str());
    if(!d) return true; /* empty dir is fine */
    struct dirent *entry;
    while((entry=readdir(d))!=nullptr){
        std::string fname=entry->d_name;
        if(fname.size()<7) continue;
        if(fname.substr(fname.size()-7)!=".schema") continue;
        std::string tbl_name=fname.substr(0,fname.size()-7);
        Table tbl;
        if(!load_schema(db.data_dir,tbl_name,tbl,err)){closedir(d);return false;}
        if(!load_data(db.data_dir,tbl,err)){closedir(d);return false;}
        db.tables[tbl.name]=std::move(tbl);
    }
    closedir(d);
    return true;
}
