CC ?= gcc
CFLAGS ?= -O1 -Wall
COMMON = ../src/fdc765.c ../src/sf7k_disk.c
all: test_fdc test_kbd test_boot test_usart test_cart dump_disk
test_fdc: test_fdc.c $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^
test_kbd: test_kbd.c ../src/sf7k_kbd.c
	$(CC) $(CFLAGS) -o $@ $^
test_boot: test_boot.c ../src/sf7k_boot.c
	$(CC) $(CFLAGS) -o $@ $^
test_usart: test_usart.c ../src/sf7k_io.c $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^
test_cart: test_cart.c ../src/sf7k_cart.c
	$(CC) $(CFLAGS) -o $@ $^
dump_disk: dump_disk.c $(COMMON)
	$(CC) $(CFLAGS) -o $@ $^
run: test_fdc test_kbd test_boot test_usart test_cart
	./test_fdc
	./test_kbd
	./test_boot
	./test_usart
	./test_cart
clean:
	rm -f test_fdc test_kbd test_boot test_usart dump_disk *.exe
