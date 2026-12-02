#include "../third_party/age-of-empires-2-decomp/include/game_window.h"
#include "../third_party/age-of-empires-2-decomp/include/render_manager_input_translate.h"
#include "../third_party/age-of-empires-2-decomp/include/tribe_app.h"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

extern int D_004E89C4;
extern const InputTableEntry *D_004E89C8;

static std::vector<MSG> queue;
static std::vector<unsigned> dispatched;
static std::vector<unsigned> translated;
static size_t read_pos;
static int pre_calls, idle_calls, end_calls;
static int alternate_pre_calls, alternate_idle_calls;
static unsigned skip_message;
static void *active_app;
static void **next_vtable;

extern "C" int func_002265D0(MSG *msg, void *, int min, int max, int remove) {
    assert(min == 0 && max == 0 && remove == 1);
    if(read_pos == queue.size())
        return 0;
    *msg = queue[read_pos++];
    return 1;
}

extern "C" int func_00226620(const MSG *msg) {
    translated.push_back(msg->message);
    return 0;
}

extern "C" int func_00226630(const MSG *msg) {
    dispatched.push_back(msg->message);
    return 0;
}

extern "C" void func_388010(void *self) {
    assert(self == active_app);
    ++end_calls;
}

extern "C" void *func_184340(void *, void *, int) {
    assert(!"The event pump test must not use a substitute RGE_App constructor");
    return nullptr;
}

static int pre_translate(void *self, MSG *msg) {
    assert(self == active_app);
    ++pre_calls;
    if(next_vtable != nullptr) {
        std::memcpy(self, &next_vtable, sizeof(next_vtable));
        next_vtable = nullptr;
    }
    return msg->message != skip_message;
}

static void on_idle(void *self) {
    assert(self == active_app);
    ++idle_calls;
}

static int alternate_pre_translate(void *self, MSG *msg) {
    ++alternate_pre_calls;
    return pre_translate(self, msg);
}

static void alternate_on_idle(void *self) {
    ++alternate_idle_calls;
    on_idle(self);
}

static MSG message(unsigned id, unsigned param = 0, int32_t lparam = 0) {
    MSG msg = {};
    msg.hwnd = 1;
    msg.message = id;
    msg.wParam = param;
    msg.lParam = lparam;
    return msg;
}

static void reset() {
    queue.clear();
    dispatched.clear();
    translated.clear();
    read_pos = 0;
    pre_calls = idle_calls = end_calls = 0;
    alternate_pre_calls = alternate_idle_calls = 0;
    next_vtable = nullptr;
    skip_message = 0xFFFFFFFFu;
    D_004E89C4 = 0;
    D_004E89C8 = nullptr;
}

static void run() {
    alignas(void *) unsigned char app[TRIBE_APP_SIZE] = {};
    void *vtable[64] = {};
    vtable[0xA8 / 4] = reinterpret_cast<void *>(pre_translate);
    vtable[0xAC / 4] = reinterpret_cast<void *>(on_idle);
    void **ptr = vtable;
    std::memcpy(app, &ptr, sizeof(ptr));
    active_app = app;
    assert(func_00185230(app) == 0);
    int busy;
    std::memcpy(&busy, app + 0x1C, sizeof(busy));
    assert(busy == 0 && idle_calls == 1 && end_calls == 1);
    assert(dispatched == translated);
}

static void test_classifier() {
    static const InputTableEntry expected[13] = {
        {0x509, 0x515, 0}, {0x508, 0x514, 0}, {0x50A, 0x517, 0},
        {0x50B, 0x516, 0}, {0x201, 0x202, 0}, {0x203, 0, 0},
        {0x207, 0x208, 0}, {0x209, 0, 0}, {0x204, 0x205, 0},
        {0x206, 0, 0}, {0x100, 0x101, 0xD}, {0x100, 0x101, 0x1B},
        {0x100, 0x101, 0x20}
    };
    for(unsigned i = 0; i < 13; ++i) {
        EventMsg event = {};
        event.message = expected[i].id;
        event.wParam = expected[i].field_8;
        const InputTableEntry *entry = nullptr;
        assert(func_00185160(&event, &entry) == 1);
        assert(entry == &D_00391C30[i]);
        assert(std::memcmp(entry, &expected[i], sizeof(*entry)) == 0);
        if(expected[i].field_4 != 0) {
            event.message = expected[i].field_4;
            assert(func_00185160(&event, &entry) == -1);
            assert(entry == &D_00391C30[i]);
        }
    }
    EventMsg event = {};
    event.message = 0x100;
    event.wParam = 0xD;
    event.lParam = 1;
    const InputTableEntry *entry = &D_00391C30[0];
    assert(func_00185160(&event, &entry) == 0);
    assert(entry == &D_00391C30[0]); // Original early return leaves it unchanged.
    event.message = 0x113;
    assert(func_00185160(&event, &entry) == 0 && entry == nullptr);
}

