/* test del modo cartuccia: mappa, paginazione Sega, ripetizione della RAM, doppio RESET */
#include <stdio.h>
#include <string.h>
#include "../src/sf7k_cart.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FALLITO riga %d: %s\n", __LINE__, #c); fails++; } } while (0)
static uint8_t buf[327680], ram[65536];
static void nmi(sf7k_cart_t *c) { sf7k_cart_rd(c, 0x1234); sf7k_cart_wr(c, 0xDFFF, 1); sf7k_cart_wr(c, 0xDFFE, 2); sf7k_cart_rd(c, 0x0066); }
int main(void)
{
    sf7k_cart_t c;
    /* 8 KB: ripetuta ovunque in 0000-BFFF */
    memset(buf, 0, sizeof buf); for (int i = 0; i < 8192; i++) buf[i] = (uint8_t)(i * 7);
    CHECK(sf7k_cart_setup(&c, buf, 8192, sizeof buf, ram, 2, false));
    CHECK(!c.mapper && sf7k_cart_rd(&c, 0x2005) == sf7k_cart_rd(&c, 0x0005) && sf7k_cart_rd(&c, 0xA005) == (uint8_t)35);
    /* RAM 2 KB ripetuta */
    sf7k_cart_wr(&c, 0xC010, 0x5A); CHECK(sf7k_cart_rd(&c, 0xC810) == 0x5A && sf7k_cart_rd(&c, 0xF810) == 0x5A);
    /* scrittura nella ROM ignorata */
    sf7k_cart_wr(&c, 0x0005, 0x99); CHECK(sf7k_cart_rd(&c, 0x0005) == (uint8_t)35);
    /* 128 KB con paginazione */
    for (int b = 0; b < 8; b++) memset(buf + b * 0x4000, b, 0x4000);
    CHECK(sf7k_cart_setup(&c, buf, 0x20000, sizeof buf, ram, 2, false));
    CHECK(c.mapper && sf7k_cart_rd(&c, 0x8000) == 2 && sf7k_cart_rd(&c, 0x4000) == 1);
    sf7k_cart_wr(&c, 0xFFFF, 6); CHECK(sf7k_cart_rd(&c, 0x9000) == 6);
    sf7k_cart_wr(&c, 0xFFFE, 9); CHECK(sf7k_cart_rd(&c, 0x5000) == 1);   /* 9 & 7 = 1 */
    sf7k_cart_wr(&c, 0xFFFD, 5); CHECK(sf7k_cart_rd(&c, 0x0100) == 0 && sf7k_cart_rd(&c, 0x0500) == 5);  /* primo KB fisso */
    /* troppo grande */
    CHECK(!sf7k_cart_setup(&c, buf, 0x50000, sizeof buf, ram, 2, false));
    /* 32 KB con RAM in 8000-BFFF */
    CHECK(sf7k_cart_setup(&c, buf, 0x8000, sizeof buf, ram, 2, true));
    sf7k_cart_wr(&c, 0x9000, 0x42); CHECK(sf7k_cart_rd(&c, 0x9000) == 0x42);
    /* NMI: due scritture e lettura di 0066h; una lettura normale di 0066h non conta */
    c.nmi = 0; nmi(&c); CHECK(c.nmi == 1);
    sf7k_cart_rd(&c, 0x0065); sf7k_cart_rd(&c, 0x0066); CHECK(c.nmi == 1);
    /* doppio RESET */
    sf7k_dblnmi_t d; memset(&d, 0, sizeof d);
    CHECK(!sf7k_dblnmi_poll(&d, 1, 1000));      /* prima pressione */
    CHECK(!sf7k_dblnmi_poll(&d, 3, 1050));      /* rimbalzi */
    CHECK(sf7k_dblnmi_poll(&d, 4, 1500));       /* seconda pressione dopo 0,5 s */
    CHECK(!sf7k_dblnmi_poll(&d, 5, 4000));
    CHECK(!sf7k_dblnmi_poll(&d, 6, 6600));      /* troppo distanti (oltre 2,5 s): due singole */
    CHECK(sf7k_dblnmi_poll(&d, 7, 8800));       /* seconda pressione dopo 2,2 s */
    printf(fails ? "test_cart: %d errori\n" : "test_cart: tutto ok\n", fails);
    return fails != 0;
}
