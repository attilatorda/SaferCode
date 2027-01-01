/*
 * Tutorial solution: a config file reader.
 *
 * The file is loaded in one go and then only looked at through views. The
 * settings that are kept go into an arena, so there is one thing to free.
 */
#include <stdio.h>

#include "sc_arena.h"
#include "sc_memfile.h"
#include "sc_view.h"

typedef struct setting {
    struct setting *next;
    const char     *key, *value;
} setting_t;

typedef struct {
    sc_arena_t arena;       /* owns every setting */
    setting_t *first;
} config_t;

/* One line: "key = value", a # comment, or nothing. 0 if it is fine. */
static int parse_line(config_t *config, sc_view_t line) {
    sc_view_t key, value = sc_view_trim(line);
    if (value.length == 0 || value.data[0] == '#') return 0;
    if (!sc_view_contains(value, SC_VIEW("="))) return -1;

    sc_view_split(&value, SC_VIEW("="), &key);     /* value keeps the rest */
    key   = sc_view_trim(key);
    value = sc_view_trim(value);
    if (key.length == 0) return -1;

    setting_t *s = NULL;
    SC_WITH_ARENA(&config->arena) {
        s = NEW(setting_t);
        if (!s) break;
        s->key   = sc_cstr_from_view(key);
        s->value = sc_cstr_from_view(value);
        if (!s->key || !s->value) s = NULL;
    }
    if (!s) return -1;
    s->next = config->first;
    config->first = s;
    return 0;
}

static void config_free(config_t *config) {
    sc_arena_destroy(&config->arena);
    config->first = NULL;
}

/* 0, or the number of the first bad line, or -1 if the file cannot be read. */
static int config_load(config_t *config, const char *path) {
    sc_memfile_t file;
    int line_number = 0, bad_line = 0;
    config->first = NULL;
    if (sc_arena_init(&config->arena, 1024) != 0) return -1;
    if (sc_memfile_load(&file, path) != SC_MEMFILE_OPEN_OK) {
        config_free(config);
        return -1;
    }

    sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file)), line;
    while (bad_line == 0 && sc_view_line(&text, &line)) {
        line_number++;
        if (parse_line(config, line) != 0) bad_line = line_number;
    }

    /* The settings are copies, so the file can go. */
    sc_memfile_discard(&file);
    if (bad_line) config_free(config);
    return bad_line;
}

static const char *config_get(const config_t *config, const char *key) {
    for (const setting_t *s = config->first; s; s = s->next)
        if (strcmp(s->key, key) == 0) return s->value;
    return NULL;
}

int main(void) {
    static const char good[] = "# server\nhost = localhost\nport=8080\n\n  motto = a = b  \n";
    static const char bad[]  = "host = localhost\nport 8080\n";
    const char *path = "tutorial05.cfg";
    config_t config;
    int64_t port = 0;

    if (sc_file_save(path, good, sizeof good - 1) != SC_FILE_OK) return 1;
    if (config_load(&config, path) != 0) return 1;
    printf("host  = %s\n", config_get(&config, "host"));
    if (sc_view_to_i64(sc_view(config_get(&config, "port")), &port) == 0)
        printf("port  = %d\n", (int)port);
    printf("motto = %s\n", config_get(&config, "motto"));
    printf("other = %s\n", config_get(&config, "other") ? "set" : "not set");
    config_free(&config);

    if (sc_file_save(path, bad, sizeof bad - 1) != SC_FILE_OK) return 1;
    printf("bad file: error in line %d\n", config_load(&config, path));
    (void)remove(path);
    printf("no file:  %d\n", config_load(&config, path));
    return 0;
}
