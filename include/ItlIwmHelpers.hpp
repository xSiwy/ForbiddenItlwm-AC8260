// Kernel-free helpers for Intel AC 8260 (hal_iwm / ItlIwm) Wi-Fi stability and AWDL coex.
// Kept free of IOKit/net80211 types so host unit tests (tests/iwm_ac8260_helpers.cpp) can verify all logic.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ItlIwmAC8260 {

// Mirrors IWM_FLAG_* bit positions from itlwm/hal_iwm/if_iwmvar.h without pulling in kernel headers.
enum : uint32_t {
    kFlagRfkill        = 0x02,
    kFlagScanning      = 0x04,
    kFlagMacActive     = 0x08,
    kFlagBindingActive = 0x10,
    kFlagStaActive     = 0x20,
    kFlagTeActive      = 0x40,
    kFlagHwErr         = 0x80,
    kFlagShutdown      = 0x100,
    kFlagBgscan        = 0x200,
};

// Mirrors enum ieee80211_state values used for MAC-in-place eligibility.
enum : int {
    kStateInit = 0,
    kStateScan = 1,
    kStateAuth = 2,
    kStateAssoc = 3,
    kStateRun = 4,
};

struct MacApplyInput {
    bool running;
    int icState;
    uint32_t scFlags;
    bool macInPlaceOff;
    bool umacScan;
};

// Whether ItlIwm::applyMacAddress() may update ic_myaddr and re-send IWM_SCAN_CFG_CMD in place
// instead of tearing down and reloading firmware. Only safe while idle/scanning with no active
// MAC/STA context and no scan currently running on the firmware.
inline bool canApplyMacInPlace(const MacApplyInput &in)
{
    if (!in.running || in.macInPlaceOff || !in.umacScan)
        return false;
    if (in.icState > kStateScan)
        return false;
    const uint32_t blocking = kFlagMacActive | kFlagStaActive | kFlagHwErr |
                              kFlagShutdown | kFlagRfkill | kFlagScanning | kFlagBgscan;
    return (in.scFlags & blocking) == 0;
}

struct LeaveBssInput {
    bool leaving;
    bool isSta;
    bool isRun;
    bool hasBss;
    bool portValid;
    bool running;
    bool staActive;
    uint32_t scFlags;
    bool mfp;
    bool txRxProt;
    bool ccmp;
};

inline bool shouldSendLeaveDeauth(const LeaveBssInput &in)
{
    if (in.leaving || !in.isSta || !in.isRun || !in.hasBss || !in.portValid || !in.running || !in.staActive)
        return false;
    const uint32_t blocking = kFlagHwErr | kFlagRfkill | kFlagShutdown;
    return (in.scFlags & blocking) == 0;
}

inline bool shouldProtectLeaveDeauth(const LeaveBssInput &in)
{
    return in.mfp && in.txRxProt && in.ccmp;
}

// If iwm_stop released the gate during teardown/deauth and a newer stop+init cycle already
// brought the firmware back up (different generation and IFF_RUNNING set), skip this stale stop.
inline bool shouldSkipSupersededStop(int beforeGen, int afterGen, bool stillRunning)
{
    return beforeGen != afterGen && stillRunning;
}

// AWDL coex helpers for ItlIwm (Intel AC 8260 / iwm-8000C-36.ucode).
static const uint8_t kAwdlBssid[6] = {0x00, 0x25, 0x00, 0xff, 0x94, 0x73};

inline bool isAwdlCoexEnabled(bool optInFlag, bool iwmOffFlag, bool globalAwdlOffFlag, bool buildAllowed)
{
    return optInFlag && !iwmOffFlag && !globalAwdlOffFlag && buildAllowed;
}

// Self-heals a wedged P2P_DEVICE Time Event if firmware drops or never delivers HOST_EVENT_END.
// Default 1.0 s exceeds max_delay (500 TU ~= 512 ms) + max duration (100 TU ~= 102 ms).
inline bool isTeStuck(bool teActive, uint64_t teStartedUS, uint64_t nowUS,
                      uint64_t maxDurationUS = 1000000ULL)
{
    return teActive && teStartedUS > 0 && nowUS >= teStartedUS &&
           (nowUS - teStartedUS) > maxDurationUS;
}

struct ReplyTeKickInput {
    bool fromPeer;
    bool teActive;
    bool tePending;
    bool kickPending;
    bool macActive;
    bool bindingActive;
    bool radioBusy;
    bool hasQueuedTx;
    uint64_t nowUS;
    uint64_t lastTeEndUS;
    uint64_t lastSyncTxUS;
    bool staAssociated;
    bool urgentSync;
};

