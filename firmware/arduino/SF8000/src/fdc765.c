/*
 * SF-8000 - uPD765 emulation (see fdc765.h)
 *
 * References: NEC uPD765A/B datasheet; SF-7000 behaviour (INT on PA0, TC on PC2,
 * RESET on PC3 of the 8255).
 */
#include "sf7k_port.h"
#include <string.h>
#include <stdio.h>
#include "fdc765.h"

/* ST0 */
#define ST0_IC_ABN   0x40
#define ST0_IC_INV   0x80
#define ST0_IC_RDY   0xC0
#define ST0_SE       0x20
#define ST0_EC       0x10
#define ST0_NR       0x08
/* ST1 */
#define ST1_EN 0x80
#define ST1_DE 0x20
#define ST1_OR 0x10
#define ST1_ND 0x04
#define ST1_NW 0x02
#define ST1_MA 0x01
/* ST2 */
#define ST2_CM 0x40
#define ST2_WC 0x10
/* ST3 */
#define ST3_WP 0x40
#define ST3_RY 0x20
#define ST3_T0 0x10

/* not const: it must live in RAM (.data), not in flash, because it is read during bus cycles */
static uint8_t cmd_len_tab[32] SF7K_RAMDATA = {
    /*00*/ 1, 1, 9, 3, 2, 9, 9, 2,
    /*08*/ 1, 9, 2, 1, 9, 6, 1, 3,
    /*10*/ 1, 9, 1, 1, 1, 1, 1, 1,
    /*18*/ 1, 9, 1, 1, 1, 9, 1, 1,
};

#ifdef SF7K_NO_LOG
#define logf_(...) ((void)0)        /* no logging on the cartridge: it would cost too much time */
#else
#include <stdarg.h>
static void logf_(fdc765_t *f, const char *fmt, ...)
{
    if (!f->log) return;
    char b[160];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    f->log(b);
}
#endif

/* fill in RAM without calling memset (which lives in flash on the cartridge):
   the attribute stops the compiler from turning the loop into a call to memset */
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-tree-loop-distribute-patterns")))
#endif
static void SF7K_RAMFUNC(fill)(uint8_t *p, uint8_t v, uint32_t n)
{
    uint32_t w = v * 0x01010101u;
    while (n && ((uintptr_t)p & 3)) { *p++ = v; n--; }
    for (; n >= 4; n -= 4, p += 4) *(uint32_t *)p = w;
    while (n--) *p++ = v;
}

void SF7K_RAMFUNC(fdc_init)(fdc765_t *f)
{
    sf7k_disk_t *keep[FDC_MAX_DRIVES];
    void (*lg)(const char *) = f->log;
    bool defer = f->defer_cmd;
    uint32_t steps = f->step_count, rws = f->rw_count;
    memcpy(keep, f->disk, sizeof keep);
    memset(f, 0, sizeof *f);
    memcpy(f->disk, keep, sizeof keep);
    f->log = lg;
    f->defer_cmd = defer;
    f->step_count = steps;
    f->rw_count = rws;
    f->step_ms = 6;
    f->phase = FDC_IDLE;
}

static void SF7K_RAMFUNC(soft_reset)(fdc765_t *f)
{
    f->phase = FDC_IDLE;
    f->cmd_pos = f->res_pos = f->res_len = 0;
    for (int i = 0; i < FDC_MAX_DRIVES; i++) f->int_pending[i] = false;
    f->int_line = false;
    f->tc = false;
    f->sec_end = false;
}

void SF7K_RAMFUNC(fdc_set_reset)(fdc765_t *f, bool active)
{
    if (active && !f->in_reset) {
        soft_reset(f);
        logf_(f, "FDC reset");
    } else if (!active && f->in_reset) {
        /* when leaving reset the 765 reports "ready change" for the 4 drives (polling) */
        f->reset_ints = 4;
        f->int_line = true;
    }
    f->in_reset = active;
}

/* After the last byte of a sector the real uPD765 still needs a few tens of us
   (CRC, gap) before deciding whether to continue: a TC arriving in this window
   ends the command normally. Here the window lasts FDC_SEC_END_POLLS status
   reads (MSR or INT) by the CPU. */
