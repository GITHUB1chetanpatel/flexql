/*
 * parser.cpp – SQL parser v2
 * Supports: CREATE TABLE [IF NOT EXISTS], INSERT (multi-row batch),
 *           SELECT (WHERE with =/>/</>=/<=, ORDER BY, INNER JOIN), DELETE
 */

#include "parser/parser.h"
#include <algorithm>
#include <sstream>
#include <cctype>
#include <cstring>

/* ── utilities ─────────────────────────────────────────────────── */

std::string trim(const std::string &s) {
    const char *ws = " \t\r\n";
    auto b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(ws) - b + 1);
}

std::string to_upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), ::toupper);
    return s;
}

std::vector<std::string> split_csv(const std::string &s) {
    std::vector<std::string> out;
    std::string cur;
    bool in_q = false; int depth = 0;
    for (char c : s) {
        if      (c=='\''&&!in_q){in_q=true; cur+=c;}
        else if (c=='\''&& in_q){in_q=false;cur+=c;}
        else if (c=='('&&!in_q){depth++;cur+=c;}
        else if (c==')'&&!in_q){depth--;cur+=c;}
        else if (c==','&&!in_q&&depth==0){out.push_back(trim(cur));cur.clear();}
        else cur+=c;
    }
    out.push_back(trim(cur));
    return out;
}

static std::string strip_quotes(const std::string &s) {
    if (s.size()>=2&&s.front()=='\''&&s.back()=='\'') return s.substr(1,s.size()-2);
    return s;
}

static std::vector<std::string> tokenise(const std::string &s) {
    std::vector<std::string> toks;
    std::string cur; bool in_q=false;
    for (char c:s){
        if(c=='\''&&!in_q){in_q=true;cur+=c;}
        else if(c=='\''&&in_q){in_q=false;cur+=c;}
        else if(std::isspace((unsigned char)c)&&!in_q){if(!cur.empty()){toks.push_back(cur);cur.clear();}}
        else cur+=c;
    }
    if(!cur.empty())toks.push_back(cur);
    return toks;
}

/* Whole-word keyword search */
static std::size_t find_kw(const std::string &upper,
                            const std::string &kw,
                            std::size_t from=0) {
    std::size_t pos=from;
    while ((pos=upper.find(kw,pos))!=std::string::npos){
        bool lok=(pos==0)||!std::isalnum((unsigned char)upper[pos-1]);
        bool rok=(pos+kw.size()>=upper.size())||!std::isalnum((unsigned char)upper[pos+kw.size()]);
        if(lok&&rok) return pos;
        pos++;
    }
    return std::string::npos;
}

/* Parse a comparison condition: col OP val */
static bool parse_cond(const std::string &cond, WhereClause &w, std::string &err) {
    static const char* OPS[]={">=","<=",">","<","=",nullptr};
    for(int i=0;OPS[i];++i){
        auto pos=cond.find(OPS[i]);
        if(pos!=std::string::npos){
            w.col=trim(cond.substr(0,pos));
            w.op=OPS[i];
            w.val=strip_quotes(trim(cond.substr(pos+strlen(OPS[i]))));
            w.present=true;
            return true;
        }
    }
    err="Unsupported operator in: "+cond; return false;
}

