#include "testing.h"

#include "picture.c"

/* The beginning of a picture, up to its size. */
typedef struct { const char *format; sc_view_t bytes; uint32_t width, height; } sample_t;

enum { SAMPLES = 10 };
static void get_samples(sample_t out[SAMPLES]) {
    const sample_t samples[SAMPLES] = {
        { "PNG", SC_VIEW("\x89PNG\r\n\x1A\n\0\0\0\x0DIHDR\0\0\x01\x02\0\0\0\x03"), 258, 3 },
        { "GIF", SC_VIEW("GIF87a\x02\x01\x03\0"), 258, 3 },
        { "GIF", SC_VIEW("GIF89a\x02\x01\x03\0"), 258, 3 },
        { "BMP", SC_VIEW("BM............\x28\0\0\0\x02\x01\0\0\x03\0\0\0"), 258, 3 },
        { "BMP", SC_VIEW("BM............\x28\0\0\0\x02\x01\0\0\xFD\xFF\xFF\xFF"), 258, 3 },
        { "BMP", SC_VIEW("BM............\x0C\0\0\0\x02\x01\x03\0"), 258, 3 },
        /* a comment that contains the start of another picture, and two filling bytes */
        { "JPEG", SC_VIEW("\xFF\xD8\xFF\xFE\0\x08\xFF\xC0\0\x09..\xFF\xFF\xFF\xC2\0\x0B\x08\0\x03\x01\x02......"), 258, 3 },
        { "WebP", SC_VIEW("RIFF....WEBPVP8X........\x01\x01\0\x02\0\0"), 258, 3 },
        { "WebP", SC_VIEW("RIFF....WEBPVP8L....\x2F\x01\x81\0\0"), 258, 3 },
        { "WebP", SC_VIEW("RIFF....WEBPVP8 .......\x9D\x01\x2A\x02\x41\x03\x80"), 258, 3 }
    };
    memcpy(out, samples, sizeof samples);
}

/* The data is copied to a block of exactly its size. So the address sanitizer notices when
 * somebody reads just one byte too much. */
static SC_OPTIONAL(picture_t) read_copy(sc_view_t data) {
    SC_OPTIONAL(picture_t) p = SC_NONE(picture_t);
    SC_String *copy = sc_string_from_view(data);
    if (copy) p = picture_read(copy->data, copy->length);
    sc_string_free(copy);
    return p;
}

static void test_formats(void) {
    sample_t samples[SAMPLES];
    get_samples(samples);
    for (size_t i = 0; i < SAMPLES; i++) {
        SC_OPTIONAL(picture_t) p = read_copy(samples[i].bytes);
        CHECK(p.has_value);
        if (!p.has_value) { printf("  sample %zu\n", i); continue; }
        CHECK_TEXT(sc_view(p.value.format), samples[i].format);
        CHECK_INT(p.value.width, samples[i].width);
        CHECK_INT(p.value.height, samples[i].height);
    }
}

static void test_others(void) {
    CHECK(!picture_read("", 0).has_value);
    CHECK(!picture_read(NULL, 0).has_value);
    CHECK(!read_copy(SC_VIEW("This is a text, not a picture.")).has_value);
    CHECK(!read_copy(SC_VIEW("GIF89a\0\0\x03\0")).has_value);                  /* no width */
    CHECK(!read_copy(SC_VIEW("\xFF\xD8\xFF\xDA\0\x02\xFF\xC0")).has_value);    /* pixels first */
    CHECK(!read_copy(SC_VIEW("\xFF\xD8\xFF\xE0\0\x01")).has_value);            /* too short */
    CHECK(!read_copy(SC_VIEW("RIFF....WAVEfmt ....")).has_value);              /* a sound */
}

/* A file that was cut off anywhere has no size. */
static void test_cut_off(void) {
    sample_t samples[SAMPLES];
    get_samples(samples);
    for (size_t i = 0; i < SAMPLES; i++) {
        /* The JPEG ends with a few bytes that do not matter for the size. */
        size_t needed = samples[i].bytes.length - (samples[i].format[0] == 'J' ? 6 : 0);
        for (size_t size = 0; size < needed; size++)
            CHECK(!read_copy(sc_view_slice(samples[i].bytes, 0, size)).has_value);
    }
}

static void test_damaged(void) {
    sample_t samples[SAMPLES];
    get_samples(samples);
    for (int round = 0; round < 20000; round++) {
        char      bytes[64];
        sc_view_t from = samples[test_random(SAMPLES)].bytes;
        memcpy(bytes, from.data, from.length);
        for (int i = 0; i < 3; i++) bytes[test_random((uint32_t)from.length)] = (char)test_random(256);
        SC_OPTIONAL(picture_t) p = read_copy(sc_view_n(bytes, from.length));
        CHECK(!p.has_value || (p.value.width > 0 && p.value.height > 0));
    }
}

int main(void) {
    RUN(test_formats);
    RUN(test_others);
    RUN(test_cut_off);
    RUN(test_damaged);
    return TEST_RESULT();
}
