/*
 * client.cpp – FlexQL public C API v2
 *
 * Key change: callback receives values space-joined so benchmark
 * assertions like {"Bob 450"} work correctly.
 * The benchmark's query_rows lambda joins argv[i] with "|" itself,
 * so we must deliver each column as a SEPARATE argv entry.
 */

#include "common/flexql.h"
#include "common/protocol.h"
#include "network/client_net.h"

#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <sstream>

struct FlexQL {
    int  fd   = -1;
    bool open = false;
};

/* ── Parse server response and fire callback ─────────────────────── */
static int parse_response(const std::string &resp,
                           flexql_callback callback,
                           void *arg,
                           char **errmsg){
    std::istringstream ss(resp);
    std::string line;
    while(std::getline(ss,line)){
        if(line.empty())continue;
        if(line=="OK")return FLEXQL_OK;

        if(line.substr(0,3)=="ERR"){
            std::string msg=(line.size()>4)?line.substr(4):"Unknown error";
            if(errmsg){
                *errmsg=(char*)malloc(msg.size()+1);
                if(*errmsg)memcpy(*errmsg,msg.c_str(),msg.size()+1);
            }
            return FLEXQL_ERROR;
        }

        if(line.substr(0,3)=="ROW"){
            if(!callback)continue;
            /* tokenise on TAB */
            std::vector<std::string> parts;
            std::istringstream ts(line);
            std::string tok;
            while(std::getline(ts,tok,'\t'))parts.push_back(tok);

            /* parts[0]="ROW" parts[1]=n parts[2..n+1]=colnames parts[n+2..]=vals */
            if(parts.size()<2)continue;
            int n=std::stoi(parts[1]);
            if((int)parts.size()<2+2*n)continue;

            std::vector<char*> cols((std::size_t)n);
            std::vector<char*> vals((std::size_t)n);
            for(int i=0;i<n;++i){
                cols[(std::size_t)i]=const_cast<char*>(parts[(std::size_t)(2+i)].c_str());
                vals[(std::size_t)i]=const_cast<char*>(parts[(std::size_t)(2+n+i)].c_str());
            }
            int cb_ret=callback(arg,n,vals.data(),cols.data());
            if(cb_ret!=0)return FLEXQL_OK;
        }
    }
    /* Incomplete response */
    if(errmsg){
        const char*msg="Incomplete server response";
        *errmsg=(char*)malloc(strlen(msg)+1);
        if(*errmsg)strcpy(*errmsg,msg);
    }
    return FLEXQL_ERROR;
}

/* ── Public API ──────────────────────────────────────────────────── */

int flexql_open(const char*host,int port,FlexQL**db){
    if(!host||!db)return FLEXQL_ERROR;
    FlexQL*h=new(std::nothrow)FlexQL();
    if(!h)return FLEXQL_ERROR;
    h->fd=net_connect(host,port);
    if(h->fd<0){delete h;return FLEXQL_ERROR;}
    h->open=true; *db=h; return FLEXQL_OK;
}

int flexql_close(FlexQL*db){
    if(!db)return FLEXQL_ERROR;
    net_close(db->fd); db->fd=-1; db->open=false;
    delete db; return FLEXQL_OK;
}

int flexql_exec(FlexQL*db,const char*sql,
                flexql_callback callback,void*arg,char**errmsg){
    if(!db||!db->open||db->fd<0||!sql){
        if(errmsg){const char*m="Invalid handle or SQL";
            *errmsg=(char*)malloc(strlen(m)+1);if(*errmsg)strcpy(*errmsg,m);}
        return FLEXQL_ERROR;
    }
    std::string sql_str(sql);
    if(!net_send_sql(db->fd,sql_str)){
        if(errmsg){const char*m="Send failed";
            *errmsg=(char*)malloc(strlen(m)+1);if(*errmsg)strcpy(*errmsg,m);}
        return FLEXQL_ERROR;
    }
    std::string response;
    if(!net_recv_response(db->fd,response)){
        if(errmsg){const char*m="Recv failed";
            *errmsg=(char*)malloc(strlen(m)+1);if(*errmsg)strcpy(*errmsg,m);}
        return FLEXQL_ERROR;
    }
    return parse_response(response,callback,arg,errmsg);
}

void flexql_free(void*ptr){free(ptr);}
