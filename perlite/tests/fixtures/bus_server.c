#define PERLIN_DEFINE_RUNTIME
#include "perlin.h"

void* memcpy(void* d, const void* s, size_t n) {
    unsigned char* a = d;
    const unsigned char* b = s;
    while (n--)
        *a++ = *b++;
    return d;
}
void* memset(void* d, int c, size_t n) {
    unsigned char* a = d;
    while (n--)
        *a++ = (unsigned char)c;
    return d;
}

static void say(perlin_str text, char number, perlin_arena* a) {
    static char line[128];
    uint32_t n = 0;
    while (n < text.len && n < 100) {
        line[n] = text.data[n];
        n++;
    }
    line[n++] = ' ';
    line[n++] = number;
    PerlinTextMessage m;
    m.text.data = line;
    m.text.len = n;
    perlin_broadcast(&m, a);
}

static void listen(int on, perlin_arena* a) {
    PerlinPluginBusSubscribeRequest r;
    memset(&r, 0, sizeof r);
    r.topic = perlin_cstr("test:ping");
    r.enabled = (uint8_t)on;
    perlin_plugin_bus_subscribe(&r, a);
}

// The test tells the plugin what to do in chat messages: the player is the plugin that should do it.
PERLIN_EXPORT(perlin_event) uint32_t perlin_event(uint32_t id, const unsigned char* p, uint32_t len) {
    perlin_arena a = perlin_frame();
    if (id == PERLIN_EVENT_LOAD) {
        perlin_subscribe(PERLIN_EVENT_PLAYER_CHAT);
        perlin_subscribe(PERLIN_EVENT_PLUGIN_BUS_MESSAGE);
        perlin_subscribe(PERLIN_EVENT_PROJECTILE_HIT);
        listen(1, &a);
    } else if (id == PERLIN_EVENT_PLAYER_CHAT) {
        PerlinEventPlayerChat e;
        if (perlin_decode_event_player_chat(p, len, &e, &a) || e.message.len == 0)
            return 0;
        PerlinSettingGetRequest who;
        who.id = perlin_cstr("number");
        perlin_str mine;
        memset(&mine, 0, sizeof mine);
        if (perlin_setting_get(&who, &mine, &a) || mine.len != 1 || mine.data[0] != (char)('0' + e.player))
            return 0;
        const char order = e.message.data[0];
        if (order == 'L' || order == 'S') {
            listen(order == 'L', &a);
        } else if (order == 'P') {
            static const uint8_t payload[3] = {7, 8, 9};
            PerlinPluginBusPublishRequest r;
            PerlinPluginBusPublishResponse out;
            memset(&r, 0, sizeof r);
            memset(&out, 0, sizeof out);
            r.topic = perlin_cstr("test:ping");
            r.payload.data = payload;
            r.payload.len = 3;
            const int32_t status = perlin_plugin_bus_publish(&r, &out, &a);
            say(perlin_cstr(status < 0 ? "refused" : "delivered"), (char)('0' + out.delivered), &a);
        } else if (order == 'X') {
            __builtin_trap();
        }
    } else if (id == PERLIN_EVENT_PLUGIN_BUS_MESSAGE) {
        PerlinEventPluginBusMessage e;
        if (!perlin_decode_event_plugin_bus_message(p, len, &e, &a) && e.payload.len == 3 &&
            e.payload.data[2] == 9)
            say(e.sender, '!', &a);
    } else if (id == PERLIN_EVENT_PROJECTILE_HIT) {
        PerlinEventProjectileHit e;
        if (!perlin_decode_event_projectile_hit(p, len, &e, &a))
            say(e.tag, (char)('0' + e.face), &a);
    }
    return 0;
}
