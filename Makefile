CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra -std=gnu11
LDFLAGS ?=
LDLIBS  ?= -pthread -lm

OBJ = escalonador.o bmp.o

all: escalonador

escalonador: $(OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

escalonador.o: escalonador.c bmp.h
bmp.o: bmp.c bmp.h

# Prepara o modo tempo real (uma vez): permite SCHED_FIFO sem root e
# desabilita o throttling de banda de tempo real (U ~ 0.98 > 0.95).
setup-rt: escalonador
	sudo setcap cap_sys_nice+ep ./escalonador
	sudo sysctl -w kernel.sched_rt_runtime_us=-1

run: escalonador
	./escalonador sim

clean:
	rm -f escalonador $(OBJ) output_*.bmp log_*.txt timeline_*.txt timeline_*.svg

.PHONY: all setup-rt run clean
