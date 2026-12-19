#include "../src/LightMode.h"
#include <cassert>

int main() {
    using M = LightMode;
    assert(NextLightMode(M::Low) == M::Off);
    assert(NextLightMode(M::Off) == M::High);
    assert(NextLightMode(M::High) == M::Fog);
    assert(NextLightMode(M::Fog) == M::Wide);
    assert(NextLightMode(M::Wide) == M::Low);
    assert(LightModeLabel(M::Low)[0] == 'L');
    assert(LightModeLabel(M::Off)[0] == 'O');
    assert(LightModeLabel(M::High)[0] == 'H');
    assert(LightModeLabel(M::Fog)[0] == 'F');
    assert(LightModeLabel(M::Wide)[0] == 'W');
    return 0;
}
