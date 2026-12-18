#include "../src/LightMode.h"
#include <cassert>

int main() {
    using M = LightMode;
    assert(NextLightMode(M::Low) == M::Off);
    assert(NextLightMode(M::Off) == M::High);
    assert(NextLightMode(M::High) == M::Low);
    assert(LightModeLabel(M::Low)[0] == 'L');
    assert(LightModeLabel(M::Off)[0] == 'O');
    assert(LightModeLabel(M::High)[0] == 'H');
    return 0;
}
