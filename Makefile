CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2
CFLAGS_DEBUG ?= -std=c11 -Wall -Wextra -Wpedantic -g -O0
INCLUDES = -Iinclude

SRC = \
	src/common/error.c \
	src/common/util.c \
	src/common/value.c \
	src/common/schema.c \
	src/storage/db.c \
	src/storage/storage.c \
	src/parser/tokenizer.c \
	src/parser/parser.c \
	src/planner/planner.c \
	src/engine/expr.c \
	src/engine/exec.c \
	src/cli/main.c

OBJ = $(SRC:.c=.o)

TEST_SRC = \
	src/common/error.c \
	src/common/util.c \
	src/common/value.c \
	src/common/schema.c \
	src/storage/db.c \
	src/storage/storage.c \
	src/parser/tokenizer.c \
	src/parser/parser.c \
	src/planner/planner.c \
	src/engine/expr.c \
	src/engine/exec.c \
	tests/test_main.c \
	tests/test_parser.c \
	tests/test_storage.c \
	tests/test_exec.c

TEST_OBJ = $(TEST_SRC:.c=.o)

BIN = litebase
TEST_BIN = litebase_tests

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^

debug: CFLAGS=$(CFLAGS_DEBUG)
debug: clean $(BIN)

$(TEST_BIN): $(TEST_OBJ)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^

test: CFLAGS=$(CFLAGS_DEBUG)
test: $(TEST_BIN)
	$(TEST_BIN)

clean:
	-@rm -f $(OBJ) $(TEST_OBJ) $(BIN) $(TEST_BIN)

.PHONY: all debug test clean
