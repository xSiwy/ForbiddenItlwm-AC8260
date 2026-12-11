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

        // Superseded stop guard when a newer stop+init cycle already restarted the adapter.
        assert(shouldSkipSupersededStop(3, 4, true));
        assert(!shouldSkipSupersededStop(3, 4, false));
        assert(!shouldSkipSupersededStop(3, 3, true));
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
        const AwdlCoexWindow active = computeAwdlWindow(true, 0, true);
        const AwdlCoexWindow bulk = computeAwdlWindow(true, 0, true, true);
        assert(idle.listenDurationTU == 48 && idle.tickIntervalMs == 80);
        assert(assoc.listenDurationTU == 24 && assoc.tickIntervalMs == 200);
        assert(active.listenDurationTU == 64 && active.tickIntervalMs == 40);
        assert(bulk.listenDurationTU == 80 && bulk.tickIntervalMs == 24);
        assert(computeAwdlWindow(true, 60, true, true).listenDurationTU == 60);
        assert(computeAwdlWindow(true, 5).listenDurationTU == 24);
        assert(computeAwdlWindow(true, 500).listenDurationTU == 24);

        // Bulk transfer detector ignores sparse discovery mDNS (<16 frames/s) and ramps on real bursts.
        uint64_t bWin = 0, bLast = 0;
        uint32_t bCnt = 0;
        for (uint32_t n = 0; n < 15U; ++n)
            noteAwdlBulkFrame(bWin, bCnt, bLast, 1000000ULL + n * 10000ULL);
        assert(!isBulkTransferActive(bLast, 1200000ULL));
        noteAwdlBulkFrame(bWin, bCnt, bLast, 1200000ULL);
        assert(isBulkTransferActive(bLast, 2399999ULL));
        assert(!isBulkTransferActive(bLast, 2400000ULL));

        // Adaptive TIME_QUOTA split (out of IWM_MAX_QUOTA = 128) & beacon-miss STA yield.
        const AwdlQuotaSplit qOff = computeAwdlQuota(false, false);
        const AwdlQuotaSplit qIdle = computeAwdlQuota(true, false);
        const AwdlQuotaSplit qData = computeAwdlQuota(true, true);
        const AwdlQuotaSplit qNoDur = computeAwdlQuota(true, false, true);
        assert(qOff.staQuota == 128U && qOff.awdlQuota == 0U && qOff.awdlMaxDurationTU == 0U);
        assert(qIdle.staQuota == 104U && qIdle.awdlQuota == 24U && qIdle.staQuota + qIdle.awdlQuota == 128U && qIdle.awdlMaxDurationTU == 32U);
        assert(qData.staQuota == 64U && qData.awdlQuota == 64U && qData.staQuota + qData.awdlQuota == 128U && qData.awdlMaxDurationTU == 64U);
        assert(qNoDur.staQuota == 104U && qNoDur.awdlQuota == 24U && qNoDur.awdlMaxDurationTU == 0U);
        assert(awdlBmissPauseUS(0, 7) == 0ULL);
        assert(awdlBmissPauseUS(2, 7) == 0ULL);
        assert(awdlBmissPauseUS(3, 7) == 2000000ULL);
        assert(awdlBmissPauseUS(7, 7) == 2000000ULL);
        assert(awdlBmissPauseUS(8, 7) == 5000000ULL);

        // Adaptive unicast data rate_n_flags encoding (12..54M OFDM, 65M HT SISO, 78..130M HT MIMO2).
        assert(awdlRateNFlagsForStep(0, 0x3, true, true) == (5U | (1U << 14)));          // 12M Ant A
        assert(awdlRateNFlagsForStep(1, 0x3, true, true) == (9U | (1U << 14)));          // 24M Ant A
        assert(awdlRateNFlagsForStep(2, 0x2, true, true) == (11U | (2U << 14)));         // 36M Ant B
        assert(awdlRateNFlagsForStep(3, 0x3, true, true) == (3U | (1U << 14)));          // 54M Ant A
        assert(awdlRateNFlagsForStep(4, 0x3, true, true) == ((1U << 8) | 7U | (1U << 14)));   // HT MCS7 65M
        assert(awdlRateNFlagsForStep(5, 0x3, true, true) == ((1U << 8) | 12U | (0x3U << 14))); // HT MCS12 78M 2x2
        assert(awdlRateNFlagsForStep(8, 0x3, true, true) == ((1U << 8) | 15U | (0x3U << 14))); // HT MCS15 130M 2x2
        assert(awdlRateNFlagsForStep(9, 0x3, true, true) == ((1U << 8) | (1U << 13) | 15U | (0x3U << 14))); // HT20 SGI 144M
        // VHT80 2x2 MIMO steps 10..14 (351..866 Mbps) when 80 MHz PHY is active; capped at 144M when VHT80 disabled.
        assert(awdlRateNFlagsForStep(10, 0x3, true, true, true) == ((1U << 26) | (2U << 11) | (1U << 4) | 4U | (0x3U << 14)));
        assert(awdlRateNFlagsForStep(12, 0x3, true, true, true) == ((1U << 26) | (2U << 11) | (1U << 4) | 7U | (0x3U << 14)));
        assert(awdlRateNFlagsForStep(14, 0x3, true, true, true) == ((1U << 26) | (2U << 11) | (1U << 13) | (1U << 4) | 9U | (0x3U << 14)));
        assert(awdlRateNFlagsForStep(14, 0x3, true, true, false) == ((1U << 8) | (1U << 13) | 15U | (0x3U << 14)));
        assert(awdlRateMbpsForStep(8) == 130U && awdlRateMbpsForStep(9) == 144U &&
               awdlRateMbpsForStep(10) == 351U && awdlRateMbpsForStep(12) == 585U && awdlRateMbpsForStep(14) == 866U);
        // HT disabled caps at 54M OFDM; SISO or single-antenna caps HT at MCS7 (65M).
        assert(awdlRateNFlagsForStep(14, 0x3, false, true, true) == (3U | (1U << 14)));
        assert(awdlRateNFlagsForStep(14, 0x3, true, false, true) == ((1U << 8) | 7U | (1U << 14)));
        assert(awdlRateNFlagsForStep(14, 0x1, true, true, true) == ((1U << 8) | 7U | (1U << 14)));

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

    // 5. Management queue index selection (DQA vs legacy), TE stuck watchdog, and reply TE kick.
    assert(mgmtTxQueueIndex(true, 5, 0) == 5);
    assert(mgmtTxQueueIndex(false, 5, 0) == 0);

    // TE stuck watchdog: 1.0 s default exceeds max_delay (512 ms) + max duration (102 ms).
    assert(!isTeStuck(false, 100000ULL, 5000000ULL));
    assert(!isTeStuck(true, 0ULL, 5000000ULL));
    assert(!isTeStuck(true, 1000000ULL, 1500000ULL));
    assert(!isTeStuck(true, 1000000ULL, 2000000ULL)); // exact boundary is not stuck
    assert(isTeStuck(true, 1000000ULL, 2000001ULL));
    assert(!isTeStuck(true, 2000000ULL, 1500000ULL)); // clock rollback guard

    // Fast reply TE kick when peer frame arrives outside an active TE, with STA cooldown protection.
    {
        ReplyTeKickInput base = {true, false, false, false, true, true, false, false, 100000ULL, 0ULL, 0ULL, true, false};
        assert(shouldKickReplyTe(base));

        ReplyTeKickInput blocked = base;
        blocked.fromPeer = false; blocked.hasQueuedTx = true; assert(!shouldKickReplyTe(blocked));
        blocked = base; blocked.teActive = true; blocked.hasQueuedTx = true; assert(!shouldKickReplyTe(blocked));
        blocked = base; blocked.tePending = true; blocked.hasQueuedTx = true; assert(!shouldKickReplyTe(blocked));
        blocked = base; blocked.kickPending = true; blocked.hasQueuedTx = true; assert(!shouldKickReplyTe(blocked));
        blocked = base; blocked.radioBusy = true; blocked.hasQueuedTx = true; assert(!shouldKickReplyTe(blocked));

        // Idle sync reply while STA is associated waits 180 ms after TE end and 120 ms between syncs.
        ReplyTeKickInput syncWait = base;
        syncWait.lastTeEndUS = 100000ULL;
        syncWait.nowUS = 250000ULL;
        assert(!shouldKickReplyTe(syncWait));
        syncWait.nowUS = 280000ULL;
        assert(shouldKickReplyTe(syncWait));
        syncWait.lastSyncTxUS = 200000ULL;
        assert(!shouldKickReplyTe(syncWait));
        syncWait.lastSyncTxUS = 160000ULL;
        assert(shouldKickReplyTe(syncWait));

        // Urgent MI/UMI sync or unassociated STA uses faster cooldowns.
        ReplyTeKickInput urgentWait = base;
        urgentWait.urgentSync = true;
        urgentWait.lastTeEndUS = 100000ULL;
        urgentWait.lastSyncTxUS = 115000ULL;
        urgentWait.nowUS = 115000ULL;
        assert(!shouldKickReplyTe(urgentWait));
        urgentWait.nowUS = 116000ULL;
        assert(shouldKickReplyTe(urgentWait));

        ReplyTeKickInput unassoc = base;
        unassoc.staAssociated = false;
        unassoc.lastTeEndUS = 100000ULL;
        unassoc.nowUS = 148000ULL;
        assert(shouldKickReplyTe(unassoc));

        // Queued AirDrop TX allows faster 16 ms STA cooldown and bypasses sync spacing.
        ReplyTeKickInput txWait = base;
        txWait.hasQueuedTx = true;
        txWait.lastTeEndUS = 100000ULL;
        txWait.lastSyncTxUS = 114000ULL;
        txWait.nowUS = 115000ULL;
        assert(!shouldKickReplyTe(txWait));
        txWait.nowUS = 116000ULL;
        assert(shouldKickReplyTe(txWait));
    }

    // Self-healing error backoff and bounded recovery cooldown.
    {
        const AwdlErrorAction e0 = computeAwdlErrorAction(0, 0);
        assert(!e0.teardown && !e0.disable && e0.delayMs == 0U);
        const AwdlErrorAction e1 = computeAwdlErrorAction(1, 0);
        const AwdlErrorAction e2 = computeAwdlErrorAction(2, 0);
        const AwdlErrorAction e3 = computeAwdlErrorAction(3, 0);
        const AwdlErrorAction e4 = computeAwdlErrorAction(4, 0);
        assert(!e1.teardown && !e1.disable && e1.delayMs == 250U);
        assert(!e2.teardown && !e2.disable && e2.delayMs == 500U);
        assert(!e3.teardown && !e3.disable && e3.delayMs == 1000U);
        assert(!e4.teardown && !e4.disable && e4.delayMs == 2000U);

        const AwdlErrorAction r0 = computeAwdlErrorAction(5, 0);
        const AwdlErrorAction r2 = computeAwdlErrorAction(5, 2);
        const AwdlErrorAction r4 = computeAwdlErrorAction(5, 4);
        const AwdlErrorAction r8 = computeAwdlErrorAction(5, 8);
        assert(r0.teardown && !r0.disable && r0.delayMs == 5000U);
        assert(r2.teardown && !r2.disable && r2.delayMs == 15000U);
        assert(r4.teardown && !r4.disable && r4.delayMs == 30000U);
        assert(r8.teardown && r8.disable && r8.delayMs == 0U);
    }

    puts("ItlIwmHelpers (AC 8260): MAC in-place, leave-BSS, AWDL coex, TE watchdog/kick, error recovery & classifiers: passed");
    return 0;
}