static uint32_t le32(const unsigned char *p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

static void test_original_table(const char *path) {
    FILE *f = std::fopen(path, "rb");
    unsigned char hdr[52], ph[32], raw[13 * 12];
    bool found = false;
    assert(f != nullptr);
    assert(std::fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr));
    assert(std::memcmp(hdr, "\x7F" "ELF\x01\x01", 6) == 0);
    unsigned phsize = hdr[42] | (unsigned(hdr[43]) << 8);
    unsigned phnum = hdr[44] | (unsigned(hdr[45]) << 8);
    assert(phsize >= sizeof(ph));
    for(unsigned i = 0; i < phnum; ++i) {
        assert(std::fseek(f, le32(hdr + 28) + i * phsize, SEEK_SET) == 0);
        assert(std::fread(ph, 1, sizeof(ph), f) == sizeof(ph));
        uint32_t base = le32(ph + 8);
        if(le32(ph) == 1 && base <= 0x391C30u &&
           uint64_t(base) + le32(ph + 16) >= 0x391C30u + sizeof(raw)) {
            assert(std::fseek(f, le32(ph + 4) + 0x391C30u - base, SEEK_SET) == 0);
            assert(std::fread(raw, 1, sizeof(raw), f) == sizeof(raw));
            found = true;
            break;
        }
    }
    std::fclose(f);
    assert(found);
    for(unsigned i = 0; i < 13; ++i) {
        assert(le32(raw + i * 12) == unsigned(D_00391C30[i].id));
        assert(le32(raw + i * 12 + 4) == unsigned(D_00391C30[i].field_4));
        assert(le32(raw + i * 12 + 8) == unsigned(D_00391C30[i].field_8));
    }
    std::puts("ps2_app_runtime: 156 input-table bytes match AGE2.ELF");
}

static void test_pump() {
    reset();
    run();
    assert(pre_calls == 0 && dispatched.empty());

    reset();
    queue = {message(0x201), message(0x204), message(0x113),
             message(0x205), message(0x202), message(0x204)};
    run();
    assert(pre_calls == 6);
    assert((dispatched == std::vector<unsigned>{0x201, 0x113, 0x202, 0x204}));
    assert(D_004E89C8 == &D_00391C30[8]);

    reset();
    queue = {message(0x100, 0xD), message(0x100, 0x1B),
             message(0x101, 0x1B), message(0x101, 0xD), message(0x100, 0x20)};
    run();
    assert((dispatched == std::vector<unsigned>{0x100, 0x101, 0x100}));
    assert(D_004E89C8 == &D_00391C30[12]);

    reset();
    queue = {message(0x203), message(0x204), message(0x205)};
    run();
    assert((dispatched == std::vector<unsigned>{0x203, 0x205}));
    assert(D_004E89C8 == nullptr);

    reset();
    skip_message = 0x201;
    queue = {message(0x201), message(0x204), message(0x205)};
    run();
    assert(pre_calls == 3);
    assert((dispatched == std::vector<unsigned>{0x204, 0x205}));

    reset();
    queue = {message(0x12), message(0x201)};
    run();
    assert(read_pos == 1 && pre_calls == 0 && dispatched.empty());

    reset();
    D_004E89C4 = 1;
    queue = {message(0x12), message(0x113), message(0x12), message(0x201)};
    run();
    assert(read_pos == 3 && pre_calls == 2 && D_004E89C4 == 0);
    assert((dispatched == std::vector<unsigned>{0x12, 0x113}));

    reset();
    queue = {message(0x201)};
    run();
    queue = {message(0x202)};
    read_pos = 0;
    idle_calls = end_calls = 0;
    run();
    assert(D_004E89C8 == nullptr);
    assert((dispatched == std::vector<unsigned>{0x201, 0x202}));

    for(int count = 1; count <= 2; ++count) {
        reset();
        void *replacement[64] = {};
        replacement[0xA8 / 4] = reinterpret_cast<void *>(alternate_pre_translate);
        replacement[0xAC / 4] = reinterpret_cast<void *>(alternate_on_idle);
        next_vtable = replacement;
        queue.assign(count, message(0x113));
        run();
        assert(pre_calls == count && alternate_pre_calls == count - 1);
        assert(alternate_idle_calls == 1);
    }
}

int main(int argc, char **argv) {
    if(argc == 2 && std::strcmp(argv[1], "--pump-only") == 0) {
        test_pump();
    } else if(argc == 2 && std::strcmp(argv[1], "--input-only") == 0) {
        test_classifier();
    } else {
        assert(sizeof(MSG) == 28 && offsetof(MSG, lParam) == 12);
        test_classifier();
        test_pump();
        if(argc == 2)
            test_original_table(argv[1]);
    }
    std::puts("ps2_app_runtime: OK (SLES-50282 input table and event-pump branches)");
}
