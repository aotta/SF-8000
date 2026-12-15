#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "sf7k_boot.h"

/* copies line n (from 0) of a text, without leading/trailing spaces or \r */
static bool get_line(const char *txt, int n, char *out, size_t size)
{
    if (!txt) return false;
    while (n > 0 && *txt) { if (*txt++ == '\n') n--; }
    if (n > 0 || !*txt) return false;
    while (*txt == ' ' || *txt == '\t') txt++;
    size_t len = 0;
    while (txt[len] && txt[len] != '\n' && txt[len] != '\r') len++;
    while (len && (txt[len - 1] == ' ' || txt[len - 1] == '\t')) len--;
    if (len == 0 || len >= size) return false;
    memcpy(out, txt, len); out[len] = 0;
    return true;
}

/* looks for "key = value" in an ini file (no mandatory sections, # and ; comments) */
static bool ini_get(const char *ini, const char *key, char *out, size_t size)
{
    char line[BOOT_NAME_MAX + 32];
    if (!ini) return false;
    for (int n = 0; n < 500; n++) {
        if (!get_line(ini, n, line, sizeof line)) continue;   /* empty lines or past the end */
        if (line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        char *k = line, *ke = eq;
        while (ke > k && (ke[-1] == ' ' || ke[-1] == '\t')) ke--;
        if ((size_t)(ke - k) != strlen(key)) continue;
        bool same = true;
        for (size_t i = 0; i < strlen(key); i++)
            if (tolower((unsigned char)k[i]) != tolower((unsigned char)key[i])) { same = false; break; }
        if (!same) continue;
        char *v = eq + 1;
        while (*v == ' ' || *v == '\t') v++;
        if (!*v || strlen(v) >= size) return false;
        strcpy(out, v);
        return true;
    }
    return false;
}

static int find_name(const char *const *names, int count, const char *name)
{
    for (int i = 0; i < count; i++) {
        const char *a = names[i], *b = name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (!*a && !*b) return i;
    }
    return -1;
}

static bool contains_basic(const char *s)
{
    for (; *s; s++)
        if (!strncmp(s, "BASIC", 5) || !strncmp(s, "basic", 5) || !strncmp(s, "Basic", 5)) return true;
    return false;
}

int boot_select(int drive, const char *const *names, int count,
                const char *last_txt, const char *config_ini,
                boot_is_system_fn is_system, void *ctx)
{
    char name[BOOT_NAME_MAX];
    int i;

    if (get_line(last_txt, drive, name, sizeof name) && strcmp(name, "-") && (i = find_name(names, count, name)) >= 0)
        return i;

    char key[16]; snprintf(key, sizeof key, "default%d", drive);
    if (ini_get(config_ini, key, name, sizeof name) && (i = find_name(names, count, name)) >= 0)
        return i;

    if (drive != 0 || count == 0) return -1;
    for (i = 0; i < count; i++) if (contains_basic(names[i]) && (!is_system || is_system(i, ctx))) return i;
    if (is_system) for (i = 0; i < count; i++) if (is_system(i, ctx)) return i;
    return 0;
}

void boot_make_last(char *out, size_t size, const char *drive0, const char *drive1)
{
    snprintf(out, size, "%s\r\n%s\r\n", drive0 && *drive0 ? drive0 : "-", drive1 && *drive1 ? drive1 : "-");
}
