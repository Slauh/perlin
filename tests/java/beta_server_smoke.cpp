// Opt-in integration test against a local offline-mode Beta 1.7.3 server.
#include "network/java/JavaConnection.hpp"
#include <chrono>
#include <array>
#include <iostream>
#include <thread>

using namespace perlin::java;

int main(int argc, char** argv) {
    using namespace std::chrono_literals;
    if (argc != 2)
        return 1;
    Connection connection;
    if (!connection.Open("127.0.0.1", static_cast<uint16_t>(std::stoi(argv[1])), "PerlinTest",
                         {}, false, Version::Release189, {}, true))
        return 2;
    int chunks = 0, corrections = 0, heartbeats = 0, mobs = 0, timeUpdates = 0;
    double px = 0, py = 0, pz = 0, speed = 0;
    bool loaded = false, landed = false;
    std::array<bool, 128> solid{};
    bool joined = false, inventory = false, health = false;
    const auto receive = [&](uint32_t id, Reader& in) {
        switch (id) {
        case 1:
            std::cout << "Joined as entity " << in.U32() << std::endl;
            joined = true;
            break;
        case 3:
            ++timeUpdates;
            break;
        case 6:
            health = in.F32() > 0;
            break;
        case 8: {
            Writer ack;
            const double x = in.F64(), y = in.F64(), z = in.F64();
            std::cout << "Position " << x << ", " << y << ", " << z << std::endl;
            px = x;
            py = y;
            pz = z;
            speed = 0;
            ack.F64(x);
            ack.F64(y);
            ack.F64(z);
            ack.F32(in.F32());
            ack.F32(in.F32());
            ack.U8(0);
            if (in.U8() != 0 || !in.ok || !connection.Send(6, ack.bytes))
                return false;
            ++corrections;
            break;
        }
        case 0x0f:
            ++mobs;
            break;
        case 0x21: {
            const int cx = int32_t(in.U32()), cz = int32_t(in.U32());
            const bool full = in.U8();
            const auto mask = in.U16();
            const auto column = in.Array();
            if (full && mask) {
                if (mask != 255 || column.size() != 98304 + 256)
                    return false;
                ++chunks;
                const int x = int(std::floor(px)), z = int(std::floor(pz));
                if ((x >> 4) == cx && (z >> 4) == cz) {
                    loaded = true;
                    for (int y = 0; y < 128; ++y) {
                        const int index = 2 * ((y * 16 + (z & 15)) * 16 + (x & 15));
                        const int id = (column[index] | column[index + 1] << 8) >> 4;
                        solid[y] = id && id != 31 && id != 37 && id != 38 && id != 78;
                    }
                }
            }
            break;
        }
        case 0x30:
            inventory = true;
            break;
        }
        in.Raw(in.Remaining());
        return in.ok;
    };
    const auto start = std::chrono::steady_clock::now();
    auto next = start;
    while (std::chrono::steady_clock::now() - start < 8s) {
        connection.Poll(receive);
        if (connection.GetState() == Connection::State::Failed) {
            std::cerr << connection.Error() << '\n';
            return 3;
        }
        if (corrections && std::chrono::steady_clock::now() >= next) {
            // Apply gravity until the player reaches the surface sent by the server.
            if (loaded) {
                speed = (speed - 0.08) * 0.98;
                double nextY = py + speed;
                for (int y = std::min(127, int(py)); y >= 0 && y + 1 >= nextY; --y)
                    if (solid[y] && y + 1 <= py + 0.001) {
                        nextY = y + 1;
                        speed = 0;
                        landed = true;
                        break;
                    }
                py = nextY;
                Writer move;
                move.F64(px);
                move.F64(py);
                move.F64(pz);
                move.U8(landed);
                if (!connection.Send(4, move.bytes))
                    return 4;
            }
            ++heartbeats;
            next = std::chrono::steady_clock::now() + 50ms;
        }
        std::this_thread::sleep_for(5ms);
    }
    std::cout << "chunks=" << chunks << " corrections=" << corrections << " ticks=" << heartbeats
              << " mobs=" << mobs << " time=" << timeUpdates << " inventory=" << inventory
              << " feet=" << py << " health=" << health << " received=" << connection.RxBytes() << '\n';
    return connection.BetaSeed().has_value() && joined && landed && corrections && chunks && heartbeats >= 40 && timeUpdates >= 2 && inventory ? 0 : 5;
}
