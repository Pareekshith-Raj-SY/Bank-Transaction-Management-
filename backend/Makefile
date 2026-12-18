CC=gcc
CFLAGS=-O2 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation

bank_server: main.c ds.h sha256.h
	$(CC) $(CFLAGS) -o bank_server main.c -lm

clean:
	rm -f bank_server

reset:
	rm -f bank.dat
