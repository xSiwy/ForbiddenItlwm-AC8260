// Host unit tests for BTLEAdvFixup/BTLEAdvLegacy42.hpp (-btlelegacy42 BT 5.0 Ext Adv -> BT 4.2 Legacy Adv translator).
#include <BTLEAdvLegacy42.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace BTLEAdv;

static uint16_t cmdOp(const Legacy42Cmd &c) {
    return uint16_t(c.bytes[0] | (c.bytes[1] << 8));
}

int main() {
    Legacy42State s;
    initLegacy42State(s);

    // 1. Read Maximum Advertising Data Length (0x203A) -> reports 31 bytes (8-byte Command Complete).
    {
        const uint8_t req[3] = {0x3a, 0x20, 0x00};
        Legacy42Batch b = processLegacy42Command(s, req, sizeof(req));
        assert(b.intercepted && b.originalOpcode == kOpExtReadMaxAdvDataLen);
        assert(b.replyStatus == 0x00 && b.replyExtraLen == 2 && b.replyExtra[0] == 31 && b.replyExtra[1] == 0);
        assert(b.cmdCount == 0);

        Legacy42MarkerQueue q {};
        assert(pushLegacy42Marker(q, b).index >= 0);
        uint8_t ev[12] = {0x0e, 10, 0x01, 0x09, 0x10, 0x00, 1, 2, 3, 4, 5, 6};
        bool matched = false;
        const size_t n = rewriteLegacy42Marker(q, ev, sizeof(ev), sizeof(ev), &matched);
        assert(matched && n == 8 && ev[1] == 6 && ev[3] == 0x3a && ev[4] == 0x20 &&
               ev[5] == 0x00 && ev[6] == 31 && ev[7] == 0);
    }

    // 2. Read Number of Supported Advertising Sets (0x203B) -> reports 4 sets (7-byte Command Complete).
    {
        const uint8_t req[3] = {0x3b, 0x20, 0x00};
        Legacy42Batch b = processLegacy42Command(s, req, sizeof(req));
        assert(b.intercepted && b.replyExtraLen == 1 && b.replyExtra[0] == 4);
        Legacy42MarkerQueue q {};
        assert(pushLegacy42Marker(q, b).index >= 0);
        uint8_t ev[12] = {0x0e, 10, 0x01, 0x09, 0x10, 0x00, 1, 2, 3, 4, 5, 6};
        bool matched = false;
        const size_t n = rewriteLegacy42Marker(q, ev, sizeof(ev), sizeof(ev), &matched);
        assert(matched && n == 7 && ev[1] == 5 && ev[3] == 0x3b && ev[4] == 0x20 && ev[6] == 4);
    }

    // 3. Full Apple AirDrop (Continuity 0x05) Extended Advertising setup on handle 1 -> Legacy 4.2 sequence.
    {
        // 0x2036 Set Ext Adv Params (handle 1, non-connectable non-scannable legacy, int=0x0030..0x0040, ch=0x07, own=Random)
        uint8_t params[3 + 25] = {0x36, 0x20, 25};
        params[3] = 1;       // handle
        params[4] = 0x10;    // properties: legacy non-conn non-scan -> 0x03 ADV_NONCONN_IND
        params[5] = 0x00;
        params[6] = 0x30;    // intMin = 0x000030
        params[9] = 0x40;    // intMax = 0x000040
        params[12] = 0x07;   // channel map
        params[13] = 0x01;   // own addr type = Random
        Legacy42Batch bp = processLegacy42Command(s, params, sizeof(params));
        assert(bp.intercepted && bp.replyStatus == 0x00 && bp.replyExtraLen == 1 && bp.replyExtra[0] == 0x00);
        assert(bp.cmdCount == 0); // not enabled yet

        // Verify 0x2036 Command Complete is 7 bytes (includes Selected_TX_Power).
        Legacy42MarkerQueue q {};
        assert(pushLegacy42Marker(q, bp).index >= 0);
        uint8_t ev[12] = {0x0e, 10, 0x01, 0x09, 0x10, 0x00, 0, 0, 0, 0, 0, 0};
        bool matched = false;
        assert(rewriteLegacy42Marker(q, ev, sizeof(ev), sizeof(ev), &matched) == 7);
        assert(matched && ev[1] == 5 && ev[3] == 0x36 && ev[4] == 0x20 && ev[5] == 0x00 && ev[6] == 0x00);

        // 0x2035 Set Adv Set Random Address for handle 1
        const uint8_t randAddr[3 + 7] = {0x35, 0x20, 7, 1, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xc1};
        Legacy42Batch br = processLegacy42Command(s, randAddr, sizeof(randAddr));
        assert(br.intercepted && br.replyStatus == 0x00 && br.cmdCount == 0);

        // 0x2037 Set Ext Adv Data: 28-byte Apple AirDrop Continuity payload (<= 31 bytes)
        uint8_t airdropAd[28] = {
            0x02, 0x01, 0x1a,                         // Flags (3 bytes)
            24, 0xff, 0x4c, 0x00, 0x05, 0x12,         // Apple Continuity AirDrop TLV (25 bytes)
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x00, 0x00
        };
        uint8_t setData[3 + 4 + 28] = {0x37, 0x20, 4 + 28, 1, 0x03, 0x01, 28};
        memcpy(setData + 7, airdropAd, 28);
        Legacy42Batch bd = processLegacy42Command(s, setData, sizeof(setData));
        assert(bd.intercepted && bd.replyStatus == 0x00 && bd.cmdCount == 0);

        // 0x2039 Enable handle 1 -> must emit: 0x2005 (random addr), 0x2006 (params), 0x2008 (adv data), 0x200A (enable=1)
        const uint8_t en[3 + 6] = {0x39, 0x20, 6, 0x01, 0x01, 1, 0x00, 0x00, 0x00};
        Legacy42Batch be = processLegacy42Command(s, en, sizeof(en));
        assert(be.intercepted && be.replyStatus == 0x00 && be.cmdCount == 4);
        assert(cmdOp(be.cmds[0]) == kOpLegacyRandomAddr && !memcmp(be.cmds[0].bytes + 3, randAddr + 4, 6));
        assert(cmdOp(be.cmds[1]) == kOpLegacyAdvParams && be.cmds[1].bytes[7] == 0x03 && be.cmds[1].bytes[8] == 0x01);
        // BT 4.2 requires min >= 0x00A0 (100 ms) for ADV_NONCONN_IND (0x03).
        assert(be.cmds[1].bytes[3] == 0xa0 && be.cmds[1].bytes[4] == 0x00 &&
               be.cmds[1].bytes[5] == 0xa0 && be.cmds[1].bytes[6] == 0x00);
        assert(cmdOp(be.cmds[2]) == kOpLegacyAdvData && be.cmds[2].bytes[3] == 28 &&
               !memcmp(be.cmds[2].bytes + 4, airdropAd, 28));
        assert(cmdOp(be.cmds[3]) == kOpLegacyAdvEnable && be.cmds[3].bytes[3] == 0x01);
        assert(s.legacyAdvertising && s.activeHandle == 1 && s.advertisedCount == 1 &&
               s.lastAdvertisedScore == 4 && s.airDropAdvCount == 1 &&
               (s.appleSubTypesMask & (1U << 5)) != 0);
    }

    // 4. Priority selection: enable a generic non-Apple set on handle 2 -> AirDrop handle 1 MUST stay active
    //    WITHOUT interrupting radio (0 legacy commands emitted, advertisedCount unchanged)!
    {
        uint8_t setData2[3 + 4 + 6] = {0x37, 0x20, 10, 2, 0x03, 0x01, 6, 0x05, 0x09, 'T', 'e', 's', 't'};
        assert(processLegacy42Command(s, setData2, sizeof(setData2)).intercepted);
        const uint32_t prevAdvCount = s.advertisedCount;
        const uint8_t en2[3 + 6] = {0x39, 0x20, 6, 0x01, 0x01, 2, 0x00, 0x00, 0x00};
        Legacy42Batch b2 = processLegacy42Command(s, en2, sizeof(en2));
        assert(b2.intercepted && s.activeHandle == 1);
        assert(b2.cmdCount == 0 && s.advertisedCount == prevAdvCount);
    }

    // 4b. Priority drop on active handle data update: if handle 1 drops to generic while handle 2 has Apple
    //     Continuity, translator switches hardware advertiser to handle 2 cleanly.
    {
        uint8_t cont2[3 + 4 + 8] = {0x37, 0x20, 12, 2, 0x03, 0x01, 8, 7, 0xff, 0x4c, 0x00, 0x10, 0x02, 0x01, 0x00};
        Legacy42Batch bc2 = processLegacy42Command(s, cont2, sizeof(cont2));
        assert(bc2.intercepted && s.activeHandle == 1 && bc2.cmdCount == 0); // AirDrop (3) still beats Continuity (2)

        uint8_t demote1[3 + 4 + 5] = {0x37, 0x20, 9, 1, 0x03, 0x01, 5, 0x04, 0x09, 'L', 'o', 'w'};
        Legacy42Batch bd1 = processLegacy42Command(s, demote1, sizeof(demote1));
        assert(bd1.intercepted && s.legacyAdvertising && s.activeHandle == 2);
        assert(bd1.cmdCount >= 3 && cmdOp(bd1.cmds[0]) == kOpLegacyAdvEnable && bd1.cmds[0].bytes[3] == 0x00);

        // Restore handle 1 back to AirDrop (score 3) so step 5 tests handle 1 -> handle 2 fallback on disable.
        uint8_t restore1[3 + 4 + 9] = {0x37, 0x20, 13, 1, 0x03, 0x01, 9, 8, 0xff, 0x4c, 0x00, 0x05, 0x12, 0, 0, 0};
        Legacy42Batch br1 = processLegacy42Command(s, restore1, sizeof(restore1));
        assert(br1.intercepted && s.activeHandle == 1);
    }

    // 4c. Fixed patcher address (94:50:64:d0:78:6b) MUST be rejected in both 0x2005 and 0x2035.
    {
        Legacy42State priv;
        initLegacy42State(priv);
        const uint8_t fixedLegacy[9] = {0x05, 0x20, 6, 0x94, 0x50, 0x64, 0xd0, 0x78, 0x6b};
        assert(!processLegacy42Command(priv, fixedLegacy, sizeof(fixedLegacy)).intercepted);
        assert(!priv.hasGeneralRandomAddr);

        const uint8_t fixedExt[10] = {0x35, 0x20, 7, 1, 0x94, 0x50, 0x64, 0xd0, 0x78, 0x6b};
        Legacy42Batch bf = processLegacy42Command(priv, fixedExt, sizeof(fixedExt));
        assert(bf.intercepted && bf.replyStatus == 0x00 && !priv.sets[1].hasRandomAddr);
    }

    // 5. Disabling handle 1 automatically falls back to handle 2; disabling all (numSets=0) emits 0x200A(0).
    {
        const uint8_t dis1[3 + 6] = {0x39, 0x20, 6, 0x00, 0x01, 1, 0x00, 0x00, 0x00};
        Legacy42Batch b = processLegacy42Command(s, dis1, sizeof(dis1));
        assert(b.intercepted && s.legacyAdvertising && s.activeHandle == 2);
        assert(cmdOp(b.cmds[0]) == kOpLegacyAdvEnable && b.cmds[0].bytes[3] == 0x00);

        const uint8_t disAll[3 + 2] = {0x39, 0x20, 2, 0x00, 0x00};
        Legacy42Batch ba = processLegacy42Command(s, disAll, sizeof(disAll));
        assert(ba.intercepted && !s.legacyAdvertising && s.activeHandle == -1);
        assert(ba.cmdCount == 1 && cmdOp(ba.cmds[0]) == kOpLegacyAdvEnable && ba.cmds[0].bytes[3] == 0x00);
    }

    // 6. AD-element boundary safe truncation (>31 bytes never emits a split AD element).
    {
        // AD1: 3 bytes (Flags), AD2: 20 bytes (Apple Continuity), AD3: 15 bytes (too big -> omitted cleanly)
        uint8_t big[38] = {};
        big[0] = 2; big[1] = 0x01; big[2] = 0x1a;
        big[3] = 19; big[4] = 0xff; big[5] = 0x4c; big[6] = 0x00; big[7] = 0x10;
        big[23] = 14; big[24] = 0x09;
        uint8_t out[31];
        const uint8_t fitted = fitLegacyAdData(big, sizeof(big), out);
        assert(fitted == 23);
        assert(out[0] == 2 && out[3] == 19 && out[23] == 0);
        assert(scoreLegacyAdPayload(out, fitted) == 2);
    }

    // 7. Live data update (0x2037) on active handle emits single 0x2008 without disabling advertising.
    {
        const uint8_t en2[3 + 6] = {0x39, 0x20, 6, 0x01, 0x01, 2, 0x00, 0x00, 0x00};
        (void)processLegacy42Command(s, en2, sizeof(en2));
        assert(s.legacyAdvertising && s.activeHandle == 2);
        uint8_t upd[3 + 4 + 4] = {0x37, 0x20, 8, 2, 0x03, 0x01, 4, 0x03, 0x09, 'O', 'K'};
        Legacy42Batch bu = processLegacy42Command(s, upd, sizeof(upd));
        assert(bu.intercepted && bu.cmdCount == 1 && cmdOp(bu.cmds[0]) == kOpLegacyAdvData);
        assert(bu.cmds[0].bytes[3] == 4 && bu.cmds[0].bytes[6] == 'O' && bu.cmds[0].bytes[7] == 'K');
    }

    // 8. Clear sets (0x203D) disables legacy adv; HCI Reset (0x0C03) passes through and clears state.
    {
        const uint8_t clr[3] = {0x3d, 0x20, 0x00};
        Legacy42Batch bc = processLegacy42Command(s, clr, sizeof(clr));
        assert(bc.intercepted && !s.legacyAdvertising && bc.cmdCount == 1 &&
               cmdOp(bc.cmds[0]) == kOpLegacyAdvEnable && bc.cmds[0].bytes[3] == 0x00);

        const uint8_t rst[3] = {0x03, 0x0c, 0x00};
        Legacy42Batch br = processLegacy42Command(s, rst, sizeof(rst));
        assert(!br.intercepted && !s.hasGeneralRandomAddr);
    }

    // 9. Marker queue ignores unrelated opcodes (e.g. IRK marker 0x1001) and handles wrap/drop/clear.
    {
        Legacy42MarkerQueue q {};
        Legacy42Batch b {};
        b.originalOpcode = kOpExtSetAdvEnable;
        b.replyStatus = 0x00;
        b.replyExtraLen = 0;

        Legacy42MarkerSlot s1 = pushLegacy42Marker(q, b);
        assert(s1.index == 0 && q.count == 1);
        uint8_t irkEv[14] = {0x0e, 12, 0x01, 0x01, 0x10, 0x00};
        bool matched = false;
        assert(rewriteLegacy42Marker(q, irkEv, sizeof(irkEv), sizeof(irkEv), &matched) == 14 && !matched);
        assert(q.count == 1);

        dropLegacy42Marker(q, s1);
        assert(q.count == 0);

        for (int i = 0; i < Legacy42MarkerQueue::kCap; ++i)
            assert(pushLegacy42Marker(q, b).index >= 0);
        assert(pushLegacy42Marker(q, b).index == -1);
        clearLegacy42Markers(q);
        assert(q.count == 0);
    }

    // 10. BT 4.2 capability spoofing (0x2003 LE Features bit 12, 0x1002 Supported Cmds 0x2035..0x203D, 0x1001 Version).
    {
        uint32_t bit = 0;
        // 0x2003 LE Read Local Supported Features (BT 4.2 has bit 12 = 0)
        uint8_t leFeat[14] = {0x0e, 12, 1, 0x03, 0x20, 0x00, 0x3f, 0x00, 0, 0, 0, 0, 0, 0};
        assert(patchLegacy42Capabilities(leFeat, sizeof(leFeat), &bit) && bit == 1);
        assert((leFeat[7] & 0x10) == 0x10 && (leFeat[7] & ~0x10) == 0);
        // Second call is a no-op (already set)
        assert(!patchLegacy42Capabilities(leFeat, sizeof(leFeat), &bit) && bit == 0);

        // 0x1002 Read Local Supported Commands (70-byte CC; octets 36..37 are at event[42..43])
        uint8_t cmds[70] = {};
        cmds[0] = 0x0e; cmds[1] = 68; cmds[2] = 1; cmds[3] = 0x02; cmds[4] = 0x10; cmds[5] = 0x00;
        assert(patchLegacy42Capabilities(cmds, sizeof(cmds), &bit) && bit == 2);
        assert(cmds[42] == 0xfe && cmds[43] == 0x03);
        assert(!patchLegacy42Capabilities(cmds, sizeof(cmds), &bit) && bit == 0);

        // 0x1001 Read Local Version Information (BT 4.2 = 0x08 -> bumped to BT 5.0 = 0x09)
        uint8_t ver[14] = {0x0e, 12, 1, 0x01, 0x10, 0x00, 0x08, 0x00, 0x01, 0x08, 0x02, 0x00, 0x00, 0x01};
        assert(patchLegacy42Capabilities(ver, sizeof(ver), &bit) && bit == 4);
        assert(ver[6] == 0x09 && ver[9] == 0x09);
        assert(!patchLegacy42Capabilities(ver, sizeof(ver), &bit) && bit == 0);

        // Error status (0x01) or short 0x1002 buffer must not be modified.
        uint8_t errFeat[14] = {0x0e, 12, 1, 0x03, 0x20, 0x01, 0x00, 0x00, 0, 0, 0, 0, 0, 0};
        assert(!patchLegacy42Capabilities(errFeat, sizeof(errFeat), &bit) && errFeat[7] == 0);
        uint8_t shortCmds[32] = {0x0e, 30, 1, 0x02, 0x10, 0x00};
        assert(!patchLegacy42Capabilities(shortCmds, sizeof(shortCmds), &bit));
    }

    // 11. Compound Apple Continuity AirDrop scoring, connectable ADV_IND interval preservation, and HCI status monitor.
    {
        // Compound Apple Continuity: Nearby Info (0x10, len 2) followed by AirDrop (0x05, len 2) inside one 0xFF block.
        const uint8_t compound[] = {11, 0xff, 0x4c, 0x00, 0x10, 0x02, 0x01, 0x00, 0x05, 0x02, 0xaa, 0xbb};
        uint32_t mask = 0;
        assert(scoreLegacyAdPayload(compound, sizeof(compound), &mask) == 4 &&
               mask == ((1U << 0x10) | (1U << 0x05)));
        // Nearby Action (0x0F) outranks idle Nearby Info (0x10) so active prompts stay prioritized.
        const uint8_t nearbyAction[] = {7, 0xff, 0x4c, 0x00, 0x0f, 0x02, 0x01, 0x00};
        mask = 0;
        assert(scoreLegacyAdPayload(nearbyAction, sizeof(nearbyAction), &mask) == 3 &&
               mask == (1U << 0x0f));

        // Connectable ADV_IND (0x0013) keeps 0x0030 without clamping to 0x00A0.
        Legacy42State cs;
        initLegacy42State(cs);
        uint8_t cparams[3 + 25] = {0x36, 0x20, 25};
        cparams[3] = 0; cparams[4] = 0x13; cparams[6] = 0x30; cparams[9] = 0x40; cparams[12] = 0x07; cparams[13] = 0x00;
        assert(processLegacy42Command(cs, cparams, sizeof(cparams)).intercepted);
        const uint8_t cen[3 + 6] = {0x39, 0x20, 6, 0x01, 0x01, 0, 0, 0, 0};
        Legacy42Batch cb = processLegacy42Command(cs, cen, sizeof(cen));
        assert(cb.intercepted && cb.cmdCount == 2 && cmdOp(cb.cmds[0]) == kOpLegacyAdvParams);
        assert(cb.cmds[0].bytes[7] == 0x00 && cb.cmds[0].bytes[3] == 0x30 && cb.cmds[0].bytes[5] == 0x40);

        // HCI status checker: catches 0x2006 error 0x12 and 0x200A success 0x00; ignores unrelated opcodes.
        uint32_t errCode = 0;
        bool enOk = false;
        const uint8_t ccErr[6] = {0x0e, 4, 1, 0x06, 0x20, 0x12};
        assert(legacy42HciCompletionCheck(ccErr, sizeof(ccErr), &errCode, &enOk) && errCode == 0x200612 && !enOk);
        const uint8_t ccOk[6] = {0x0e, 4, 1, 0x0a, 0x20, 0x00};
        assert(legacy42HciCompletionCheck(ccOk, sizeof(ccOk), &errCode, &enOk) && errCode == 0 && enOk);
        const uint8_t ccOther[6] = {0x0e, 4, 1, 0x09, 0x10, 0x00};
        assert(!legacy42HciCompletionCheck(ccOther, sizeof(ccOther), &errCode, &enOk) && errCode == 0 && !enOk);
    }

    // 12. Legacy LE Set Scan Enable (0x200C) duplicate filter bypass for Intel BT 4.2.
    {
        uint8_t out[5] = {};
        const uint8_t dupOn[5] = {0x0c, 0x20, 0x02, 0x01, 0x01};
        assert(clearLegacyScanDupFilter(dupOn, sizeof(dupOn), out));
        assert(out[0] == 0x0c && out[1] == 0x20 && out[2] == 0x02 && out[3] == 0x01 && out[4] == 0x00);

        const uint8_t dupOff[5] = {0x0c, 0x20, 0x02, 0x01, 0x00};
        assert(!clearLegacyScanDupFilter(dupOff, sizeof(dupOff), out));

        const uint8_t scanOff[5] = {0x0c, 0x20, 0x02, 0x00, 0x01};
        assert(!clearLegacyScanDupFilter(scanOff, sizeof(scanOff), out));

        const uint8_t shortCmd[4] = {0x0c, 0x20, 0x02, 0x01};
        assert(!clearLegacyScanDupFilter(shortCmd, sizeof(shortCmd), out));

        const uint8_t wrongOp[5] = {0x0b, 0x20, 0x02, 0x01, 0x01};
        assert(!clearLegacyScanDupFilter(wrongOp, sizeof(wrongOp), out));
    }

    puts("BTLEAdvLegacy42: BT 5.0 Ext Adv -> BT 4.2 Legacy Adv, AirDrop priority, AD truncation, 0x1009 marker, caps, nodup scan: passed");
    return 0;
}