// Decides whether a peer frame received outside an active TE should schedule a 1 ms reply TE
// while preserving STA airtime: fast 16 ms during active TX/urgent sync, calm 180 ms when STA is
// associated and AWDL is idle so peer PSF beacons never starve AP beacons.
inline bool shouldKickReplyTe(const ReplyTeKickInput &in)
{
    if (!in.fromPeer || in.teActive || in.tePending || in.kickPending ||
        !in.macActive || !in.bindingActive || in.radioBusy)
        return false;
    const bool urgent = in.hasQueuedTx || in.urgentSync;
    const uint64_t cooldownUS = urgent ? 16000ULL : (in.staAssociated ? 180000ULL : 48000ULL);
    if (in.lastTeEndUS > 0 && in.nowUS >= in.lastTeEndUS && (in.nowUS - in.lastTeEndUS) < cooldownUS)
        return false;
    if (urgent)
        return true;
    const uint64_t syncGapUS = in.staAssociated ? 120000ULL : 14000ULL;
    return !in.lastSyncTxUS || in.nowUS < in.lastSyncTxUS || (in.nowUS - in.lastSyncTxUS) >= syncGapUS;
}

// Validates and chooses an AWDL social channel (6 on 2.4 GHz, 44 or 149 on 5 GHz).
inline uint8_t selectAwdlChannel(uint8_t requested, bool band5GHzSupported)
{
    if (requested == 6)
        return 6;
    if (band5GHzSupported && (requested == 44 || requested == 149))
        return requested;
    return band5GHzSupported ? 149 : 6;
}

// VHT 80 MHz primary-channel position (matches IWM_PHY_VHT_CTRL_POS_*) for 5 GHz AWDL social
// channels, or -1 when 80 MHz does not apply (e.g. 2.4 GHz channel 6).
constexpr int awdlVht80CtrlPos(uint8_t channel)
{
    return channel == 149 ? 0x1 : (channel == 44 ? 0x4 : -1);
}

// First 20 MHz sub-channel of the 80 MHz block containing `channel`, or 0 if not an 80 MHz AWDL channel.
constexpr uint8_t awdlVht80BlockStart(uint8_t channel)
{
    return channel == 149 ? 149 : (channel == 44 ? 36 : 0);
}

struct AwdlCoexWindow {
    uint32_t listenDurationTU;
    uint32_t tickIntervalMs;
};

// Encodes Intel 8000-series (hal_iwm) rate_n_flags for unicast AWDL Data frames:
// 0..3: legacy OFDM 12/24/36/54 Mbps; 4: HT20 1x1 MCS 7 (65 Mbps);
// 5..8: HT20 2x2 LGI MCS 12..15 (78/104/117/130 Mbps); 9: HT20 2x2 SGI MCS 15 (144 Mbps);
// 10..14: VHT80 2x2 MCS 4/6/7/8 LGI & MCS 9 SGI (351/526/585/702/866 Mbps) on 80 MHz PHY.
inline uint32_t awdlRateNFlagsForStep(unsigned step, uint8_t validTxAntMask,
                                      bool allowHt, bool allowMimo2,
                                      bool allowVht80 = false)
{
    uint32_t singleAnt = 1U;
    if (validTxAntMask & 1U)
        singleAnt = 1U;
    else if (validTxAntMask & 2U)
        singleAnt = 2U;
    else if (validTxAntMask & 4U)
        singleAnt = 4U;

    const bool hasDualAnt = (validTxAntMask & 0x3U) == 0x3U;
    if (!allowHt && step > 3U)
        step = 3U;
    if ((!allowVht80 || !allowMimo2 || !hasDualAnt) && step > 9U)
        step = 9U;
    if (step > 14U)
        step = 14U;

    // Legacy OFDM PLCP codes from itlwm/hal_iwm/rs.h (12M=5, 24M=9, 36M=11, 54M=3).
    static const uint32_t kOfdmPlcp[4] = {5U, 9U, 11U, 3U};
    if (step <= 3U)
        return kOfdmPlcp[step] | (singleAnt << 14);

    // HT 20 MHz (RATE_MCS_HT_MSK = 1 << 8, RATE_MCS_SGI_MSK = 1 << 13).
    if (step == 4U || !allowMimo2 || !hasDualAnt)
        return (1U << 8) | 7U | (singleAnt << 14); // HT SISO MCS 7 (65 Mbps)
    if (step <= 8U) {
        const uint32_t mcs = step + 7U; // steps 5..8 -> HT MIMO2 LGI MCS 12..15 (78..130 Mbps)
        return (1U << 8) | mcs | (0x3U << 14);
    }
    if (step == 9U)
        return (1U << 8) | (1U << 13) | 15U | (0x3U << 14); // HT MIMO2 SGI MCS 15 (144 Mbps)

    // VHT 80 MHz 2x2 MIMO (RATE_MCS_VHT_MSK=1<<26, CHAN_WIDTH_80=2<<11, NSS2=1<<4, ANT_AB=3<<14).
    static const uint32_t kVht80Mcs[5] = {4U, 6U, 7U, 8U, 9U};
    const uint32_t sgi = (step == 14U) ? (1U << 13) : 0U;
    return (1U << 26) | (2U << 11) | sgi | (1U << 4) | kVht80Mcs[step - 10U] | (0x3U << 14);
}