#define FDC_SEC_END_POLLS 24
static void next_sector(fdc765_t *f);
static void SF7K_RAMFUNC(sec_end_poll)(fdc765_t *f)
{
    if (f->sec_end && ++f->sec_end_polls >= FDC_SEC_END_POLLS) {
        f->sec_end = false;
        next_sector(f);
    }
}

bool SF7K_RAMFUNC(fdc_int)(fdc765_t *f) { sec_end_poll(f); return f->int_line; }

bool SF7K_RAMFUNC(fdc_motor_needed)(const fdc765_t *f)
{
    return f->phase == FDC_EXEC_READ || f->phase == FDC_EXEC_WRITE || f->phase == FDC_EXEC_FORMAT;
}

uint8_t SF7K_RAMFUNC(fdc_read_msr)(fdc765_t *f)
{
    if (f->in_reset) return 0x00;
    sec_end_poll(f);
    if (f->sec_end) return (uint8_t)(MSR_CB | MSR_EXM | (f->phase == FDC_EXEC_READ ? MSR_DIO : 0));
    /* explicit table in RAM: a switch would be turned by the compiler
       into a constant table in flash */
    static uint8_t msr_tab[7] SF7K_RAMDATA = {
        [FDC_BUSY]        = MSR_CB,
        [FDC_IDLE]        = MSR_RQM,
        [FDC_CMD]         = MSR_RQM | MSR_CB,
        [FDC_EXEC_READ]   = MSR_RQM | MSR_DIO | MSR_EXM | MSR_CB,
        [FDC_EXEC_WRITE]  = MSR_RQM | MSR_EXM | MSR_CB,
        [FDC_EXEC_FORMAT] = MSR_RQM | MSR_EXM | MSR_CB,
        [FDC_RESULT]      = MSR_RQM | MSR_DIO | MSR_CB,
    };
    return (unsigned)f->phase < 7 ? msr_tab[f->phase] : MSR_RQM;
}

/* ---------------------------------------------------------------- result */
static void SF7K_RAMFUNC(result7)(fdc765_t *f, uint8_t st0, uint8_t st1, uint8_t st2)
{
    f->res[0] = st0; f->res[1] = st1; f->res[2] = st2;
    f->res[3] = f->c; f->res[4] = f->h; f->res[5] = f->r; f->res[6] = f->n;
    f->res_len = 7; f->res_pos = 0;
    f->phase = FDC_RESULT;
    f->int_line = true;              /* INT at the start of the result phase */
    logf_(f, "  -> ST0=%02X ST1=%02X ST2=%02X C=%u H=%u R=%u N=%u", st0, st1, st2, f->c, f->h, f->r, f->n);
}

static uint8_t SF7K_RAMFUNC(hdus)(fdc765_t *f) { return (uint8_t)((f->head << 2) | f->drive); }

static bool SF7K_RAMFUNC(drive_ready)(fdc765_t *f, uint8_t d)
{
    return d < FDC_MAX_DRIVES && f->disk[d] && f->disk[d]->data;
}

/* ---------------------------------------------------------------- sectors */
/* prepares the current sector R; returns false (and ends the command) if not found */
static bool SF7K_RAMFUNC(locate_sector)(fdc765_t *f)
{
    sf7k_disk_t *d = f->disk[f->drive];
    uint8_t cyl = f->pcn[f->drive];
    if (f->c != cyl) {
        result7(f, (uint8_t)(ST0_IC_ABN | hdus(f)), ST1_ND, ST2_WC);
        return false;
    }
    uint8_t *p = sf7k_disk_sector(d, cyl, f->head, f->r);
    if (!p || f->n != 1) {
        result7(f, (uint8_t)(ST0_IC_ABN | hdus(f)), ST1_ND, 0);
        return false;
    }
    f->sec = p;
    f->pos = 0;
    f->sec_len = (f->n == 0) ? f->dtl : (128u << f->n);
    return true;
}

