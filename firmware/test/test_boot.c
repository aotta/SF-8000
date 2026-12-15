/* Test della scelta dell'immagine all'accensione */
#include <stdio.h>
#include <string.h>
#include "../src/sf7k_boot.h"

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FALLITO: %s\n", m); fails++; } else printf("ok: %s\n", m); } while (0)

static const char *names[] = { "checkers.sf7", "Disk BASIC (Japan) (Rev 1) (SF-7000) (Program).sf",
                               "GamesCart.sf7", "basic-dati.sf7", "SF7000-IPL-35.dsk" };
#define N 5
static bool sys_dati(int i, void *c) { (void)c; return i == 1; }  /* solo zeta.sf7 è di sistema */
static bool sys_disk(int i, void *c) { (void)c; return i != 3; }   /* basic-dati.sf7 non è di sistema */

int main(void)
{
    CHECK(boot_select(0, names, N, NULL, NULL, sys_disk, NULL) == 1, "nessun file: Disk BASIC di sistema");
    CHECK(boot_select(1, names, N, NULL, NULL, sys_disk, NULL) == -1, "nessun file: drive 1 vuoto");
    CHECK(boot_select(0, names, N, "gamescart.SF7\r\n-\r\n", NULL, sys_disk, NULL) == 2, "last.txt: GamesCart (maiuscole ignorate)");
    CHECK(boot_select(1, names, N, "gamescart.sf7\r\n-\r\n", NULL, sys_disk, NULL) == -1, "last.txt: drive 1 '-' = vuoto");
    CHECK(boot_select(0, names, N, "cancellato.sf7\r\n", NULL, sys_disk, NULL) == 1, "ultima immagine sparita: Disk BASIC");
    const char *ini = "# SF-8000\n[dischi]\ndefault0 = SF7000-IPL-35.dsk\nDefault1=checkers.sf7  \n";
    CHECK(boot_select(0, names, N, "cancellato.sf7\r\n", ini, sys_disk, NULL) == 4, "config.ini default0");
    CHECK(boot_select(1, names, N, NULL, ini, sys_disk, NULL) == 0, "config.ini default1");
    CHECK(boot_select(0, names, N, "checkers.sf7\r\n", ini, sys_disk, NULL) == 0, "last.txt vince su config.ini");
    const char *dati[] = { "basic-dati.sf7", "zeta.sf7" };
    CHECK(boot_select(0, dati, 2, NULL, NULL, sys_dati, NULL) == 1, "BASIC non di sistema scartato");
    CHECK(boot_select(0, names, 0, NULL, NULL, sys_disk, NULL) == -1, "microSD senza immagini");
    char last[200]; boot_make_last(last, sizeof last, "GamesCart.sf7", NULL);
    CHECK(!strcmp(last, "GamesCart.sf7\r\n-\r\n") && boot_select(0, names, N, last, NULL, sys_disk, NULL) == 2, "last.txt scritto e riletto");
    printf("%s (%d falliti)\n", fails ? "TEST FALLITI" : "TUTTI I TEST OK", fails);
    return fails != 0;
}
