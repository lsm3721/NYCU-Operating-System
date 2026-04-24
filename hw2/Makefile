# Makefile for sched_demo_314581019
STUID = 314581019
TARGET = sched_demo_$(STUID)
CC = riscv64-linux-gnu-gcc
CFLAGS = -Wall -Wextra -O3 -pthread -static

.PHONY: all clean

all: $(TARGET)

$(TARGET): sched_demo_$(STUID).c
	$(CC) $(CFLAGS) $^ -o $@

clean:
	@rm -f $(TARGET) *.o *.d