/* end of a sector: move to the next one or terminate */
static void SF7K_RAMFUNC(next_sector)(fdc765_t *f)
{
    if (f->phase == FDC_EXEC_WRITE)
        f->disk[f->drive]->dirty_tracks |= (1ull << f->pcn[f->drive]);
    if (f->tc) {                       /* TC: normal termination */
        if (f->r == f->eot) { f->r = 1; f->c++; } else f->r++;
        result7(f, hdus(f), 0, 0);
        return;
    }
    if (f->r == f->eot) {              /* end of cylinder without TC: EN */
        f->r = 1; f->c++;
        result7(f, (uint8_t)(ST0_IC_ABN | hdus(f)), ST1_EN, 0);
        return;
    }
    f->r++;
    if (locate_sector(f)) f->int_line = true;   /* new byte available */
}

void SF7K_RAMFUNC(fdc_tc)(fdc765_t *f)
{
    if (f->phase == FDC_EXEC_READ || f->phase == FDC_EXEC_WRITE) {
        f->tc = true;
        logf_(f, "  TC (pos %u/%u)", (unsigned)f->pos, (unsigned)f->sec_len);
        if (f->sec_end) {
            f->sec_end = false;
            next_sector(f);                 /* tc=true: normal termination */
        } else if (f->pos > 0) {
            /* sector started: the controller completes it (when writing it fills with 00) */
            if (f->phase == FDC_EXEC_WRITE && f->pos < f->sec_len)
                fill(f->sec + f->pos, 0, f->sec_len - f->pos);
            next_sector(f);
        } else {
            /* no byte of sector R transferred: terminate, R stays the next sector */
            result7(f, hdus(f), 0, 0);
        }
    }
}

