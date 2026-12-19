CC = gcc
CFLAGS = -Wall -std=c99
TARGET = fsshell
SRCS = shell.c fs.c block.c
OBJS = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS)

shell.o: shell.c common.h fs.h
fs.o: fs.c common.h fs.h block.h
block.o: block.c common.h block.h

clean:
	rm -f $(OBJS) $(TARGET)

reset: clean
	rm -f disk.img

.PHONY: all clean reset
