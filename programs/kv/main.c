#include <stdio.h>
#include <string.h>

#include "kv.h"

#include "sc_file.h"
#include "sc_raii.h"
#include "sc_string.h"

static void print(sc_view_t text) { (void)fwrite(text.data, 1, text.length, stdout); }

static int is(const char *word, const char *command, int argc, int expected) {
    return argc == expected && strcmp(word, command) == 0;
}

static int run(kv_t *kv, int argc, char **argv) {
    const char *command = argv[2];
    sc_view_t   key     = sc_view(argc > 3 ? argv[3] : "");
    if (is(command, "get", argc, 4)) {
        SC_OPTIONAL(kv_value) value = kv_get(kv, key);
        if (!value.has_value) return KV_NOT_FOUND;
        print(value.value);
        printf("\n");
    } else if (is(command, "list", argc, 3)) {
        for (uint32_t i = 0; i < kv->index.count; i++) {
            sc_view_t name = kv->index.entries[i].key;
            print(name);
            printf(" = ");
            print(SC_UNWRAP(kv_value, kv_get(kv, name)));
            printf("\n");
        }
    } else if (is(command, "set", argc, 5)) {
        return kv_set(kv, key, sc_view(argv[4]));
    } else if (is(command, "remove", argc, 4)) {
        return kv_remove(kv, key);
    } else if (is(command, "compact", argc, 3)) {
        size_t before = sc_memfile_size(&kv->file);
        int    rc     = kv_compact(kv, argv[1]);
        if (rc == KV_OK) printf("%zu bytes, before %zu\n", sc_memfile_size(&kv->file), before);
        return rc;
    }
    return KV_OK;
}

static int is_command(int argc, char **argv) {
    return argc > 2 && (is(argv[2], "get", argc, 4) || is(argv[2], "list", argc, 3) ||
                        is(argv[2], "set", argc, 5) || is(argv[2], "remove", argc, 4) ||
                        is(argv[2], "compact", argc, 3));
}

int main(int argc, char **argv) {
    kv_t           kv        = { 0 };
    sc_file_lock_t lock      = { 0 };
    char          *lock_path = NULL;
    int            status    = 1, rc;

    if (!is_command(argc, argv)) {
        fprintf(stderr, "kv FILE set KEY VALUE\n"
                        "kv FILE get KEY\n"
                        "kv FILE remove KEY\n"
                        "kv FILE list\n"
                        "kv FILE compact          remove old values from the file\n");
        return 2;
    }
    SC_SCOPE {
        lock_path = sc_cstr_concat(argv[1], ".lock");
        if (!lock_path || sc_file_lock(&lock, lock_path) != SC_FILE_OK) {
            fprintf(stderr, "kv: another program uses %s\n", argv[1]);
            SC_LEAVE;
        }
        rc = kv_open(&kv, argv[1]);
        if (rc == KV_OK) rc = run(&kv, argc, argv);
        if (rc != KV_OK) { fprintf(stderr, "kv: %s\n", kv_message(rc)); SC_LEAVE; }
        status = 0;
    } SC_FINALLY {
        kv_close(&kv);
        sc_file_unlock(&lock);
        FREE(lock_path);
    }
    return status;
}
