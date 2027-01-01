#include "ps2_ui.h"
#include "dc_labels.h"
#include "dc_misprints.h"
#include "disc_read.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_BASE 0x38CEE0u
#define UI_END 0x4CB000u
/* Glyph data of the Shift-JIS fonts (FONT_ENTRIES 0..3), which get_font never
 * selects in any of the five languages: 840 KB that need not stay resident. */
#define UI_SKIP_BASE 0x3A9F40u
#define UI_SKIP_END 0x47BDE0u
#define UI_LOW_SIZE (UI_SKIP_BASE - UI_BASE)
#define UI_HIGH_SIZE (UI_END - UI_SKIP_END)

#define STRING_IDS 0x47BF80u
#define STRING_PTRS 0x47E7C0u
#define STRING_COUNT 0x1419u /* func_00225660 searches [0, 0x1418] */
#define FONT_ENTRIES 0x47BDE0u
#define FONT_HANDLES 0x3A9EE8u
#define FONT_CLUT 0x392F50u
#define FLAG_TABLE 0x484D20u
#define FLAG_TABLE_TUTORIAL 0x485020u

static uint8_t *ui_data;
static uint8_t *language_data;
static size_t language_size;
static int current_language;
static char language_labels[PS2_LANGUAGE_COUNT][PS2_LANGUAGE_ROWS][64];
static char title_labels[PS2_LANGUAGE_COUNT][64];
static int language_menu_ready;

static const struct {
    const char *code;
    uint32_t ids, pointers, count;
} language_tables[PS2_LANGUAGE_COUNT] = {
    {"EN", 0x47BF80u, 0x47E7C0u, 5145},
    {"FR", 0x47C0C0u, 0x47E8F0u, 5137},
    {"GR", 0x47BFC0u, 0x47E7F0u, 5137},
    {"IT", 0x47C080u, 0x47E8A0u, 5136},
    {"SP", 0x47C080u, 0x47E8A0u, 5136}
};

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

int ps2_ui_loaded(void) {
    return ui_data != NULL;
}

static int keyboard_accent_index(unsigned letter) {
    static const char letters[] = "acdeinopsuy";
    unsigned lower = letter >= 'A' && letter <= 'Z' ? letter + 32 : letter;
    for(unsigned i = 0; i < sizeof letters - 1; ++i)
        if(lower == (unsigned char)letters[i])
            return (int)i;
    return -1;
}

int ps2_ui_keyboard_key(int page, unsigned accent, int column, int row) {
    static const uint32_t tables[] = {0x489CC0, 0x489C20, 0x489D60};
    const uint8_t *p;
    uint32_t address;
    if(page < 0 || page > 2 || column < 0 || column >= 15 || row < 0 || row >= 5) {
        fprintf(stderr, "ps2 UI: invalid keyboard cell\n");
        return -1;
    }
    if(accent != 0) {
        int index = keyboard_accent_index(accent);
        if(index < 0) {
            fprintf(stderr, "ps2 UI: invalid keyboard accent page\n");
            return -1;
        }
        if(row != 0)
            return 0;
        address = 0x489E00 + (unsigned)index * 64 +
                  (accent >= 'A' && accent <= 'Z' ? 32 : 0) + (unsigned)column * 2;
    } else {
        address = tables[page] + (unsigned)(row * 15 + column) * 2;
    }
    p = ps2_ui_ptr(address, 2);
    if(p == NULL) {
        fprintf(stderr, "ps2 UI: original keyboard table unavailable\n");
        return -1;
    }
    return rd16(p);
}

int ps2_ui_keyboard_resource(int page, unsigned accent) {
    static const unsigned normal[] = {5, 4, 0x34};
    unsigned entry;
    const uint8_t *p;
    if(page < 0 || page > 2) {
        fprintf(stderr, "ps2 UI: invalid keyboard page\n");
        return -1;
    }
    if(accent != 0) {
        int index = keyboard_accent_index(accent);
        if(index < 0) {
            fprintf(stderr, "ps2 UI: invalid keyboard accent resource\n");
            return -1;
        }
        entry = 6 + (unsigned)index * 2 +
                (accent >= 'A' && accent <= 'Z' ? 0 : 1);
    } else {
        entry = normal[page];
    }
    p = ps2_ui_ptr(0x392CD0 + entry * 4, 4);
    if(p == NULL || rd32(p) >= 200) {
        fprintf(stderr, "ps2 UI: original keyboard resource table unavailable\n");
        return -1;
    }
    return (int)rd32(p);
}

static void fix_accents(void);

enum { MISPRINT_ROOM = 5120 }; /* for the corrected texts of a language */