/* ---------------------------------------------------------------- commands */
static void SF7K_RAMFUNC(start_command)(fdc765_t *f)
{
    uint8_t op = f->cmd[0] & 0x1F;
    f->cmd_count++;
    f->tc = false;
    f->sec_end = false;
    f->drive = f->cmd[1] & 0x03;
    f->head = (f->cmd[1] >> 2) & 1;
    if (f->drive >= FDC_MAX_DRIVES && op != 0x08 && op != 0x03) f->drive = FDC_MAX_DRIVES - 1;

    switch (op) {
    case 0x03: /* SPECIFY */
        logf_(f, "SPECIFY %02X %02X", f->cmd[1], f->cmd[2]);
        f->step_ms = (uint8_t)(16 - (f->cmd[1] >> 4));      /* SRT: 1..16 ms per step (8 MHz clock) */
        f->phase = FDC_IDLE;
        return;

    case 0x04: { /* SENSE DRIVE STATUS */
        uint8_t st3 = hdus(f);
        if (drive_ready(f, f->drive)) {
            st3 |= ST3_RY;
            if (f->disk[f->drive]->write_protect) st3 |= ST3_WP;
        }
        if (f->pcn[f->drive] == 0) st3 |= ST3_T0;
        f->res[0] = st3; f->res_len = 1; f->res_pos = 0; f->phase = FDC_RESULT;
        logf_(f, "SENSE DRIVE STATUS d%u -> ST3=%02X", f->drive, st3);
        return;
    }

    case 0x07: /* RECALIBRATE */
    case 0x0F: { /* SEEK */
        uint8_t target = (op == 0x07) ? 0 : f->cmd[2];
        logf_(f, "%s d%u -> %u", op == 0x07 ? "RECALIBRATE" : "SEEK", f->drive, target);
        uint8_t st0 = (uint8_t)(ST0_SE | hdus(f));
        if (!drive_ready(f, f->drive)) st0 |= ST0_IC_ABN | ST0_NR | (op == 0x07 ? ST0_EC : 0);
        else {
            uint8_t old = f->pcn[f->drive];
            f->pcn[f->drive] = target < SF7K_TRACKS ? target : (uint8_t)(SF7K_TRACKS - 1);
            f->step_count += old > f->pcn[f->drive] ? old - f->pcn[f->drive] : f->pcn[f->drive] - old;
        }
        if (!drive_ready(f, f->drive)) f->pcn[f->drive] = 0;
        f->int_st0[f->drive] = st0;
        f->int_pending[f->drive] = true;
        f->int_line = true;
        f->phase = FDC_IDLE;
        return;
    }

    case 0x08: { /* SENSE INTERRUPT STATUS */
        f->int_line = false;
        if (f->reset_ints) {
            uint8_t d = (uint8_t)(4 - f->reset_ints);
            f->reset_ints--;
            f->res[0] = (uint8_t)(ST0_IC_RDY | d);
            f->res[1] = d < FDC_MAX_DRIVES ? f->pcn[d] : 0;
            f->res_len = 2;
        } else {
            int d;
            for (d = 0; d < FDC_MAX_DRIVES && !f->int_pending[d]; d++) ;
            if (d < FDC_MAX_DRIVES) {
                f->int_pending[d] = false;
                f->res[0] = f->int_st0[d];
                f->res[1] = f->pcn[d];
                f->res_len = 2;
            } else {
                f->res[0] = ST0_IC_INV;    /* no interrupt: "invalid" command */
                f->res_len = 1;
            }
        }
        for (int d = 0; d < FDC_MAX_DRIVES; d++) if (f->int_pending[d]) f->int_line = true;
        if (f->reset_ints) f->int_line = true;
        f->res_pos = 0; f->phase = FDC_RESULT;
        logf_(f, "SENSE INT -> %02X %02X", f->res[0], f->res_len > 1 ? f->res[1] : 0);
        return;
    }

    case 0x0A: { /* READ ID */
        f->c = f->pcn[f->drive]; f->h = f->head; f->n = 1;
        logf_(f, "READ ID d%u", f->drive);
        if (!drive_ready(f, f->drive)) {
            f->r = 1; result7(f, (uint8_t)(ST0_IC_ABN | ST0_NR | hdus(f)), ST1_MA, 0); return;
        }
        f->r = (uint8_t)(f->readid_next % SF7K_SPT + 1);
        f->readid_next++;
        result7(f, hdus(f), 0, 0);
        return;
    }

    case 0x02: /* READ TRACK */
    case 0x06: /* READ DATA */
    case 0x0C: /* READ DELETED DATA */
    case 0x05: /* WRITE DATA */
    case 0x09: /* WRITE DELETED DATA */ {
        f->mt = (f->cmd[0] & 0x80) != 0;
        f->c = f->cmd[2]; f->h = f->cmd[3]; f->r = f->cmd[4]; f->n = f->cmd[5];
        f->eot = f->cmd[6]; f->dtl = f->cmd[8];
        bool wr = (op == 0x05 || op == 0x09);
        logf_(f, "%s d%u C=%u H=%u R=%u N=%u EOT=%u", wr ? "WRITE DATA" : (op == 0x02 ? "READ TRACK" : "READ DATA"),
              f->drive, f->c, f->h, f->r, f->n, f->eot);
        if (!drive_ready(f, f->drive)) {
            result7(f, (uint8_t)(ST0_IC_ABN | ST0_NR | hdus(f)), 0, 0); return;
        }
        if (wr && f->disk[f->drive]->write_protect) {
            result7(f, (uint8_t)(ST0_IC_ABN | hdus(f)), ST1_NW, 0); return;
        }
        if (op == 0x02) f->r = 1;
        f->rw_count++;
        f->phase = wr ? FDC_EXEC_WRITE : FDC_EXEC_READ;
        if (locate_sector(f)) f->int_line = true;
        return;
    }

    case 0x0D: /* FORMAT TRACK */
        f->n = f->cmd[2]; f->fmt_sc = f->cmd[3]; f->fmt_fill = f->cmd[5];
        f->fmt_cnt = 0; f->fmt_bpos = 0;
        logf_(f, "FORMAT TRACK d%u N=%u SC=%u D=%02X (cyl %u)", f->drive, f->n, f->fmt_sc, f->fmt_fill, f->pcn[f->drive]);
        if (!drive_ready(f, f->drive)) { f->c = f->pcn[f->drive]; f->h = f->head; f->r = 1;
            result7(f, (uint8_t)(ST0_IC_ABN | ST0_NR | hdus(f)), 0, 0); return; }
        if (f->disk[f->drive]->write_protect) { f->c = f->pcn[f->drive]; f->h = f->head; f->r = 1;
            result7(f, (uint8_t)(ST0_IC_ABN | hdus(f)), ST1_NW, 0); return; }
        f->phase = FDC_EXEC_FORMAT; f->int_line = true;
        return;

    default: /* invalid command (SCAN too, not used by the SF-7000) */
        logf_(f, "INVALID cmd %02X", f->cmd[0]);
        f->res[0] = ST0_IC_INV; f->res_len = 1; f->res_pos = 0; f->phase = FDC_RESULT;
        return;
    }
}

