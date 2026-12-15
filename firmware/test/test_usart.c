/* test dell'8251 emulato (code fra i due core, senza callback) */
#include <stdio.h>
#include <string.h>
#include "../src/sf7k_io.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FALLITO riga %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    static sf7k_io_t io; bool d;
    memset(&io, 0, sizeof io);
    sf7k_io_init(&io);
    /* sequenza di reset come nei programmi: 0,0,0,40h, poi mode 4Eh (8N1 x16) e comando 37h */
    sf7k_io_write(&io, 0xE9, 0); sf7k_io_write(&io, 0xE9, 0); sf7k_io_write(&io, 0xE9, 0);
    sf7k_io_write(&io, 0xE9, 0x40);
    CHECK(io.usart_expect_mode);
    uint8_t seq = io.usart_mode_seq;
    sf7k_io_write(&io, 0xE9, 0x4E);
    CHECK(io.usart_mode == 0x4E && io.usart_mode_seq == (uint8_t)(seq + 1));
    sf7k_io_write(&io, 0xE9, 0x37);
    CHECK(sf7k_usart_rx_enabled(&io) && sf7k_usart_rts(&io));
    uint8_t st = sf7k_io_read(&io, 0xE9, &d);
    CHECK(d && (st & 0x05) == 0x05 && !(st & 0x02));   /* TxRDY, TxEMPTY, niente RxRDY */
    /* trasmissione */
    const char *msg = "HELLO";
    for (const char *p = msg; *p; p++) sf7k_io_write(&io, 0xE8, (uint8_t)*p);
    CHECK(!(sf7k_io_read(&io, 0xE9, &d) & 0x04));        /* non più vuoto */
    char out[8] = {0}; int n = 0, c;
    while ((c = sf7k_usart_tx_get(&io)) >= 0) out[n++] = (char)c;
    CHECK(strcmp(out, msg) == 0);
    CHECK(sf7k_io_read(&io, 0xE9, &d) & 0x04);
    /* coda piena: TxRDY a 0 */
    for (int i = 0; i < 63; i++) sf7k_io_write(&io, 0xE8, (uint8_t)i);
    CHECK(!(sf7k_io_read(&io, 0xE9, &d) & 0x01));
    while (sf7k_usart_tx_get(&io) >= 0) {}
    CHECK(sf7k_io_read(&io, 0xE9, &d) & 0x01);
    /* ricezione */
    CHECK(sf7k_usart_rx(&io, 'A') && sf7k_usart_rx(&io, 'B'));
    CHECK(sf7k_io_read(&io, 0xE9, &d) & 0x02);
    CHECK(sf7k_io_read(&io, 0xE8, &d) == 'A');
    CHECK(sf7k_io_read(&io, 0xE8, &d) == 'B');
    CHECK(!(sf7k_io_read(&io, 0xE9, &d) & 0x02));
    int k = 0; while (sf7k_usart_rx(&io, 1)) k++;
    CHECK(k == 63);
    /* reset interno: RxE torna spento */
    sf7k_io_write(&io, 0xE9, 0x40);
    CHECK(!sf7k_usart_rx_enabled(&io));
    printf(fails ? "test_usart: %d errori\n" : "test_usart: tutto ok\n", fails);
    return fails != 0;
}