int ps2_ui_load(const char *elf_path) {
    uint8_t ehdr[52], phdr[32];
    FILE *f;
    uint32_t phoff, offset, vaddr, filesz;
    uint8_t *data;

    if(ui_data != NULL)
        return 0;
    f = fopen(elf_path, "rb");
    if(f == NULL)
        return -1;
    if(setvbuf(f, NULL, _IONBF, 0) != 0)
        goto fail;
    if(fread(ehdr, 1, sizeof(ehdr), f) != sizeof(ehdr) || memcmp(ehdr, "\177ELF", 4) != 0)
        goto fail;
    phoff = rd32(ehdr + 0x1C);
    if(fseek(f, (long)phoff, SEEK_SET) != 0 || fread(phdr, 1, sizeof(phdr), f) != sizeof(phdr))
        goto fail;
    offset = rd32(phdr + 4);
    vaddr = rd32(phdr + 8);
    filesz = rd32(phdr + 16);
    if(rd32(phdr) != 1u || vaddr > UI_BASE || UI_END - vaddr > filesz)
        goto fail;
    data = malloc(UI_LOW_SIZE + UI_HIGH_SIZE);
    if(data == NULL)
        goto fail;
    if(disc_read_exact(f, offset + (UI_BASE - vaddr), data, UI_LOW_SIZE) != 0 ||
       disc_read_exact(f, offset + (UI_SKIP_END - vaddr), data + UI_LOW_SIZE,
                       UI_HIGH_SIZE) != 0) {
        free(data);
        goto fail;
    }
    fclose(f);
    ui_data = data;
    fix_accents();
    return 0;
fail:
    fclose(f);
    return -1;
}

void ps2_ui_unload(void) {
    free(ui_data);
    ui_data = NULL;
    free(language_data);
    language_data = NULL;
    language_size = 0;
    current_language = 0;
    language_menu_ready = 0;
}

static int ui_error(const char *message) {
    fprintf(stderr, "ps2 UI: %s\n", message);
    return -1;
}

static int elf_segment(FILE *f, uint32_t *offset, uint32_t *address,
                        uint32_t *size) {
    uint8_t header[52], segment[32];
    if(disc_read_exact(f, 0, header, sizeof header) != 0 ||
       memcmp(header, "\177ELF\1\1", 6) != 0 ||
       rd16(header + 16) != 2 || rd16(header + 18) != 8 ||
       disc_read_exact(f, rd32(header + 28), segment, sizeof segment) != 0 ||
       rd32(segment) != 1)
        return -1;
    *offset = rd32(segment + 4);
    *address = rd32(segment + 8);
    *size = rd32(segment + 16);
    if(*size > 8u * 1024u * 1024u ||
       *address > UINT32_MAX - *size || *offset > UINT32_MAX - *size)
        return -1;
    return 0;
}

const char *ps2_ui_language_code(int language) {
    return language >= 0 && language < PS2_LANGUAGE_COUNT
        ? language_tables[language].code : NULL;
}

int ps2_ui_language(void) {
    return current_language;
}

const char *ps2_ui_language_label(int language, int row) {
    if(!language_menu_ready || language < 0 || language >= PS2_LANGUAGE_COUNT ||
       row < 0 || row >= PS2_LANGUAGE_ROWS)
        return NULL;
    return language_labels[language][row];
}

const char *ps2_ui_title_label(void) {
    return language_menu_ready ? title_labels[current_language] : NULL;
}

int ps2_ui_load_language_menu(const char *boot_elf) {
    char labels[PS2_LANGUAGE_COUNT][PS2_LANGUAGE_ROWS][64];
    char titles[PS2_LANGUAGE_COUNT][64];
    uint32_t offset, address, size;
    int ok = 0;
    FILE *f = boot_elf != NULL ? fopen(boot_elf, "rb") : NULL;
    if(f == NULL)
        return ui_error("cannot open original language bootstrap");
    if(elf_segment(f, &offset, &address, &size) < 0 ||
       address > 0x245D60u || address + size < 0x283380u)
        goto done;
    for(unsigned language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        uint8_t ids[66], pointers[132];
        unsigned found = 0;
        if(disc_read_exact(f, offset + 0x245D60u + language * 80u - address,
                            ids, sizeof ids) != 0 ||
           disc_read_exact(f, offset + 0x245EF0u + language * 144u - address,
                            pointers, sizeof pointers) != 0)
            goto done;
        for(unsigned i = 0; i < 33; ++i) {
            unsigned id = rd16(ids + i * 2u);
            uint32_t pointer = rd32(pointers + i * 4u);
            unsigned bit;
            char *text;
            if(id == 60000) {
                bit = 1u << PS2_LANGUAGE_ROWS;
                text = titles[language];
            } else if(id >= 51000 && id < 51000 + PS2_LANGUAGE_ROWS) {
                bit = 1u << (id - 51000);
                text = labels[language][id - 51000];
            } else {
                continue;
            }
            if(pointer < address || pointer > address + size - 64u ||
               disc_read_exact(f, offset + pointer - address, text, 64) != 0 ||
               memchr(text, 0, 64) == NULL || text[0] == 0 || (found & bit) != 0)
                goto done;
            found |= bit;
        }
        if(found != 127u)
            goto done;
    }
    memcpy(language_labels, labels, sizeof labels);
    memcpy(title_labels, titles, sizeof titles);
    language_menu_ready = 1;
    ok = 1;
done:
    fclose(f);
    return ok ? 0 : ui_error("invalid original language bootstrap tables");
}

/* Writes the corrected texts behind the table, in the room there is, and points
 * to them. Returns its new size. */
