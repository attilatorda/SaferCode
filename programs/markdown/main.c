#include <stdio.h>

#include "markdown.h"

#include "sc_file.h"
#include "sc_memfile.h"

int main(int argc, char **argv) {
    sc_memfile_t        file;
    sc_string_builder_t sb;
    int                 status = 1;

    if (argc != 2 && argc != 3) {
        fprintf(stderr, "markdown FILE         show a Markdown text as HTML\n"
                        "markdown FILE PATH    write it to a file\n");
        return 2;
    }
    if (sc_memfile_map(&file, argv[1]) != SC_MEMFILE_OPEN_OK) {
        fprintf(stderr, "markdown: cannot read %s\n", argv[1]);
        return 1;
    }
    sc_sb_init(&sb, sc_memfile_size(&file) + sc_memfile_size(&file) / 4);
    markdown_to_html(&sb, sc_view_n((const char*)sc_memfile_data(&file), sc_memfile_size(&file)));
    SC_String *html = sc_sb_finish(&sb);
    if (!html) fprintf(stderr, "markdown: not enough memory\n");
    else if (argc == 2) status = fwrite(html->data, 1, html->length, stdout) != html->length;
    else if (sc_file_save(argv[2], html->data, html->length) == SC_FILE_OK) status = 0;
    else fprintf(stderr, "markdown: cannot write %s\n", argv[2]);
    sc_string_free(html);
    (void)sc_memfile_close(&file);
    return status;
}