/* ── CREATE TABLE [IF NOT EXISTS] ───────────────────────────────── */
static bool parse_create(const std::string &sql, Statement &out, std::string &err) {
    std::string upper=to_upper(sql);
    std::size_t name_start=12;
    if(upper.find("IF NOT EXISTS",12)!=std::string::npos){
        out.if_not_exists=true;
        name_start=upper.find("IF NOT EXISTS")+13;
    }
    auto popen=sql.find('(',name_start);
    auto pclose=sql.rfind(')');
    if(popen==std::string::npos||pclose==std::string::npos){err="CREATE TABLE: missing ()";return false;}
    out.table_name=trim(sql.substr(name_start,popen-name_start));
    if(out.table_name.empty()){err="CREATE TABLE: missing name";return false;}

    std::string body=sql.substr(popen+1,pclose-popen-1);
    for(auto &part:split_csv(body)){
        auto p=trim(part); if(p.empty())continue;
        auto words=tokenise(p);
        if(words.size()<2){err="Bad col def: "+p;return false;}
        ParsedColDef cd;
        cd.col_name=words[0];
        std::string rt=words[1];
        auto paren=rt.find('('); if(paren!=std::string::npos)rt=rt.substr(0,paren);
        cd.type_str=to_upper(rt);
        for(std::size_t i=2;i<words.size();++i){
            std::string w=to_upper(words[i]);
            if(w=="NOT"&&i+1<words.size()&&to_upper(words[i+1])=="NULL"){cd.not_null=true;++i;}
            else if(w=="PRIMARY"&&i+1<words.size()&&to_upper(words[i+1])=="KEY"){cd.primary_key=true;cd.not_null=true;++i;}
        }
        out.col_defs.push_back(cd);
    }
    if(out.col_defs.empty()){err="CREATE TABLE: no columns";return false;}
    out.type=StmtType::CREATE_TABLE;
    return true;
}

/* ── INSERT INTO … VALUES (…),(…),… ─────────────────────────────── */
static bool parse_insert(const std::string &sql, Statement &out, std::string &err) {
    std::string upper=to_upper(sql);
    auto into_pos  =find_kw(upper,"INTO");
    auto values_pos=find_kw(upper,"VALUES");
    if(into_pos==std::string::npos||values_pos==std::string::npos){err="INSERT: missing INTO/VALUES";return false;}
    out.table_name=trim(sql.substr(into_pos+4,values_pos-into_pos-4));

    std::string after=trim(sql.substr(values_pos+6));
    if(!after.empty()&&after.back()==';')after.pop_back();

    /* collect each (…) tuple */
    std::vector<std::string> tuples;
    int depth=0; bool in_q=false; std::string cur;
    for(char c:after){
        if(c=='\''&&!in_q){in_q=true;cur+=c;}
        else if(c=='\''&&in_q){in_q=false;cur+=c;}
        else if(c=='('&&!in_q){depth++;cur+=c;}
        else if(c==')'&&!in_q){depth--;cur+=c;if(depth==0){tuples.push_back(trim(cur));cur.clear();}}
        else cur+=c;
    }

    for(auto &t:tuples){
        auto o=t.find('('); auto cl=t.rfind(')');
        if(o==std::string::npos||cl==std::string::npos){err="INSERT: bad tuple: "+t;return false;}
        auto inner=t.substr(o+1,cl-o-1);
        std::vector<std::string> row;
        for(auto &p:split_csv(inner))row.push_back(strip_quotes(trim(p)));
        out.value_rows.push_back(std::move(row));
    }
    if(out.value_rows.empty()){err="INSERT: no values";return false;}
    out.type=StmtType::INSERT;
    return true;
}

/* ── DELETE FROM table [WHERE …] ────────────────────────────────── */
static bool parse_delete(const std::string &sql, Statement &out, std::string &err) {
    std::string upper=to_upper(sql);
    auto from_pos =find_kw(upper,"FROM");
    auto where_pos=find_kw(upper,"WHERE");
    if(from_pos==std::string::npos){err="DELETE: missing FROM";return false;}
    std::size_t te=(where_pos!=std::string::npos)?where_pos:sql.size();
    out.table_name=trim(sql.substr(from_pos+4,te-from_pos-4));
    if(!out.table_name.empty()&&out.table_name.back()==';')out.table_name.pop_back();
    out.table_name=trim(out.table_name);
    if(where_pos!=std::string::npos){
        std::string cond=trim(sql.substr(where_pos+5));
        if(!cond.empty()&&cond.back()==';')cond.pop_back();
        if(!parse_cond(trim(cond),out.where,err))return false;
    }
    out.type=StmtType::DELETE;
    return true;
}