static uint32_t fix_misprints(uint8_t *data, uint32_t size, uint32_t room, int language,
                              uint32_t pointers) {
    const uint32_t base = language_tables[language].ids, count = language_tables[language].count;
    uint32_t last = 0;
    for(unsigned i = 0; i < sizeof dc_misprints / sizeof *dc_misprints; ++i) {
        const char *from = dc_misprints[i].from, *to = dc_misprints[i].to, *text, *at;
        uint32_t k = 0, length, end;
        uint8_t *slot;
        if(dc_misprints[i].language != language)
            continue;
        while(k < count && rd16(data + k * 2u) != dc_misprints[i].id)
            ++k;
        if(k == count)
            continue;
        slot = data + pointers + k * 4u;
        text = (const char *)data + rd32(slot) - base;
        at = strstr(text, from);
        length = (uint32_t)strlen(text);
        if(at == NULL || size + length + strlen(to) + 1u > room)
            continue;
        if(last == 0 || text != (const char *)data + last) { /* a second one of a text goes there */
            last = size;
            memcpy(data + last, text, length + 1u);
            at = (const char *)data + last + (at - text);
        }
        end = (uint32_t)((const uint8_t *)at - data);
        memmove(data + end + strlen(to), at + strlen(from), strlen(at + strlen(from)) + 1u);
        memcpy(data + end, to, strlen(to));
        size = last + (uint32_t)strlen((const char *)data + last) + 1u;
        for(int b = 0; b < 4; ++b)
            slot[b] = (uint8_t)((base + last) >> (8 * b));
    }
    return size;
}

int ps2_ui_select_language(const char *directory, int language) {
    uint32_t offset, address, size, base, pointers, count;
    uint8_t *data = NULL;
    char path[512];
    int ok = 0, length;
    FILE *f;
    if(directory == NULL || language < 0 || language >= PS2_LANGUAGE_COUNT)
        return ui_error("invalid language selection");
    length = snprintf(path, sizeof path, "%s/%s.ELF", directory,
                        language_tables[language].code);
    if(length < 0 || (size_t)length >= sizeof path)
        return ui_error("language path too long");
    f = fopen(path, "rb");
    if(f == NULL)
        return ui_error("cannot open selected language ELF");
    base = language_tables[language].ids;
    pointers = language_tables[language].pointers - base;
    count = language_tables[language].count;
    if(elf_segment(f, &offset, &address, &size) < 0 ||
       base < address || base - address > size ||
       (size -= base - address) > 1024u * 1024u ||
       size < pointers + count * 4u)
        goto done;
    data = malloc(size + MISPRINT_ROOM);
    if(data == NULL || disc_read_exact(f, offset + base - address, data, size) != 0)
        goto done;
    for(uint32_t i = 0; i < count; ++i) {
        uint32_t pointer = rd32(data + pointers + i * 4u);
        if(pointer < base + pointers + count * 4u || pointer - base >= size ||
           memchr(data + pointer - base, 0, size - (pointer - base)) == NULL)
            goto done;
    }
    size = fix_misprints(data, size, size + MISPRINT_ROOM, language, pointers);
    free(language_data);
    language_data = data;
    language_size = size;
    current_language = language;
    data = NULL;
    ok = 1;
done:
    free(data);
    fclose(f);
    return ok ? 0 : ui_error("invalid selected language tables or allocation failure");
}

const uint8_t *ps2_ui_ptr(uint32_t vaddr, size_t len) {
    if(ui_data == NULL || vaddr < UI_BASE || vaddr >= UI_END || len > UI_END - vaddr)
        return NULL;
    if(vaddr >= UI_SKIP_END)
        return ui_data + UI_LOW_SIZE + (vaddr - UI_SKIP_END);
    if(vaddr >= UI_SKIP_BASE || len > UI_SKIP_BASE - vaddr) {
        fprintf(stderr, "ps2 UI: unloaded Shift-JIS glyph range at 0x%lx\n",
                (unsigned long)vaddr);
        return NULL;
    }
    return ui_data + (vaddr - UI_BASE);
}

static const char *c_string(uint32_t vaddr) {
    const uint8_t *p = ps2_ui_ptr(vaddr, 1);
    size_t room;
    if(p == NULL)
        return "";
    room = (vaddr < UI_SKIP_BASE ? UI_SKIP_BASE : UI_END) - vaddr;
    return memchr(p, 0, room) != NULL ? (const char *)p : "";
}

const char *ps2_ui_string(unsigned id) {
    uint32_t base = language_tables[current_language].ids;
    const uint8_t *ids = language_data != NULL ? language_data
        : ps2_ui_ptr(STRING_IDS, STRING_COUNT * 2u);
    const uint8_t *ptrs = language_data != NULL
        ? language_data + language_tables[current_language].pointers - base
        : ps2_ui_ptr(STRING_PTRS, STRING_COUNT * 4u);
    const char *label = dc_label_text(id, current_language);
    int lo = 0, hi = (int)(language_data != NULL
        ? language_tables[current_language].count : STRING_COUNT) - 1;
    if(ids == NULL || ptrs == NULL)
        return "";
    if(label != NULL)
        return label;
    while(lo <= hi) {
        int mid = (lo + hi) >> 1;
        unsigned v = rd16(ids + mid * 2);
        if(v < id)
            lo = mid + 1;
        else if(v > id)
            hi = mid - 1;
        else {
            uint32_t pointer = rd32(ptrs + mid * 4);
            if(language_data == NULL)
                return c_string(pointer);
            return pointer >= base && pointer - base < language_size
                ? (const char *)language_data + pointer - base : "";
        }
    }
    return "";
}

typedef struct {
    uint32_t glyph_table, glyph_data, metrics, offsets;
    int w, h, overlap;
} font_t;

