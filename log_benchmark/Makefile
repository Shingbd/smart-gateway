CC = gcc
CFLAGS = -O2 -std=c11 -pthread -Wall
TARGET = benchmark
SRC = benchmark.c log.c platform_linux.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $(SRC)

clean:
	rm -f $(TARGET) benchmark.log*