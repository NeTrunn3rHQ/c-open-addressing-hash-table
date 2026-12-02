CC ?= cc
CPPFLAGS ?= -Iinclude
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
LDFLAGS ?=

BUILD_DIR := build
LIB_SOURCE := src/hash_table.c
TEST_SOURCE := tests/test_hash_table.c
EXAMPLE_SOURCE := examples/basic_usage.c

.PHONY: all test example sanitize clean

all: test example

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_hash_table: $(LIB_SOURCE) $(TEST_SOURCE) include/hash_table.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LIB_SOURCE) $(TEST_SOURCE) $(LDFLAGS) -o $@

$(BUILD_DIR)/basic_usage: $(LIB_SOURCE) $(EXAMPLE_SOURCE) include/hash_table.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LIB_SOURCE) $(EXAMPLE_SOURCE) $(LDFLAGS) -o $@

test: $(BUILD_DIR)/test_hash_table
	./$(BUILD_DIR)/test_hash_table

example: $(BUILD_DIR)/basic_usage
	./$(BUILD_DIR)/basic_usage

sanitize: | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -std=c11 -Wall -Wextra -Wpedantic -Werror \
		-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
		$(LIB_SOURCE) $(TEST_SOURCE) -o $(BUILD_DIR)/test_hash_table_sanitize
	./$(BUILD_DIR)/test_hash_table_sanitize

clean:
	rm -rf $(BUILD_DIR)