int ps2_ui_font_entry(int font_num) {
    /* func_00185810 jump table 0x491A00: panel font number -> font handle. */
    static const int handle_of_num[6] = {1, 2, 0, 5, 4, 3};
    const uint8_t *rec;
    if(font_num < 0 || font_num > 5)
        font_num = 0;
    rec = ps2_ui_ptr(FONT_HANDLES + 12u * (uint32_t)handle_of_num[font_num], 12);
    return rec != NULL ? (int)rd32(rec) : -1;
}

static int get_font(int font_num, font_t *out) {
    int entry = ps2_ui_font_entry(font_num);
    const uint8_t *e;
    if(entry < 4 || entry > 8) /* entries 0..3 are Shift-JIS */
        return -1;
    e = ps2_ui_ptr(FONT_ENTRIES + 32u * (uint32_t)entry, 32);
    if(e == NULL)
        return -1;
    out->glyph_table = rd32(e + 8);
    out->glyph_data = rd32(e + 0xC);
    out->w = e[0x10];
    out->h = e[0x11];
    out->overlap = e[0x12];
    out->metrics = rd32(e + 0x14);
    out->offsets = rd32(e + 0x18);
    return 0;
}

/* func_0021FEE0: ranges {first, last, glyph_base, pad} ending at first 0xFFFF. */
static int glyph_index(const font_t *font, unsigned c) {
    /* Every letter is asked for up to three times in each frame. */
    static struct { uint32_t table; uint16_t code, glyph; } known[128];
    const unsigned slot = (c ^ font->glyph_table >> 3) & 127u;
    uint32_t a = font->glyph_table;
    if(known[slot].table == a && known[slot].code == c)
        return known[slot].glyph;
    for(;;) {
        const uint8_t *r = ps2_ui_ptr(a, 8);
        unsigned first, last;
        if(r == NULL)
            return -1;
        first = rd16(r);
        last = rd16(r + 2);
        if(first == 0xFFFFu)
            return -1;
        if(c >= first && c <= last) {
            const unsigned glyph = rd16(r + 4) + (c - first);
            if(glyph <= 0xFFFFu) {
                known[slot].table = font->glyph_table;
                known[slot].code = (uint16_t)c;
                known[slot].glyph = (uint16_t)glyph;
            }
            return (int)glyph;
        }
        a += 8;
    }
}

static const uint8_t *glyph_metrics(const font_t *font, unsigned c) {
    int g = glyph_index(font, c);
    return g < 0 ? NULL : ps2_ui_ptr(font->metrics + 4u * (uint32_t)g, 4);
}

/* The picture of a letter: 4 bits for each point, the low ones first. */
static uint8_t *glyph_picture(const font_t *font, unsigned c, int *w, int *h) {
    const int g = glyph_index(font, c);
    const uint8_t *m = g < 0 ? NULL : ps2_ui_ptr(font->metrics + 4u * (uint32_t)g, 4);
    const uint8_t *o = g < 0 ? NULL : ps2_ui_ptr(font->offsets + 4u * (uint32_t)g, 4);
    if(m == NULL || o == NULL)
        return NULL;
    *w = (m[0] + 1) & ~1;
    *h = m[1];
    return (uint8_t *)ps2_ui_ptr(font->glyph_data + rd32(o), (size_t)(*w * *h) / 2u);
}

/* The points of a row that are ink (1 and 2), not its edge (3), as bits. */
static uint32_t ink_row(const uint8_t *picture, int w, int y) {
    uint32_t bits = 0;
    for(int x = 0; x < w && x < 32; ++x) {
        const unsigned v = picture[(y * w + x) / 2] >> (x & 1 ? 4 : 0) & 15u;
        if(v == 1 || v == 2)
            bits |= 1u << x;
    }
    return bits;
}

/* 1 when the accent of a letter goes up to the right, -1 to the left, 0 neither. */
static int accent_side(const font_t *font, unsigned c) {
    int w, h, y = 0;
    const uint8_t *p = glyph_picture(font, c, &w, &h);
    uint32_t up, down;
    if(p == NULL)
        return 0;
    while(y < h && ink_row(p, w, y) == 0)
        ++y;
    if(y + 1 >= h)
        return 0;
    up = ink_row(p, w, y);
    down = ink_row(p, w, y + 1);
    if(up > down && (up & (0u - up)) > (down & (0u - down)))
        return 1;
    return up < down && (up & (0u - up)) < (down & (0u - down)) ? -1 : 0;
}

static void exchange_words(uint32_t table, int a, int b) {
    uint8_t *p = (uint8_t *)ps2_ui_ptr(table + 4u * (uint32_t)a, 4);
    uint8_t *q = (uint8_t *)ps2_ui_ptr(table + 4u * (uint32_t)b, 4);
    for(int i = 0; p != NULL && q != NULL && i < 4; ++i) {
        const uint8_t v = p[i];
        p[i] = q[i];
        q[i] = v;
    }
}

/* The space of the smallest letters is 3 dots, and on a television the words look
 * joined: it is given 4. */
static void widen_space(const font_t *font) {
    uint8_t *m = (uint8_t *)glyph_metrics(font, ' ');
    if(m != NULL && m[0] + m[2] - font->overlap == 3)
        ++m[2];
}