/* ── SELECT ─────────────────────────────────────────────────────── */
static bool parse_select(const std::string &sql, Statement &out, std::string &err) {
    std::string upper=to_upper(sql);
    auto from_pos   =find_kw(upper,"FROM");
    auto join_pos   =find_kw(upper,"INNER JOIN",from_pos);
    auto where_pos  =find_kw(upper,"WHERE",     from_pos);
    auto order_pos  =find_kw(upper,"ORDER BY",  from_pos);
    if(from_pos==std::string::npos){err="SELECT: missing FROM";return false;}

    std::string sel=trim(sql.substr(6,from_pos-6));
    if(sel=="*"){out.select_all=true;}
    else{for(auto &c:split_csv(sel))out.select_cols.push_back(trim(c));}

    /* table name */
    std::size_t te=sql.size();
    for(auto p:{join_pos,where_pos,order_pos})if(p!=std::string::npos&&p<te)te=p;
    out.table_name=trim(sql.substr(from_pos+4,te-from_pos-4));
    if(!out.table_name.empty()&&out.table_name.back()==';')out.table_name.pop_back();

    /* INNER JOIN */
    if(join_pos!=std::string::npos){
        out.join.present=true;
        auto on_pos=find_kw(upper,"ON",join_pos);
        if(on_pos==std::string::npos){err="JOIN: missing ON";return false;}
        out.join.right_table=trim(sql.substr(join_pos+10,on_pos-join_pos-10));
        std::size_t ce=sql.size();
        for(auto p:{where_pos,order_pos})if(p!=std::string::npos&&p<ce)ce=p;
        std::string on_cond=trim(sql.substr(on_pos+2,ce-on_pos-2));
        if(!on_cond.empty()&&on_cond.back()==';')on_cond.pop_back();
        WhereClause jw; if(!parse_cond(on_cond,jw,err))return false;
        out.join.left_col =jw.col;
        out.join.right_col=jw.val;
        out.join.op       =jw.op;
    }

    /* WHERE */
    if(where_pos!=std::string::npos){
        std::size_t ce=(order_pos!=std::string::npos)?order_pos:sql.size();
        std::string cond=trim(sql.substr(where_pos+5,ce-where_pos-5));
        if(!cond.empty()&&cond.back()==';')cond.pop_back();
        if(!parse_cond(trim(cond),out.where,err))return false;
    }

    /* ORDER BY */
    if(order_pos!=std::string::npos){
        out.order_by.present=true;
        std::string ob=trim(sql.substr(order_pos+8));
        if(!ob.empty()&&ob.back()==';')ob.pop_back();
        ob=trim(ob);
        std::string uob=to_upper(ob);
        if(uob.size()>=4&&uob.substr(uob.size()-4)=="DESC"){out.order_by.desc=true;ob=trim(ob.substr(0,ob.size()-4));}
        else if(uob.size()>=3&&uob.substr(uob.size()-3)=="ASC"){ob=trim(ob.substr(0,ob.size()-3));}
        out.order_by.col=trim(ob);
    }

    out.type=StmtType::SELECT;
    return true;
}

/* ── entry point ────────────────────────────────────────────────── */
bool parse_sql(const std::string &raw, Statement &out, std::string &err) {
    std::string sql=trim(raw);
    if(!sql.empty()&&sql.back()==';'){sql.pop_back();sql=trim(sql);}
    if(sql.empty()){err="Empty statement";return false;}
    std::string u=to_upper(sql);
    if(u.substr(0,6)=="CREATE")return parse_create(sql,out,err);
    if(u.substr(0,6)=="INSERT")return parse_insert(sql,out,err);
    if(u.substr(0,6)=="SELECT")return parse_select(sql,out,err);
    if(u.substr(0,6)=="DELETE")return parse_delete(sql,out,err);
    err="Unknown statement: "+sql.substr(0,20);
    return false;
}