/* complete command: started now or (defer_cmd) postponed to fdc_service() */
static void SF7K_RAMFUNC(command_ready)(fdc765_t *f)
{
    if (f->defer_cmd) { f->phase = FDC_BUSY; f->cmd_pending = true; }
    else start_command(f);
}

void fdc_service(fdc765_t *f)
{
    if (!f->cmd_pending) return;
    start_command(f);                 /* sets the new phase as the very last thing */
    __sync_synchronize();
    f->cmd_pending = false;
}

void SF7K_RAMFUNC(fdc_write_data)(fdc765_t *f, uint8_t v)
{
    if (f->in_reset) return;
    switch (f->phase) {
    case FDC_IDLE:
        f->cmd[0] = v; f->cmd_pos = 1;
        f->cmd_len = cmd_len_tab[v & 0x1F];
        if (f->cmd_len == 1) command_ready(f); else f->phase = FDC_CMD;
        break;
    case FDC_CMD:
        f->cmd[f->cmd_pos++] = v;
        if (f->cmd_pos >= f->cmd_len) command_ready(f);
        break;
    case FDC_EXEC_WRITE:
        if (f->sec_end) break;
        f->sec[f->pos++] = v;
        f->int_line = true;
        if (f->pos >= f->sec_len) { f->sec_end = true; f->sec_end_polls = 0; f->int_line = false; }
        break;
    case FDC_EXEC_FORMAT:
        f->fmt_buf[f->fmt_bpos++] = v;
        if (f->fmt_bpos == 4) {
            f->fmt_bpos = 0;
            f->c = f->fmt_buf[0]; f->h = f->fmt_buf[1]; f->r = f->fmt_buf[2]; f->n = f->fmt_buf[3];
            uint8_t *p = sf7k_disk_sector(f->disk[f->drive], f->pcn[f->drive], f->head, f->r);
            if (p) fill(p, f->fmt_fill, f->disk[f->drive]->secsize);
            f->disk[f->drive]->dirty_tracks |= (1ull << f->pcn[f->drive]);
            if (++f->fmt_cnt >= f->fmt_sc) result7(f, hdus(f), 0, 0);
        }
        break;
    default:
        break; /* write in the wrong phase: ignored */
    }
}

uint8_t SF7K_RAMFUNC(fdc_read_data)(fdc765_t *f)
{
    if (f->in_reset) return 0xFF;
    uint8_t v = 0xFF;
    switch (f->phase) {
    case FDC_EXEC_READ:
        if (f->sec_end) break;
        v = f->sec[f->pos++];
        f->int_line = true;
        if (f->pos >= f->sec_len) { f->sec_end = true; f->sec_end_polls = 0; f->int_line = false; }
        break;
    case FDC_RESULT:
        v = f->res[f->res_pos++];
        if (f->res_pos == 1) {
            /* reading the first result byte clears INT (unless interrupts are pending) */
            f->int_line = false;
            for (int d = 0; d < FDC_MAX_DRIVES; d++) if (f->int_pending[d]) f->int_line = true;
            if (f->reset_ints) f->int_line = true;
        }
        if (f->res_pos >= f->res_len) f->phase = FDC_IDLE;
        break;
    default:
        break;
    }
    return v;
}
