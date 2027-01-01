// clang --target=wasm32 -Oz -nostdlib -Wl,--no-entry -Wl,--export-memory revision29.c -o revision29.wasm
// Fixed wire fixtures exercise the C import independently of the generated SDK.
typedef unsigned int u32;
typedef unsigned long long u64;
__attribute__((import_module("perlin"), import_name("call"))) int
perlin_call(u32 op, const void* in, u32 size, void* out, u32 capacity);

__attribute__((export_name("perlin_api_revision"))) u32 revision(void) {
    return 29;
}
static unsigned char scratch[4096];
__attribute__((export_name("perlin_alloc"))) void* alloc(u32 n) {
    return n <= sizeof scratch ? scratch : 0;
}
__attribute__((export_name("perlin_free"))) void release(void* ptr) {
    (void)ptr;
}
__attribute__((export_name("perlin_subscriptions"))) u32 subscriptions(void) {
    return 1u << 1;
}

#pragma pack(push, 1)
static const struct {
    u32 length;
    char text;
} key = {1, 'x'};
static const struct {
    u64 id, actor;
    u32 n;
    char bone[4];
    u32 m;
    char mesh;
    float params[7];
} spring = {1, 9, 4, "head", 1, 'x', {20, 3, 1, 35, 0, 0, 0}};
static const struct {
    u32 n;
    char id;
    u32 m;
    char text;
    double x, y, z;
    float scale;
    u32 color, bg;
    unsigned char billboard, shadow;
    float distance;
} label = {1, 'x', 1, 'A', 1, 2, 3, 1, 0xffffffff, 0, 1, 1, 32};
static const struct {
    u64 id;
    double points[6];
    float width;
    u32 color;
    float emissive;
    u32 segments;
    float sag;
    u32 lifetime;
} beam = {1, {1, 2, 3, 4, 5, 6}, 0.2f, 0xffffffff, 1, 3, 0.5f, 0};
static const struct {
    u32 n;
    char id;
    u32 width, height, format;
    unsigned char depth;
} target = {1, 'x', 17, 11, 4, 1};
#pragma pack(pop)

static void check(int result) {
    if (!result)
        __builtin_trap();
}
#define SEND(op, value) check(perlin_call(op, &value, sizeof(value), 0, 0) == 0)
#define CLEAR(op) check(perlin_call(op, 0, 0, 0, 0) == 0)

__attribute__((export_name("perlin_event"))) u32 event(u32 id, const unsigned char* data, u32 size) {
    if (id != 1)
        return 0;
    SEND(0x9e00, spring);
    SEND(0x9e01, spring.id);
    SEND(0x9e00, spring);
    SEND(0x9e02, spring.actor);
    SEND(0x9e00, spring);
    SEND(0x9e0b, label);
    SEND(0x9e0c, key);
    SEND(0x9e0b, label);
    CLEAR(0x9e0d);
    SEND(0x9e0b, label);
    SEND(0x9e0e, beam);
    SEND(0x9e0f, beam.id);
    SEND(0x9e0e, beam);
    CLEAR(0x9e10);
    SEND(0x9e0e, beam);
    u64 handle = 0;
    check(perlin_call(0x9e08, &target, sizeof target, &handle, sizeof handle) == 8 && handle != 0);
    check(perlin_call(0x9e0a, &handle, sizeof handle, scratch, sizeof scratch) == -4);
    SEND(0x9e09, handle);
    return 0;
}
