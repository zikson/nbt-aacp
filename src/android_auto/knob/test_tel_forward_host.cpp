// Host test of tel_forward.hpp: the controller's TEL key, "Forward buttons".
//   - tel-aa-with-phone unticked: every case as before it (TEL forwarded only without a telephone in iDrive);
//   - ticked, an Android Auto session, a telephone in iDrive: forwarded (Android Auto's TEL 65540, redirectKey);
//   - ticked, a CarPlay session or no session: as before;
//   - ticked, a call in the car: TEL stays with iDrive;
//   - the TEL row unticked: never forwarded, the new box alone does nothing.
//   g++ -std=gnu++98 -Wall -Wextra -Isrc/android_auto/knob src/android_auto/knob/test_tel_forward_host.cpp -o /tmp/ttf && /tmp/ttf
#include "tel_forward.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

// nbt_knob's TEL rule before tel-aa-with-phone: the row ticked and no telephone in iDrive
static telfwd::Decision before(bool row, bool telephone) {
    if (!row) return telfwd::kNone;
    return telephone ? telfwd::kTelephone : telfwd::kForward;
}

int main() {
    using namespace telfwd;
    // unticked: the same as before in all 32 cases of the other inputs
    bool same = true;
    for (int m = 0; m < 32; ++m) {
        const bool row = m & 1, tel = m & 2, session = m & 4, carPlay = m & 8, call = m & 16;
        if (decide(row, false, tel, session, carPlay, call) != before(row, tel)) {
            same = false;
            printf("  row %d telephone %d session %d carplay %d call %d\n", row, tel, session, carPlay, call);
        }
    }
    check("unticked: as before, every case", same);
    check("unticked, telephone in iDrive: left to iDrive (the old line)",
          decide(true, false, true, true, false, false) == kTelephone);
    check("unticked, no telephone: forwarded", decide(true, false, false, true, false, false) == kForward);
    // ticked
    check("Android Auto, telephone in iDrive: forwarded", decide(true, true, true, true, false, false) == kForward);
    check("Android Auto, no telephone: forwarded (as before)", decide(true, true, false, true, false, false) == kForward);
    check("CarPlay, telephone in iDrive: as before", decide(true, true, true, true, true, false) == kTelephone);
    check("CarPlay, no telephone: as before", decide(true, true, false, true, true, false) == kForward);
    check("CarPlay, a call: as before", decide(true, true, true, true, true, true) == kTelephone);
    check("no session, telephone in iDrive: as before", decide(true, true, true, false, false, false) == kTelephone);
    check("no session, no telephone: as before (redirectKey finds none)",
          decide(true, true, false, false, false, false) == kForward);
    check("Android Auto, a call in the car: left to iDrive", decide(true, true, true, true, false, true) == kCall);
    // the TEL row unticked: the new box alone never forwards
    bool none = true;
    for (int m = 0; m < 16; ++m)
        if (decide(false, true, m & 1, m & 2, m & 4, m & 8) != kNone) none = false;
    check("the TEL row unticked: never forwarded", none);
    // forwarded with a telephone in iDrive only in an Android Auto session without a call
    bool only = true;
    for (int m = 0; m < 8; ++m) {
        const bool session = m & 1, carPlay = m & 2, call = m & 4;
        const bool fwd = decide(true, true, true, session, carPlay, call) == kForward;
        if (fwd != (session && !carPlay && !call)) only = false;
    }
    check("with a telephone: forwarded only for Android Auto without a call", only);
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