/* Two faults of the letters of the disc, which the original shows. In the large
 * fonts the pictures of o grave and o acute are exchanged. In the small ones the
 * U with diaeresis has a tilde: it takes the dots of the A, in rows as wide.
 * Each is done only where it is seen, so a second time does nothing. */
static void fix_accents(void) {
    for(int num = 0; num < 6; ++num) {
        font_t font;
        int w, h, from_w, from_h;
        uint8_t *u;
        const uint8_t *a;
        if(get_font(num, &font) != 0)
            continue;
        widen_space(&font);
        if(accent_side(&font, 0xF2) > 0 && accent_side(&font, 0xF3) < 0) {
            const int grave = glyph_index(&font, 0xF2), acute = glyph_index(&font, 0xF3);
            exchange_words(font.metrics, grave, acute);
            exchange_words(font.offsets, grave, acute);
        }
        u = glyph_picture(&font, 0xDC, &w, &h);
        a = glyph_picture(&font, 0xC4, &from_w, &from_h);
        if(u != NULL && a != NULL && w == from_w && h > 3 && from_h > 3 &&
           ink_row(u, w, 1) != ink_row(u, w, 2) && ink_row(a, w, 1) == ink_row(a, w, 2))
            memcpy(u, a, (size_t)(3 * w) / 2u);
    }
}

int ps2_ui_font_height(int font_num) {
    font_t font;
    return get_font(font_num, &font) == 0 ? font.h : 0;
}

int ps2_ui_font_width(int font_num) {
    font_t font;
    return get_font(font_num, &font) == 0 ? font.w : 0;
}

static int advance(const font_t *font, unsigned c) {
    const uint8_t *m = glyph_metrics(font, c);
    return m == NULL ? 0 : m[0] + m[2] - font->overlap;
}

static int text_code(unsigned char c, int *special) {
    if(c == 0x11u) {
        *special ^= 1;
        return -1;
    }
    if(*special && dc_label_symbol(c) != 0)
        return dc_label_symbol(c);
    return c | (*special ? 0x100 : 0);
}

static int width_n(const font_t *font, const char *text, size_t n, int special) {
    int w = 0;
    size_t i;
    for(i = 0; i < n && text[i] != '\0'; ++i) {
        int c = text_code((unsigned char)text[i], &special);
        if(c >= 0)
            w += advance(font, (unsigned)c);
    }
    return w;
}

int ps2_ui_text_width(int font_num, const char *text) {
    font_t font;
    if(text == NULL || get_font(font_num, &font) != 0)
        return 0;
    return width_n(&font, text, strlen(text), 0);
}

static uint16_t blend565(uint16_t a, uint16_t b) {
    return (uint16_t)(((a & 0xF7DEu) >> 1) + ((b & 0xF7DEu) >> 1));
}

/* What each of the 15 values of a glyph paints: a colour, or in the native
 * fonts one that lets part of what is below through. */
typedef struct {
    uint16_t solid[16];
    uint8_t keep[16];
    uint16_t part[16][3];
    int opaque; /* no `keep` */
} ink_t;

static int make_ink(ink_t *ink, uint16_t fg, uint16_t shade, uint32_t color) {
    const uint8_t *clut;
    unsigned tint[3];
    memset(ink->keep, 0, sizeof ink->keep);
    ink->opaque = 1;
    if(color == UINT32_MAX) {
        const uint16_t both = blend565(fg, shade);
        for(int v = 1; v < 16; ++v)
            ink->solid[v] = v == 1 ? fg : v == 3 ? shade : both;
        return 1;
    }
    /* 225820 takes bank 0, and 1 for a zero colour; 2258D0 names its own. */
    clut = ps2_ui_ptr(FONT_CLUT + 64u * ((color & 0xFFFFFFu) == 0 ? 1u : color >> 24), 64);
    if(clut == NULL)
        return 0;
    /* 225820/223690: RGB modulation and the selected CLUT bank.
     * GS colour modulation and alpha use 128 as unity. */
    for(int i = 0; i < 3; ++i)
        tint[i] = (((color >> (8 * i)) & 255u) << 7) / 242;
    for(int v = 1; v < 16; ++v) {
        const unsigned alpha = clut[v * 4 + 3];
        for(int i = 0; i < 3; ++i) {
            unsigned c = clut[v * 4 + i] * tint[i] >> 7;
            if(c > 255)
                c = 255;
            ink->part[v][i] = (uint16_t)((c >> (i == 1 ? 2 : 3)) * alpha);
        }
        ink->keep[v] = alpha < 128 ? (uint8_t)(128 - alpha) : 0;
        ink->opaque &= alpha >= 128;
        ink->solid[v] = (uint16_t)(((unsigned)ink->part[v][0] >> 7) << 11 |
                                   ((unsigned)ink->part[v][1] >> 7) << 5 | ink->part[v][2] >> 7);
    }
    return 1;
}

