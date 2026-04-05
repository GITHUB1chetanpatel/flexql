CXX      := g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Iinclude
LDFLAGS  :=

SERVER_SRCS := src/network/server_net.cpp \
               src/storage/storage.cpp    \
               src/parser/parser.cpp      \
               src/query/query.cpp        \
               src/cache/cache.cpp        \
               src/server/server_main.cpp

CLIENT_SRCS := src/network/client_net.cpp \
               src/client/client.cpp       \
               src/client/client_main.cpp

BENCH_SRCS  := src/network/client_net.cpp \
               src/client/client.cpp       \
               benchmark_flexql.cpp

SERVER_BIN := bin/flexql-server
CLIENT_BIN := bin/flexql-client
BENCH_BIN  := bin/benchmark

.PHONY: all clean directories benchmark

all: directories $(SERVER_BIN) $(CLIENT_BIN)

directories:
	@mkdir -p bin build data/tables data/indexes data/wal

$(SERVER_BIN): $(SERVER_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Built $@"

$(CLIENT_BIN): $(CLIENT_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Built $@"

benchmark: directories $(SERVER_BIN)
	$(CXX) $(CXXFLAGS) -o $(BENCH_BIN) $(BENCH_SRCS) $(LDFLAGS)
	@echo "Built $(BENCH_BIN)"
	@echo "Run ./bin/flexql-server in one terminal, then:"
	@echo "  ./bin/benchmark --unit-test"
	@echo "  ./bin/benchmark 200000"

clean:
	rm -rf bin/ build/
	@echo "Cleaned."