inline unsigned awdlRateMbpsForStep(unsigned step)
{
    static const unsigned kMbps[15] = {
        12U, 24U, 36U, 54U, 65U, 78U, 104U, 117U, 130U, 144U,
        351U, 526U, 585U, 702U, 866U
    };
    return kMbps[step > 14U ? 14U : step];
}

// Tracks real bulk file-transfer bursts (>= 16 data frames within 1 s) so discovery mDNS frames
// never trigger bulk TE timing while file transfers immediately ramp airtime up.
inline void noteAwdlBulkFrame(uint64_t &windowStartUS, uint32_t &windowFrames,
                              uint64_t &lastBulkUS, uint64_t nowUS)
{
    if (!windowStartUS || nowUS < windowStartUS || (nowUS - windowStartUS) >= 1000000ULL) {
        windowStartUS = nowUS;
        windowFrames = 1U;
    } else {
        ++windowFrames;
    }
    if (windowFrames >= 16U)
        lastBulkUS = nowUS;
}

inline bool isBulkTransferActive(uint64_t lastBulkUS, uint64_t nowUS)
{
    return lastBulkUS != 0 && nowUS >= lastBulkUS && (nowUS - lastBulkUS) < 1200000ULL;
}

// Conservative time-sharing budget: calm 24 TU / 200 ms while STA is idle, 64 TU / 40 ms on light
// data, and 80 TU / 24 ms only during verified bulk file transfers (still < 100 TU beacon interval).
inline AwdlCoexWindow computeAwdlWindow(bool staAssociated, uint32_t overrideDurationTU,
                                        bool dataActive = false, bool bulkActive = false)
{
    AwdlCoexWindow w {};
    if (overrideDurationTU >= 16 && overrideDurationTU <= 100) {
        w.listenDurationTU = overrideDurationTU;
    } else if (bulkActive) {
        w.listenDurationTU = 80;
    } else if (dataActive) {
        w.listenDurationTU = 64;
    } else {
        w.listenDurationTU = staAssociated ? 24 : 48;
    }
    w.tickIntervalMs = bulkActive ? 24 : (dataActive ? 40 : (staAssociated ? 200 : 80));
    return w;
}

struct AwdlQuotaSplit {
    uint32_t staQuota;
    uint32_t awdlQuota;
    uint32_t awdlMaxDurationTU;
};

// Static TIME_QUOTA split (out of IWM_MAX_QUOTA = 128) for non-DYNAMIC_QUOTA firmware (iwm-8000C-36).
// Keeps ~81% STA airtime and caps off-channel residency at 32 TU while idle, expanding to 50/50
// (64 TU cap) only during active AirDrop transfers so AP beacons stay reliable.
inline AwdlQuotaSplit computeAwdlQuota(bool awdlActive, bool dataActive, bool noMaxDur = false)
{
    if (!awdlActive)
        return {128U, 0U, 0U};
    if (dataActive)
        return {64U, 64U, noMaxDur ? 0U : 64U};
    return {104U, 24U, noMaxDur ? 0U : 32U};
}

// Yields radio back to STA on consecutive missed beacons before net80211 drops the association.
inline uint64_t awdlBmissPauseUS(uint32_t missed, uint32_t bmissThres)
{
    if (missed < 3U)
        return 0ULL;
    return missed > bmissThres ? 5000000ULL : 2000000ULL;
}

struct AwdlAlignedTick {
    bool startNow;
    uint32_t delayMs;
};

