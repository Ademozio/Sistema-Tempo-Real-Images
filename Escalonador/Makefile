CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -pthread
SRCS    = Parametros.c Processamento.c Simulador.c Timeline.c TempoReal.c TempoRealExec.c Main.c bmp.c
OBJS    = $(SRCS:.c=.o)
TARGET  = escalonador

.PHONY: all clean setup-rt

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

Parametros.o: Parametros.h
Processamento.o: Processamento.h Parametros.h
Simulador.o: Simulador.h Processamento.h Parametros.h
Timeline.o: Timeline.h Simulador.h
TempoReal.o: TempoReal.h Processamento.h Parametros.h
TempoRealExec.o: TempoReal.h
Main.o: Main.c Parametros.h Processamento.h Simulador.h Timeline.h TempoReal.h
bmp.o: bmp.h

setup-rt:
	sudo setcap cap_sys_nice+ep $(TARGET)

clean:
	rm -f $(OBJS) $(TARGET)
