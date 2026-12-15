CC = qcc -Vgcc_ntox86_64

lifeline: lifeline.c
	$(CC) -Wall -O2 -o lifeline lifeline.c

clean:
	rm -f lifeline
