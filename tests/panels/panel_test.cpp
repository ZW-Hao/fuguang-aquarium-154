// SPDX-License-Identifier: MIT
#include "panel_mocks.hpp"

template<class Action> void expectError(int code,Action action) {
    fault=code;
    try { action(); assert(false); } catch (int err) { assert(err==code); }
    fault=ESP_OK;
}

int main() {
    expectError(startupError,blue::panelStart);
    assert(events.empty());
    blue::panelStart();
    assert(events==std::vector<int>({46,2,7,100,101,102,103,104}));
    auto draw=[] { blue::panelShow(frame.data()); };
    for (int k=0;k<2;++k) {
        for (int i=0;i<width*width;++i) frame[i]=uint16_t(i*391+k);
        draw();
    }
    assert(lit==1 && completed==2*stripes && !pending);
    expectError(writeError,draw);
    assert(!pending);
    expectError(ESP_ERR_TIMEOUT,draw);
    assert(pending && completed==2*stripes);
    std::printf("PASS 33866 host mock: %d RGB565 pixels, %d DMA completions, startup, first light and faults\n",
                2*width*width,completed);
}
