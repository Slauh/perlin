#include "client/platform/GameSignals.hpp"
#include <cassert>
using G = perlin::platform::GameSignals;
int main() {
    G g;
    assert(!g.Battery());
    g.mode = 3;
    assert(g.Battery());
    g.mode = 2;
    assert(!g.Battery());
    assert(G::Classify(true, true, false, false) == G::Loading);
    assert(G::Classify(false, false, false, false) == G::Menu);
    assert(G::Classify(false, true, true, false) == G::Local);
    assert(G::Classify(false, true, false, false) == G::Online);
    assert(G::Classify(false, true, false, true) == G::Replay);
}