// Phase-locks P2P_DEV listen Time Events to the peer's next present Availability Window (3 ms lead).
// Defers starting a TE only when peer timing is fresh and the next present AW is >14 ms away (<=400 ms).
inline AwdlAlignedTick computeAlignedTick(bool hasPeerTiming, bool inAwStart,
                                          uint64_t aheadNowUS, uint64_t aheadAfterGapUS,
                                          uint32_t minAfterGapMs, uint32_t fallbackMs)
{
    AwdlAlignedTick out {true, fallbackMs};
    if (!hasPeerTiming)
        return out;
    if (!inAwStart && aheadNowUS > 14000ULL && aheadNowUS <= 400000ULL) {
        out.startNow = false;
        const uint32_t ms = static_cast<uint32_t>((aheadNowUS - 3000ULL) / 1000ULL);
        out.delayMs = ms < 5U ? 5U : ms;
        return out;
    }
    if (aheadAfterGapUS > 0 && aheadAfterGapUS <= 400000ULL) {
        const uint64_t targetUS = static_cast<uint64_t>(minAfterGapMs) * 1000ULL + aheadAfterGapUS;
        const uint64_t leadUS = targetUS > 3000ULL ? (targetUS - 3000ULL) : 1000ULL;
        uint32_t ms = static_cast<uint32_t>(leadUS / 1000ULL);
        if (ms < minAfterGapMs)
            ms = minAfterGapMs;
        if (ms > 320U)
            ms = 320U;
        out.delayMs = ms;
    }
    return out;
}

inline bool sameMac(const uint8_t *a, const uint8_t *b)
{
    for (unsigned i = 0; i < 6; ++i)
        if (a[i] != b[i])
            return false;
    return true;
}

// Identifies an unprotected AWDL Vendor Specific Action frame (0xD0, BSSID 00:25:00:ff:94:73,
// category 0x7F, Apple OUI 00:17:f2, type 0x08).
inline bool isAwdlActionFrame(const uint8_t *frame, size_t len)
{
    if (!frame || len < 29)
        return false;
    if (frame[0] != 0xd0)
        return false;
    if (!sameMac(frame + 16, kAwdlBssid))
        return false;
    return frame[24] == 0x7f && frame[25] == 0x00 && frame[26] == 0x17 &&
           frame[27] == 0xf2 && frame[28] == 0x08;
}

// Identifies an AWDL 802.11 Data / QoS Data frame (type=2, ToDS=0/FromDS=0, BSSID in addr3).
inline bool isAwdlDataFrame(const uint8_t *frame, size_t len)
{
    if (!frame || len < 24)
        return false;
    const uint8_t type = frame[0] & 0x0c;
    const uint8_t subtype = frame[0] & 0xf0;
    if (type != 0x08) // IEEE80211_FC0_TYPE_DATA
        return false;
    // Exclude Null / QoS-Null data frames (bit 6 = 0x40 in FC0).
    if (subtype & 0x40)
        return false;
    // AWDL data frames are IBSS/NoDS (ToDS=0, FromDS=0).
    if ((frame[1] & 0x03) != 0)
        return false;
    return sameMac(frame + 16, kAwdlBssid);
}

struct AwdlErrorAction {
    bool teardown;
    bool disable;
    uint32_t delayMs;
};

// Transient firmware TE/context errors back off exponentially instead of burning 5 retries in
// <200 ms; persistent errors tear down and self-heal on a bounded cooldown before giving up.
inline AwdlErrorAction computeAwdlErrorAction(uint8_t consecErrors, uint8_t recoveries,
                                              uint8_t maxConsec = 5U, uint8_t maxRecoveries = 8U)
{
    if (consecErrors == 0)
        return {false, false, 0U};
    if (consecErrors < maxConsec) {
        const uint8_t shift = consecErrors > 4U ? 3U : static_cast<uint8_t>(consecErrors - 1U);
        const uint32_t ms = 250U << shift; // 250, 500, 1000, 2000 ms
        return {false, false, ms > 2000U ? 2000U : ms};
    }
    if (recoveries < maxRecoveries) {
        const uint32_t cooldownMs = recoveries < 2U ? 5000U : (recoveries < 4U ? 15000U : 30000U);
        return {true, false, cooldownMs};
    }
    return {true, true, 0U};
}

// Computes the DQA TX queue index for management frames on ItlIwm.
inline int mgmtTxQueueIndex(bool dqaSupported, int dqaMinMgmtQueue, int ac)
{
    return dqaSupported ? (dqaMinMgmtQueue + ac) : ac;
}

} // namespace ItlIwmAC8260
