CC = gcc
CFLAGS = -Wall -O2 -I./include -g
LDFLAGS = -lpthread
TARGET = bin/server

SRC_DIR = src
INC_DIR = include
WWW_DIR = www
LOG_DIR = log

SOURCES = $(wildcard $(SRC_DIR)/*.c)
OBJECTS = $(SOURCES:.c=.o)
OBJECTS := $(patsubst %,$(SRC_DIR)/%,$(notdir $(OBJECTS)))

.PHONY: all clean run dirs

all: dirs $(TARGET)
	@echo "Build complete: $(TARGET)"

dirs:
	@mkdir -p $(WWW_DIR) $(LOG_DIR) bin

$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	@echo "Linking $@"

$(SRC_DIR)/%.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(SRC_DIR)/*.o $(TARGET)
	@echo "Clean complete"

run: $(TARGET)
	./$(TARGET)

.DEFAULT_GOAL := all
