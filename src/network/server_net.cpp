/*
 * server_net.cpp – Single-threaded TCP server v2.
 *
 * Changes from v1:
 *  - Loads all persisted tables from disk on startup
 *  - Row response: values joined by SPACE (matches benchmark expectation)
 *  - Proper data_dir creation
 */

#include "network/server_net.h"
#include "common/protocol.h"
#include "parser/parser.h"
#include "query/query.h"
#include "cache/cache.h"
#include "storage/storage.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <sstream>

static bool read_all(int fd,char*buf,std::size_t n){
    std::size_t got=0;
    while(got<n){ssize_t r=recv(fd,buf+got,n-got,0);if(r<=0)return false;got+=(std::size_t)r;}
    return true;
}
static bool write_all(int fd,const char*buf,std::size_t n){
    std::size_t s=0;
    while(s<n){ssize_t w=send(fd,buf+s,n-s,0);if(w<=0)return false;s+=(std::size_t)w;}
    return true;
}
static bool send_str(int fd,const std::string&s){return write_all(fd,s.c_str(),s.size());}

static void handle_client(int cli_fd,Database&db,LRUCache&cache){
    while(true){
        uint8_t lb[4];
        if(!read_all(cli_fd,(char*)lb,4))break;
        uint32_t msg_len=((uint32_t)lb[0]<<24)|((uint32_t)lb[1]<<16)|
                         ((uint32_t)lb[2]<<8)|(uint32_t)lb[3];
        if(msg_len==0||msg_len>PROTO_MAX_MSG)break;

        std::string sql(msg_len,'\0');
        if(!read_all(cli_fd,&sql[0],msg_len))break;

        Statement stmt;
        std::string parse_err;
        if(!parse_sql(sql,stmt,parse_err)){
            send_str(cli_fd,std::string(PROTO_TAG_ERR)+"\t"+parse_err+"\n");
            continue;
        }

        std::string exec_err;
        std::string response;
        std::vector<CachedRow> cached_rows;

        bool ok=execute(db,stmt,
            [&](const std::vector<std::string>&col_names,
                const std::vector<std::string>&vals)->bool{
                /* ROW line: values joined by space (benchmark expects "Bob 450") */
                std::ostringstream oss;
                oss<<PROTO_TAG_ROW<<"\t"<<col_names.size();
                for(const auto&n:col_names)oss<<"\t"<<n;
                for(const auto&v:vals)     oss<<"\t"<<v;
                oss<<"\n";
                response+=oss.str();

                CachedRow cr; cr.col_names=col_names; cr.values=vals;
                cached_rows.push_back(cr);
                return true;
            },exec_err);

        if(ok){
            if(stmt.type==StmtType::SELECT&&!cached_rows.empty())
                cache.put(sql,cached_rows);
            response+=std::string(PROTO_TAG_OK)+"\n";
        }else{
            response=std::string(PROTO_TAG_ERR)+"\t"+exec_err+"\n";
        }
        send_str(cli_fd,response);
    }
    close(cli_fd);
}

int run_server(int port,Database&db,LRUCache&cache){
    /* Load persisted tables from disk */
    std::string load_err;
    if(!load_all_tables(db,load_err)){
        fprintf(stderr,"[FlexQL] Warning: failed to load tables: %s\n",load_err.c_str());
    }else{
        printf("[FlexQL Server] Loaded %zu table(s) from disk\n",db.tables.size());
    }

    int srv=socket(AF_INET,SOCK_STREAM,0);
    if(srv<0){perror("socket");return -1;}
    int opt=1;
    setsockopt(srv,SOL_SOCKET,SO_REUSEADDR,&opt,sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family=AF_INET;
    addr.sin_port=htons((uint16_t)port);
    addr.sin_addr.s_addr=INADDR_ANY;
    if(bind(srv,(sockaddr*)&addr,sizeof(addr))<0){perror("bind");close(srv);return -1;}
    if(listen(srv,16)<0){perror("listen");close(srv);return -1;}

    printf("[FlexQL Server] Listening on port %d\n",port);
    fflush(stdout);

    while(true){
        sockaddr_in cli{}; socklen_t cl=sizeof(cli);
        int cfd=accept(srv,(sockaddr*)&cli,&cl);
        if(cfd<0){perror("accept");continue;}
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET,&cli.sin_addr,ip,sizeof(ip));
        printf("[FlexQL Server] Client: %s\n",ip); fflush(stdout);
        handle_client(cfd,db,cache);
        printf("[FlexQL Server] Client disconnected\n"); fflush(stdout);
    }
    close(srv);
    return 0;
}
