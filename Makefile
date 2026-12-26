# Build configuration: GCC, GNU C11, warnings, local include paths, and pthreads.
CC := gcc
CFLAGS := -std=gnu11 -O2 -Wall -Wextra -Wpedantic
CFLAGS += -Isrc -Isrc/input -Isrc/offset -Isrc/parser -Isrc/scheduler -Isrc/trigger
LDFLAGS := -pthread

# The final executable and automatically discovered C source/object lists.
TARGET := rx-cheat
SOURCES := $(wildcard src/*.c src/*/*.c)
OBJECTS := $(SOURCES:.c=.o)

.PHONY: all clean

# Default target: build rx-cheat.
all: $(TARGET)

# Link every module object into the executable.
$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) -o $@ $(LDFLAGS)

# Compile a C source while preserving the src/subdirectory object layout.
src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@

# Remove the executable and generated object files.
clean:
	rm -f $(OBJECTS) $(TARGET)
