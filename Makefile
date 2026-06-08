# Makefile — protótipo ECU FreeRTOS (porte POSIX/Linux)
KERNEL ?= ./FreeRTOS-Kernel
PORT    = $(KERNEL)/portable/ThirdParty/GCC/Posix

CC      = gcc
CFLAGS  = -O2 -g -Wall -DprojCOVERAGE_TEST=0 \
          -I. \
          -I$(KERNEL)/include \
          -I$(PORT) \
          -I$(PORT)/utils
LDFLAGS = -pthread -lrt -lm

SRC = main_ecu.c \
      $(KERNEL)/tasks.c \
      $(KERNEL)/queue.c \
      $(KERNEL)/list.c \
      $(KERNEL)/timers.c \
      $(KERNEL)/event_groups.c \
      $(KERNEL)/portable/MemMang/heap_4.c \
      $(PORT)/port.c \
      $(PORT)/utils/wait_for_event.c

ecu: $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o ecu $(LDFLAGS)

clean:
	rm -f ecu

.PHONY: clean