static inline void draw_ink(uint16_t *dst, const ink_t *ink, unsigned v) {
    const unsigned keep = ink->keep[v];
    if(keep == 0) {
        *dst = ink->solid[v];
    } else {
        const unsigned r = (ink->part[v][0] + (*dst >> 11) * keep) >> 7;
        const unsigned g = (ink->part[v][1] + ((*dst >> 5) & 63u) * keep) >> 7;
        const unsigned b = (ink->part[v][2] + (*dst & 31u) * keep) >> 7;
        *dst = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

static void draw_glyph(ps2_surface_t *s, const font_t *font, int g, int x, int y,
                       const ink_t *ink) {
    const uint8_t *m = ps2_ui_ptr(font->metrics + 4u * (uint32_t)g, 4);
    const uint8_t *o = ps2_ui_ptr(font->offsets + 4u * (uint32_t)g, 4);
    const uint8_t *px;
    int w, h, row_w, gy, first, end;
    if(m == NULL || o == NULL)
        return;
    w = m[0];
    h = m[1];
    row_w = (w + 1) & ~1;
    px = ps2_ui_ptr(font->glyph_data + rd32(o), (size_t)(row_w * h) / 2u);
    if(px == NULL)
        return;
    y += m[3];
    first = x < 0 ? -x : 0;
    end = w < s->width - x ? w : s->width - x;
    if(ink->opaque && first == 0 && end == w && y >= 0 && y + h <= s->height) {
        /* The usual letter: whole, and without blending. */
        const uint16_t *solid = ink->solid;
        const int pairs = w >> 1;
        uint16_t *line = s->pixels + y * s->stride + x;
        for(gy = h; gy > 0; --gy, line += s->stride) {
            uint16_t *dst = line;
            for(int k = pairs; k > 0; --k, dst += 2) {
                const unsigned two = *px++;
                if(two == 0)
                    continue;
                if((two & 15u) != 0)
                    dst[0] = solid[two & 15u];
                if(two > 15u)
                    dst[1] = solid[two >> 4];
            }
            if((w & 1) != 0) {
                const unsigned last = *px++ & 15u;
                if(last != 0)
                    dst[0] = solid[last];
            }
        }
        return;
    }
    for(gy = y < 0 ? -y : 0; gy < h && y + gy < s->height; ++gy) {
        const uint8_t *row = px + gy * (row_w / 2);
        uint16_t *line = s->pixels + (y + gy) * s->stride + x;
        for(int gx = first & ~1; gx < end; gx += 2) {
            const unsigned two = row[gx >> 1];
            if(two == 0)
                continue;
            if((two & 15u) != 0 && gx >= first)
                draw_ink(line + gx, ink, two & 15u);
            if(two > 15u && gx + 1 < end)
                draw_ink(line + gx + 1, ink, two >> 4);
        }
    }
}

static void draw_n(ps2_surface_t *s, const font_t *font, int x, int y, const char *text,
                   size_t n, int special, uint16_t fg, uint16_t shade, uint32_t color) {
    size_t i;
    ink_t ink;
    if(!make_ink(&ink, fg, shade, color)) {
        fprintf(stderr, "ps2_ui: original font CLUT unavailable\n");
        return;
    }
    for(i = 0; i < n && text[i] != '\0'; ++i) {
        int c = text_code((unsigned char)text[i], &special);
        int g = c >= 0 ? glyph_index(font, (unsigned)c) : -1;
        if(g >= 0)
            draw_glyph(s, font, g, x, y, &ink);
        if(c >= 0)
            x += advance(font, (unsigned)c);
    }
}

#ifndef _arch_dreamcast
void (*ps2_ui_text_probe)(const ps2_ui_text_probe_t *line);

static void probe_line(const ps2_surface_t *surface, const font_t *font, int font_num, int x, int y, int w, const char *text,
                       size_t length, int bx, int by, int bw, int bh, int cut) {
    ps2_ui_text_probe_t line = {font_num, x, y, w, font->h, bx, by, bw, bh, cut, text, length, surface};
    if(ps2_ui_text_probe != NULL && length > 0)
        ps2_ui_text_probe(&line);
}
#else
#define probe_line(...) ((void)0)
#endif

void ps2_ui_draw_text(ps2_surface_t *surface, int font_num, int x, int y, const char *text,
                      uint16_t fg, uint16_t shade) {
    font_t font;
    if(text == NULL || get_font(font_num, &font) != 0)
        return;
    draw_n(surface, &font, x, y, text, strlen(text), 0, fg, shade, UINT32_MAX);
    probe_line(surface, &font, font_num, x, y, width_n(&font, text, strlen(text), 0), text, strlen(text),
               0, 0, 0, 0, 0);
}

void ps2_ui_draw_black_text(ps2_surface_t *surface, int font_num, int x, int y,
                            const char *text) {
    font_t font;
    if(text == NULL || get_font(font_num, &font) != 0)
        return;
    draw_n(surface, &font, x, y, text, strlen(text), 0, 0, 0, 0);
    probe_line(surface, &font, font_num, x, y, width_n(&font, text, strlen(text), 0), text, strlen(text),
               0, 0, 0, 0, 0);
}

/* Length of the next line: up to a newline, or the last space that fits. */
static size_t line_length(const font_t *font, const char *text, int w, int wrap,
                          int *special) {
    size_t n = 0, cut = 0;
    int width = 0, mode = *special, cut_mode = mode;
    while(text[n] != '\0' && text[n] != '\n') {
        int next_mode = mode;
        int code = text_code((unsigned char)text[n], &next_mode);
        int prev_width = width;
        if(code >= 0)
            width += advance(font, (unsigned)code);
        if(wrap && width > w && prev_width > 0) {
            *special = cut > 0 ? cut_mode : mode;
            return cut > 0 ? cut : n;
        }
        mode = next_mode;
        ++n;
        if(text[n] == ' ') {
            cut = n;
            cut_mode = mode;
        }
    }
    *special = mode;
    return n;
}

int ps2_ui_text_lines(int font_num, int w, const char *text) {
    font_t font;
    const char *p;
    int total = 0, special = 0;
    if(text == NULL || get_font(font_num, &font) != 0)
        return 0;
    for(p = text; *p != '\0';) {
        p += line_length(&font, p, w, 1, &special);
        ++total;
        while(*p == ' ')
            ++p;
        if(*p == '\n')
            ++p;
    }
    return total;
}

void ps2_ui_draw_text_line(ps2_surface_t *surface, int font_num, int x, int y, int w,
                           const char *text, int index, uint16_t fg, uint16_t shade) {
    font_t font;
    const char *p;
    int special = 0;
    if(text == NULL || get_font(font_num, &font) != 0)
        return;
    for(p = text; *p != '\0';) {
        int mode = special;
        size_t n = line_length(&font, p, w, 1, &special);
        if(index-- == 0) {
            draw_n(surface, &font, x, y, p, n, mode, fg, shade, UINT32_MAX);
            probe_line(surface, &font, font_num, x, y, width_n(&font, p, n, mode), p, n, x, y, w, font.h, 0);
            return;
        }
        p += n;
        while(*p == ' ')
            ++p;
        if(*p == '\n')
            ++p;
    }
}

size_t ps2_ui_next_line(int font_num, int w, const char *text) {
    font_t font;
    int special = 0;
    size_t n;
    if(get_font(font_num, &font) != 0)
        return strlen(text);
    n = line_length(&font, text, w, 1, &special);
    while(text[n] == ' ')
        ++n;
    return n + (text[n] == '\n');
}

void ps2_ui_draw_black_line(ps2_surface_t *surface, int font_num, int x, int y, int w,
                            const char *text) {
    font_t font;
    int special = 0;
    size_t n;
    if(get_font(font_num, &font) != 0)
        return;
    n = line_length(&font, text, w, 1, &special);
    draw_n(surface, &font, x, y, text, n, 0, 0, 0, 0);
    probe_line(surface, &font, font_num, x, y, width_n(&font, text, n, 0), text, n, x, y, w,
               font.h, 0);
}

int ps2_ui_spaced_width(int font_num, const char *text, int spacing) {
    return ps2_ui_text_width(font_num, text) + spacing * (int)strlen(text);
}

void ps2_ui_draw_black_text_spaced(ps2_surface_t *surface, int font_num, int x, int y, int w,
                                   const char *text, int spacing) {
    font_t font;
    int at = x;
    if(get_font(font_num, &font) != 0)
        return;
    for(const char *p = text; *p != '\0'; ++p) {
        draw_n(surface, &font, at, y, p, 1, 0, 0, 0, 0);
        at += advance(&font, (unsigned char)*p) + spacing;
    }
    probe_line(surface, &font, font_num, x, y, at - x, text, strlen(text), x, y, w, font.h, 0);
    (void)w;
}

size_t ps2_ui_split_text(int font_num, int w, const char *text) {
    static const char vowels[] = "aeiouyAEIOUY\xE0\xE1\xE4\xE8\xE9\xEA\xEC\xED"
                                 "\xF2\xF3\xF4\xF6\xF9\xFA\xFB\xFC";
    char part[96];
    size_t n = 0, best = 0;
    while(text[n] != '\0' && n + 2 < sizeof part) {
        part[n] = text[n];
        part[n + 1] = '-';
        part[n + 2] = '\0';
        if(ps2_ui_text_width(font_num, part) > w)
            break;
        ++n;
        if(text[n] == ' ' || (n > 1 && strchr(vowels, text[n - 1]) != NULL && text[n] != '\0' &&
                              strchr(vowels, text[n]) == NULL))
            best = n;
    }
    return best > 0 ? best : n > 0 ? n : 1;
}

void ps2_ui_hyphenate(int font_num, int w, const char *text, char *out, size_t size) {
    char word[64];
    size_t n = 0;
    while(*text != '\0' && n + sizeof word + 3 < size) {
        const size_t length = strcspn(text, " \n");
        size_t part = length;
        if(length == 0) {
            out[n++] = *text++;
            continue;
        }
        if(length < sizeof word) {
            memcpy(word, text, length);
            word[length] = '\0';
            if(ps2_ui_text_width(font_num, word) > w)
                part = ps2_ui_split_text(font_num, w, word);
        } else
            part = sizeof word - 1;
        memcpy(out + n, text, part);
        n += part;
        text += part;
        if(part < length) {
            out[n++] = '-';
            out[n++] = '\n';
        }
    }
    out[n] = '\0';
}

int ps2_ui_text_box_fits(int font_num, int w, int h, const char *text) {
    const int height = ps2_ui_font_height(font_num);
    if(text == NULL || height <= 0)
        return 0;
    return ps2_ui_text_lines(font_num, w, text) * height <= h + height / 2;
}

static int draw_text_box(ps2_surface_t *surface, int font_num, int x, int y, int w, int h,
                          const char *text, int align, int bottom, int wrap, uint16_t fg,
                          uint16_t shade, uint32_t color) {
    font_t font;
    const char *p;
    int lines = 0, total = 0, line_y, special = 0;
    if(text == NULL || get_font(font_num, &font) != 0)
        return 0;
    for(p = text; *p != '\0';) {
        size_t n = line_length(&font, p, w, wrap, &special);
        ++total;
        p += n;
        while(*p == ' ')
            ++p;
        if(*p == '\n')
            ++p;
    }
    line_y = bottom ? y + h - total * font.h : y;
    special = 0;
    for(p = text; *p != '\0' && line_y + font.h <= y + h + font.h / 2;) {
        int start_mode = special;
        size_t n = line_length(&font, p, w, wrap, &special);
        int lw = width_n(&font, p, n, start_mode);
        int lx = align == PS2_ALIGN_CENTER ? x + (w - lw) / 2
                 : align == PS2_ALIGN_RIGHT ? x + w - lw
                                            : x;
        draw_n(surface, &font, lx, line_y, p, n, start_mode, fg, shade, color);
        probe_line(surface, &font, font_num, lx, line_y, lw, p, n, x, y, w, h,
                   n < strlen(p) && line_y + 2 * font.h > y + h + font.h / 2);
        ++lines;
        line_y += font.h;
        p += n;
        while(*p == ' ')
            ++p;
        if(*p == '\n')
            ++p;
    }
    return lines;
}

int ps2_ui_draw_text_box(ps2_surface_t *surface, int font_num, int x, int y, int w, int h,
                         const char *text, int align, int bottom, int wrap, uint16_t fg,
                         uint16_t shade) {
    return draw_text_box(surface, font_num, x, y, w, h, text, align, bottom, wrap,
                          fg, shade, UINT32_MAX);
}

int ps2_ui_draw_black_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                               int w, int h, const char *text, int align,
                               int bottom, int wrap) {
    return draw_text_box(surface, font_num, x, y, w, h, text, align, bottom, wrap,
                          0, 0, 0);
}

int ps2_ui_draw_native_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                                int w, int h, const char *text, int align,
                                uint32_t color) {
    return draw_text_box(surface, font_num, x, y, w, h, text, align, 0, 0,
                          0, 0, color & 0xFFFFFFu);
}

