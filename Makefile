CC = cc
CPPFLAGS += -Isrc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -O2
CFLAGS += -pthread
LDLIBS += -pthread

SOURCES = src/main.c src/server.c src/Hash.c src/Cache.c src/solver.c
OBJECTS = $(SOURCES:src/%.c=build/%.o)
DEPS = $(OBJECTS:.o=.d)

.PHONY: all clean
all: server

server: $(OBJECTS)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LDLIBS)

build/%.o: src/%.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build:
	mkdir -p build

clean:
	rm -rf build
	rm -f server

-include $(DEPS)
