#include "client/platform/GameSignals.hpp"
#include <cassert>
using G = perlin::platform::GameSignals;
int main() {
    G g;
    assert(g.Limit(0) == 0);
    g.mode = 3;
    assert(g.Limit(0) == 60 && g.Limit(144) == 60 && g.Limit(30) == 30);
    g.mode = 2;
    assert(g.Limit(144) == 144 && g.Limit(0) == 0);
    assert(G::Classify(true, true, false, false) == G::Loading);
    assert(G::Classify(false, false, false, false) == G::Menu);
    assert(G::Classify(false, true, true, false) == G::Local);
    assert(G::Classify(false, true, false, false) == G::Online);
    assert(G::Classify(false, true, false, true) == G::Replay);
}