int ps2_ui_draw_ink_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                             int w, int h, const char *text, int align,
                             uint32_t color) {
    return draw_text_box(surface, font_num, x, y, w, h, text, align, 0, 0,
                          0, 0, (color & 0xFFFFFFu) | 2u << 24);
}

int ps2_ui_draw_native_wrapped_text_box(ps2_surface_t *surface, int font_num,
                                        int x, int y, int w, int h,
                                        const char *text, int align,
                                        uint32_t color) {
    return draw_text_box(surface, font_num, x, y, w, h, text, align, 0, 1,
                          0, 0, color & 0xFFFFFFu);
}

int ps2_ui_flag_capacity(int campaign_number) {
    if(campaign_number >= 1 && campaign_number <= 4)
        return 6;
    return campaign_number == 8 ? 7 : 0;
}

int ps2_ui_flag_rect(int campaign_number, int index, int out[8]) {
    uint32_t base;
    const uint8_t *p;
    int i;
    if(index < 0 || index >= ps2_ui_flag_capacity(campaign_number))
        return -1;
    base = campaign_number == 8 ? FLAG_TABLE_TUTORIAL
                                : FLAG_TABLE + 192u * (uint32_t)(campaign_number - 1);
    p = ps2_ui_ptr(base + 32u * (uint32_t)index, 32);
    if(p == NULL)
        return -1;
    for(i = 0; i < 8; ++i)
        out[i] = (int32_t)rd32(p + 4 * i);
    return 0;
}

