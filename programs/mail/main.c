#include <stdio.h>

#include "mail.h"

#include "sc_arena.h"
#include "sc_file.h"
#include "sc_memfile.h"
#include "sc_utf8.h"
#include "sc_vec.h"

/* A mail comes from a stranger. Control characters in it could change the title of the
 * terminal, or the lines above. */
static void print(sc_view_t text) {
    uint32_t c;
    while (sc_utf8_next(&text, &c)) {
        char bytes[4];
        size_t length = sc_utf8_encode(c, bytes);
        if (c == '\n' || c == '\t' || (c >= 32 && (c < 127 || c >= 160)))
            (void)fwrite(bytes, 1, length, stdout);
    }
}

static void print_people(const char *title, const mail_person_t *people) {
    for (size_t i = 0; i < SC_VEC_LEN(people); i++) {
        printf("%-9s", i == 0 ? title : "");
        print(people[i].name);
        printf(people[i].name.length ? " <" : "<");
        print(people[i].address);
        printf(">\n");
    }
}

static void show(const mail_t *mail) {
    print_people("From:", mail->from);
    print_people("To:", mail->to);
    print_people("Cc:", mail->cc);
    printf("Date:    ");
    print(mail->date);
    printf("\nSubject: ");
    print(mail->subject);
    printf("\n");
    for (size_t i = 0; i < SC_VEC_LEN(mail->parts); i++) {
        const mail_part_t *part = &mail->parts[i];
        printf("\n[%zu] ", i + 1);
        print(part->type);
        if (part->file_name.length > 0) { printf(", file "); print(part->file_name); }
        printf(", %zu bytes\n", part->content.length);
        if (part->file_name.length == 0 && sc_view_equal(part->type, SC_VIEW("text/plain"))) {
            print(part->content);
            if (!sc_view_ends_with(part->content, SC_VIEW("\n"))) printf("\n");
        }
    }
}

static int save(const mail_t *mail, const char *number, const char *path) {
    uint64_t n;
    if (sc_view_to_u64(sc_view(number), &n) != 0 || n < 1 || n > SC_VEC_LEN(mail->parts)) {
        fprintf(stderr, "mail: there is no part %s\n", number);
        return 1;
    }
    sc_view_t content = SC_VEC_AT(mail->parts, (size_t)n - 1).content;
    if (sc_file_save(path, content.data, content.length) != SC_FILE_OK) {
        fprintf(stderr, "mail: cannot write %s\n", path);
        return 1;
    }
    printf("%zu bytes saved as %s\n", content.length, path);
    return 0;
}

int main(int argc, char **argv) {
    sc_memfile_t file;
    sc_arena_t   arena;
    mail_t       mail;
    int          rc = MAIL_NO_MEMORY, status = 1;

    if (argc != 2 && argc != 4) {
        fprintf(stderr, "mail FILE                show an e-mail\n"
                        "mail FILE NUMBER PATH    save one of its parts, such as an attachment\n");
        return 2;
    }
    if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
        fprintf(stderr, "mail: cannot read %s\n", argv[1]);
        return 1;
    }
    if (sc_arena_init(&arena, 64 * 1024) == 0) {
        sc_view_t text = sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file));
        SC_WITH_ARENA(&arena) { rc = mail_parse(&mail, text); }
        if      (rc == MAIL_NOT_A_MAIL) fprintf(stderr, "mail: %s is not an e-mail\n", argv[1]);
        else if (rc != MAIL_OK)         fprintf(stderr, "mail: not enough memory\n");
        else if (argc == 4)             status = save(&mail, argv[2], argv[3]);
        else                            { show(&mail); status = 0; }
        sc_arena_destroy(&arena);       /* all lists and texts of the mail */
    }
    (void)sc_memfile_close(&file);
    return status;
}
