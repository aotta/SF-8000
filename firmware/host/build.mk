CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -std=c11
SRC = ../src/sf7k_cart.c ../src/sf7k_menu.c ../src/fdc765.c ../src/sf7k_io.c ../src/sf7k_disk.c ../src/sf7k_kbd.c ../src/sf7k_boot.c ../third_party/z80/z80.c sf7k_host.c
sf7k_host: $(SRC)
	$(CC) $(CFLAGS) -I../src -I../third_party/z80 -o $@ $(SRC)
clean:
	rm -f sf7k_host