void ps2_ui_draw_help_popup(ps2_surface_t *surface, int px, int py, const char *text,
                            uint16_t fill, const uint16_t bevel[6]) {
    enum { W = 0x140, TEXT_W = 0x136 - 10 };
    const int step = ps2_ui_font_height(2);
    const int lines = ps2_ui_text_lines(2, TEXT_W, text);
    const int h = (lines + 2) * step + 0x14; /* two more for its button */
    int x = px + 5, y = py - h - 10;
    if(x + W + 10 > surface->width)
        x = px - 0x145 >= 10 ? px - 0x145 : surface->width / 2 - W / 2;
    if(y < 0)
        y = py + 10 + h <= surface->height ? py + 10 : surface->height / 2 - h / 2;
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    for(int j = y; j < y + h && j < surface->height; ++j)
        for(int i = x; i < x + W && i < surface->width; ++i) {
            const int top = j - y, left = i - x, under = y + h - 1 - j, right = x + W - 1 - i;
            const int lit = top < left ? top : left, dark = under < right ? under : right;
            surface->pixels[j * surface->stride + i] =
                (lit < dark ? lit : dark) >= 3 ? fill : lit < dark ? bevel[lit] : bevel[5 - dark];
        }
    ps2_ui_draw_text_box(surface, 2, x + 10, y + 10, TEXT_W, lines * step, text,
                         PS2_ALIGN_LEFT, 0, 1, 0xFFFF, 0);
    ps2_ui_draw_text_box(surface, 2, x, y + h - 10 - step, W, step, ps2_ui_string(0xFA1),
                         PS2_ALIGN_CENTER, 0, 0, 0xFFE0, 0);
}
