CXX      ?= c++
CC       ?= cc
PREFIX   ?= /usr/local

BUILD_DIR := build
OBJ_DIR   := $(BUILD_DIR)/obj
TARGET    := $(BUILD_DIR)/cygnus
TEST_BIN  := $(BUILD_DIR)/cygnus_tests
SQLITE_O  := $(BUILD_DIR)/sqlite3.o

CXXFLAGS      := -std=c++20 -O2 -Wall -Wextra -Wpedantic -MMD -MP -Isrc -isystem vendor -isystem vendor/sqlite
SQLITE_CFLAGS := -O2 -DSQLITE_ENABLE_FTS5 -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION
LDFLAGS       := -lpthread

ALL_SRCS  := $(wildcard src/*.cpp)
LIB_SRCS  := $(filter-out src/main.cpp, $(ALL_SRCS))
LIB_OBJS  := $(patsubst src/%.cpp, $(OBJ_DIR)/%.o, $(LIB_SRCS))
MAIN_OBJ  := $(OBJ_DIR)/main.o

TEST_SRCS := $(wildcard tests/test_*.cpp)
TEST_OBJS := $(patsubst tests/%.cpp, $(OBJ_DIR)/tests/%.o, $(TEST_SRCS))

DEPS      := $(LIB_OBJS:.o=.d) $(MAIN_OBJ:.o=.d) $(TEST_OBJS:.o=.d)

.PHONY: all db test test-e2e check clean distclean install uninstall

all: $(TARGET)

db:
	python3 scripts/ingest.py --out $(BUILD_DIR)/cygnus.db

$(TARGET): $(MAIN_OBJ) $(LIB_OBJS) $(SQLITE_O) | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

$(TEST_BIN): $(TEST_OBJS) $(LIB_OBJS) $(SQLITE_O) | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

test: $(TEST_BIN)
	./$(TEST_BIN)

test-e2e: $(TARGET)
	python3 tests/integration.py

check: test test-e2e

$(SQLITE_O): vendor/sqlite/sqlite3.c | $(BUILD_DIR)
	$(CC) $(SQLITE_CFLAGS) -c -o $@ $<

$(OBJ_DIR)/%.o: src/%.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(OBJ_DIR)/tests/%.o: tests/%.cpp | $(OBJ_DIR)/tests
	$(CXX) $(CXXFLAGS) -isystem tests -c -o $@ $<

$(BUILD_DIR) $(OBJ_DIR) $(OBJ_DIR)/tests:
	mkdir -p $@

clean:
	rm -rf $(OBJ_DIR) $(TARGET) $(TEST_BIN)

distclean:
	rm -rf $(BUILD_DIR)

install: $(TARGET)
	install -d $(PREFIX)/bin $(PREFIX)/share/cygnus
	install -m 755 $(TARGET) $(PREFIX)/bin/cygnus
	@if [ -f $(BUILD_DIR)/cygnus.db ]; then \
		install -m 644 $(BUILD_DIR)/cygnus.db $(PREFIX)/share/cygnus/cygnus.db; \
	fi

uninstall:
	rm -f $(PREFIX)/bin/cygnus $(PREFIX)/share/cygnus/cygnus.db

-include $(DEPS)
