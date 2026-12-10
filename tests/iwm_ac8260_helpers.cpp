// Host unit tests for include/ItlIwmHelpers.hpp (Intel AC 8260 / hal_iwm Phase 1 & Phase 2 logic).
#include <ItlIwmHelpers.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace ItlIwmAC8260;

int main()
{
    // 1. In-place MAC address application guards.
    {
        MacApplyInput ok = {true, kStateScan, 0, false, true};
        assert(canApplyMacInPlace(ok));

        MacApplyInput initState = {true, kStateInit, 0, false, true};
        assert(canApplyMacInPlace(initState));

        MacApplyInput off = ok;
        off.macInPlaceOff = true;
        assert(!canApplyMacInPlace(off));

        MacApplyInput noUmac = ok;
        noUmac.umacScan = false;
        assert(!canApplyMacInPlace(noUmac));

        MacApplyInput notRunning = ok;
        notRunning.running = false;
        assert(!canApplyMacInPlace(notRunning));

        MacApplyInput assoc = ok;
        assoc.icState = kStateRun;
        assert(!canApplyMacInPlace(assoc));

        const uint32_t blockers[] = {
            kFlagMacActive, kFlagStaActive, kFlagScanning, kFlagBgscan,
            kFlagHwErr, kFlagShutdown, kFlagRfkill,
        };
        for (uint32_t flag : blockers) {
            MacApplyInput blocked = ok;
            blocked.scFlags = flag;
            assert(!canApplyMacInPlace(blocked));
        }
    }

    // 2. Polite leave-BSS deauthentication & MFP protection guards.
    {
        LeaveBssInput ok = {false, true, true, true, true, true, true, 0, true, true, true};
        assert(shouldSendLeaveDeauth(ok));
        assert(shouldProtectLeaveDeauth(ok));

        LeaveBssInput noMfp = ok;
        noMfp.mfp = false;
        assert(shouldSendLeaveDeauth(noMfp));
        assert(!shouldProtectLeaveDeauth(noMfp));

        LeaveBssInput alreadyLeaving = ok;
        alreadyLeaving.leaving = true;
        assert(!shouldSendLeaveDeauth(alreadyLeaving));

        LeaveBssInput hwErr = ok;
        hwErr.scFlags = kFlagHwErr;
        assert(!shouldSendLeaveDeauth(hwErr));

        LeaveBssInput noPort = ok;
        noPort.portValid = false;
        assert(!shouldSendLeaveDeauth(noPort));
    }

    // 3. AWDL coex opt-in, kill-switches, channel selection, and listen windows.
    {
        assert(isAwdlCoexEnabled(true, false, false, true));
        assert(!isAwdlCoexEnabled(false, false, false, true));
        assert(!isAwdlCoexEnabled(true, true, false, true));
        assert(!isAwdlCoexEnabled(true, false, true, true));
        assert(!isAwdlCoexEnabled(true, false, false, false));

        assert(selectAwdlChannel(0, true) == 149);
        assert(selectAwdlChannel(44, true) == 44);
        assert(selectAwdlChannel(6, true) == 6);
        assert(selectAwdlChannel(149, false) == 6);
        assert(selectAwdlChannel(36, true) == 149);

        assert(awdlVht80CtrlPos(149) == 0x1);
        assert(awdlVht80CtrlPos(44) == 0x4);
        assert(awdlVht80CtrlPos(6) == -1);
        assert(awdlVht80CtrlPos(0) == -1);
        assert(awdlVht80BlockStart(149) == 149);
        assert(awdlVht80BlockStart(44) == 36);
        assert(awdlVht80BlockStart(6) == 0);
        assert(awdlVht80BlockStart(165) == 0);

        const AwdlCoexWindow idle = computeAwdlWindow(false, 0);
        const AwdlCoexWindow assoc = computeAwdlWindow(true, 0);
        assert(idle.listenDurationTU == 48 && idle.tickIntervalMs == 80);
        assert(assoc.listenDurationTU == 32 && assoc.tickIntervalMs == 120);
        assert(computeAwdlWindow(true, 60).listenDurationTU == 60);
        assert(computeAwdlWindow(true, 5).listenDurationTU == 32);
        assert(computeAwdlWindow(true, 500).listenDurationTU == 32);

        // Phase-locked AW tick alignment.
        const AwdlAlignedTick noPeer = computeAlignedTick(false, false, 50000, 20000, 80, 120);
        assert(noPeer.startNow && noPeer.delayMs == 120);

        const AwdlAlignedTick defer = computeAlignedTick(true, false, 50000, 20000, 80, 120);
        assert(!defer.startNow && defer.delayMs == 47);

        const AwdlAlignedTick inAw = computeAlignedTick(true, true, 50000, 25000, 80, 120);
        assert(inAw.startNow && inAw.delayMs == 102);

        const AwdlAlignedTick imminent = computeAlignedTick(true, false, 10000, 15000, 80, 120);
        assert(imminent.startNow && imminent.delayMs == 92);

        const AwdlAlignedTick hugeGap = computeAlignedTick(true, false, 600000, 0, 80, 120);
        assert(hugeGap.startNow && hugeGap.delayMs == 120);
    }

    // 4. AWDL Action and Data frame classifiers.
    {
        uint8_t action[44] = {};
        action[0] = 0xd0;
        memcpy(action + 16, kAwdlBssid, 6);
        action[24] = 0x7f;
        action[25] = 0x00;
        action[26] = 0x17;
        action[27] = 0xf2;
        action[28] = 0x08;
        assert(isAwdlActionFrame(action, sizeof(action)));
        assert(!isAwdlDataFrame(action, sizeof(action)));

        // Wrong OUI fails Action check.
        uint8_t badOui[44];
        memcpy(badOui, action, sizeof(action));
        badOui[27] = 0xf3;
        assert(!isAwdlActionFrame(badOui, sizeof(badOui)));
        assert(!isAwdlActionFrame(action, 28));

        // Valid AWDL QoS Data frame (NoDS, BSSID = 00:25:00:ff:94:73).
        uint8_t data[40] = {};
        data[0] = 0x88; // QoS Data (type=0x08, subtype=0x80)
        data[1] = 0x00; // NoDS
        memcpy(data + 16, kAwdlBssid, 6);
        assert(isAwdlDataFrame(data, sizeof(data)));
        assert(!isAwdlActionFrame(data, sizeof(data)));

        // Null QoS data must be excluded.
        data[0] = 0xc8;
        assert(!isAwdlDataFrame(data, sizeof(data)));

        // STA-to-AP data frame (ToDS=1) must be excluded.
        data[0] = 0x88;
        data[1] = 0x01;
        assert(!isAwdlDataFrame(data, sizeof(data)));
    }

    // 5. Management queue index selection (DQA vs legacy) & LISTENER quota mode + TX-stall gate.
    assert(mgmtTxQueueIndex(true, 5, 0) == 5);
    assert(mgmtTxQueueIndex(false, 5, 0) == 0);
    assert(useListenerQuotaMode(true, true));
    assert(!useListenerQuotaMode(true, true, true));
    assert(!useListenerQuotaMode(true, false));
    assert(!useListenerQuotaMode(false, true));
    assert(!useListenerQuotaMode(false, false));
    assert(isQuotaTxStalled(4, 0, 0, 4));
    assert(!isQuotaTxStalled(3, 0, 0, 3));
    assert(!isQuotaTxStalled(10, 1, 0, 4));
    assert(!isQuotaTxStalled(10, 0, 1, 4));

    puts("ItlIwmHelpers (AC 8260): MAC in-place, leave-BSS, AWDL coex, quota gate & classifiers: passed");
    return 0;
}
