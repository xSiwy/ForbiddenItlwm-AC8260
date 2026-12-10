/*
* Copyright (C) 2020  钟先耀
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation; either version 2 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/

#include "ItlIwm.hpp"

static_assert(ItlIwmAC8260::kFlagRfkill == IWM_FLAG_RFKILL, "kFlagRfkill mismatch");
static_assert(ItlIwmAC8260::kFlagScanning == IWM_FLAG_SCANNING, "kFlagScanning mismatch");
static_assert(ItlIwmAC8260::kFlagMacActive == IWM_FLAG_MAC_ACTIVE, "kFlagMacActive mismatch");
static_assert(ItlIwmAC8260::kFlagBindingActive == IWM_FLAG_BINDING_ACTIVE, "kFlagBindingActive mismatch");
static_assert(ItlIwmAC8260::kFlagStaActive == IWM_FLAG_STA_ACTIVE, "kFlagStaActive mismatch");
static_assert(ItlIwmAC8260::kFlagTeActive == IWM_FLAG_TE_ACTIVE, "kFlagTeActive mismatch");
static_assert(ItlIwmAC8260::kFlagHwErr == IWM_FLAG_HW_ERR, "kFlagHwErr mismatch");
static_assert(ItlIwmAC8260::kFlagShutdown == IWM_FLAG_SHUTDOWN, "kFlagShutdown mismatch");
static_assert(ItlIwmAC8260::kFlagBgscan == IWM_FLAG_BGSCAN, "kFlagBgscan mismatch");
static_assert(ItlIwmAC8260::kStateInit == IEEE80211_S_INIT, "kStateInit mismatch");
static_assert(ItlIwmAC8260::kStateScan == IEEE80211_S_SCAN, "kStateScan mismatch");
static_assert(ItlIwmAC8260::kStateAuth == IEEE80211_S_AUTH, "kStateAuth mismatch");
static_assert(ItlIwmAC8260::kStateAssoc == IEEE80211_S_ASSOC, "kStateAssoc mismatch");
static_assert(ItlIwmAC8260::kStateRun == IEEE80211_S_RUN, "kStateRun mismatch");

#define super ItlHalService
OSDefineMetaClassAndStructors(ItlIwm, ItlHalService)

void ItlIwm::
detach(IOPCIDevice *device)
{
#ifdef AIRPORT_VTD
    getMainCommandGate()->runAction(
        [](OSObject *, void *arg0, void *arg1, void *, void *) -> IOReturn {
            auto that = static_cast<ItlIwm *>(arg0);
            auto pci = static_cast<IOPCIDevice *>(arg1);
            that->dmaDetaching = true;
            that->dmaEpoch++;
            that->com.sc_ic.ic_ac.ac_if.if_flags &= ~(IFF_UP | IFF_RUNNING);
            that->com.sc_ic.ic_state = IEEE80211_S_INIT;
            timeout_del(&that->com.sc_ic.ic_bgscan_timeout);
            that->com.sc_flags |= IWM_FLAG_SHUTDOWN;
            that->com.sc_generation++;
            pci->setBusMasterEnable(false);
            auto intr = that->com.ih;
            if (intr && intr->intr)
                intr->intr->disable();
            for (unsigned int i = 0; i < nitems(that->com.txq); i++)
                that->iwm_reset_tx_ring(&that->com, &that->com.txq[i]);
            return kIOReturnSuccess;
        }, this, device);
#endif
    struct _ifnet *ifp = &com.sc_ic.ic_ac.ac_if;
    struct iwm_softc *sc = &com;
#ifdef AIRPORT_VTD
    releaseAll();
    taskq_destroy(systq);
    taskq_destroy(com.sc_nswq);
#endif
    
    for (int txq_i = 0; txq_i < nitems(sc->txq); txq_i++)
        iwm_free_tx_ring(sc, &sc->txq[txq_i]);
    iwm_rs_free(sc);
    iwm_free_rx_ring(sc, &sc->rxq);
    iwm_dma_contig_free(&sc->ict_dma);
    iwm_dma_contig_free(&sc->kw_dma);
    iwm_dma_contig_free(&sc->sched_dma);
    iwm_dma_contig_free(&sc->fw_dma);
#ifdef AIRPORT_VTD
    iwm_free_fw_paging(sc);
#endif
    ieee80211_ifdetach(ifp);
#ifndef AIRPORT_VTD
    taskq_destroy(systq);
    taskq_destroy(com.sc_nswq);
#endif
    releaseAll();
}

bool ItlIwm::
attach(IOPCIDevice *device)
{
    pci.pa_tag = device;
    pci.workloop = getMainWorkLoop();
#ifdef AIRPORT_VTD
    if (!prepareDma(device, 36))
        return false;
    pci.pa_dmat = dmaArena;
#endif
    if (!iwm_attach(&com, &pci)) {
        detach(device);
        releaseAll();
        return false;
    }
    return true;
}

void ItlIwm::
free()
{
    XYLog("%s\n", __FUNCTION__);
    super::free();
}

void ItlIwm::
releaseAll()
{
    XYLog("%s\n", __FUNCTION__);
    pci_intr_handle *intrHandler = com.ih;
    if (com.sc_calib_to) {
        timeout_del(&com.sc_calib_to);
        timeout_free(&com.sc_calib_to);
    }
    if (com.sc_led_blink_to) {
        timeout_del(&com.sc_led_blink_to);
        timeout_free(&com.sc_led_blink_to);
    }
    if (com.sc_awdl_to) {
        timeout_del(&com.sc_awdl_to);
        timeout_free(&com.sc_awdl_to);
    }
    if (intrHandler) {
        if (intrHandler->intr && intrHandler->workloop) {
//            intrHandler->intr->disable();
            intrHandler->workloop->removeEventSource(intrHandler->intr);
            intrHandler->intr->release();
        }
        intrHandler->intr = NULL;
        intrHandler->workloop = NULL;
        intrHandler->arg = NULL;
        intrHandler->dev = NULL;
        intrHandler->func = NULL;
        intrHandler->release();
        com.ih = NULL;
    }
    pci.pa_tag = NULL;
    pci.workloop = NULL;
}

IOReturn ItlIwm::
enable(IONetworkInterface *netif)
{
    XYLog("%s\n", __PRETTY_FUNCTION__);
    struct _ifnet *ifp = &com.sc_ic.ic_ac.ac_if;
    if (ifp->if_flags & IFF_UP) {
        XYLog("%s already in activating state\n", __FUNCTION__);
        return kIOReturnSuccess;
    }
    ifp->if_flags |= IFF_UP;
    iwm_activate(&com, DVACT_RESUME);
    iwm_activate(&com, DVACT_WAKEUP);
    return kIOReturnSuccess;
}

IOReturn ItlIwm::
disable(IONetworkInterface *netif)
{
    struct _ifnet *ifp = &com.sc_ic.ic_ac.ac_if;
    if (!(ifp->if_flags & IFF_UP)) {
        XYLog("%s already in diactivating state\n", __FUNCTION__);
        return kIOReturnSuccess;
    }
    ifp->if_flags &= ~IFF_UP;
    iwm_activate(&com, DVACT_QUIESCE);
    return kIOReturnSuccess;
}

struct ieee80211com *ItlIwm::
get80211Controller()
{
    return &com.sc_ic;
}

ItlDriverInfo *ItlIwm::
getDriverInfo()
{
    return this;
}

ItlDriverController *ItlIwm::
getDriverController()
{
    return this;
}

void ItlIwm::
clearScanningFlags()
{
    com.sc_flags &= ~(IWM_FLAG_SCANNING | IWM_FLAG_BGSCAN);
}

IOReturn ItlIwm::
setMulticastList(IOEthernetAddress *addr, int count)
{
    struct ieee80211com *ic = &com.sc_ic;
    struct iwm_mcast_filter_cmd *cmd;
    int len;
    uint8_t addr_count;
    int err;
    
    if (ic->ic_state != IEEE80211_S_RUN || ic->ic_bss == NULL)
        return kIOReturnError;
    addr_count = count;
    if (count > IWM_MAX_MCAST_FILTERING_ADDRESSES)
        addr_count = 0;
    if (addr == NULL)
        addr_count = 0;
    len = roundup(sizeof(struct iwm_mcast_filter_cmd) + addr_count * ETHER_ADDR_LEN, 4);
    XYLog("%s multicast count=%d bssid=%s\n", __FUNCTION__, count, ether_sprintf(ic->ic_bss->ni_bssid));
    cmd = (struct iwm_mcast_filter_cmd *)malloc(len, 0, 0);
    if (!cmd)
        return kIOReturnError;
    cmd->pass_all = addr_count == 0;
    cmd->count = addr_count;
    cmd->port_id = 0;
    IEEE80211_ADDR_COPY(cmd->bssid, ic->ic_bss->ni_bssid);
    if (addr_count > 0)
        memcpy(cmd->addr_list,
               addr->bytes, ETHER_ADDR_LEN * cmd->count);
    err = iwm_send_cmd_pdu(&com, IWM_MCAST_FILTER_CMD, IWM_CMD_ASYNC, len,
                     cmd);
    ::free(cmd);
    return err ? kIOReturnError : kIOReturnSuccess;
}

const char *ItlIwm::
getFirmwareVersion()
{
    return com.sc_fwver;
}

const char *ItlIwm::
getFirmwareName()
{
    return com.sc_fwname;
}

UInt32 ItlIwm::
supportedFeatures()
{
    return kIONetworkFeatureMultiPages;
}

const char *ItlIwm::
getFirmwareCountryCode()
{
    return com.sc_fw_mcc;
}

uint32_t ItlIwm::
getTxQueueSize()
{
    return IWM_TX_RING_COUNT;
}

int16_t ItlIwm::
getBSSNoise()
{
    return com.sc_noise;
}

bool ItlIwm::
is5GBandSupport()
{
    return com.sc_nvm.sku_cap_band_52GHz_enable;
}

int ItlIwm::
getTxNSS()
{
    return iwm_mimo_enabled(&com) &&
    (com.sc_ic.ic_bss != NULL && com.sc_ic.ic_bss->ni_rx_nss > 1) ?
    2 : 1;
}

#ifdef AIRPORT_WCL
static uint32_t iwmMacInPlaceApplied;

IOReturn ItlIwm::
applyMacAddress()
{
    IOWorkLoop *loop = getMainWorkLoop();
    IOCommandGate *gate = getMainCommandGate();
    if (!loop || !gate)
        return kIOReturnUnsupported;
    if (!loop->inGate())
        return gate->runAction(
            [](OSObject *, void *arg0, void *, void *, void *) -> IOReturn {
                return static_cast<ItlIwm *>(arg0)->applyMacAddress();
            }, this);

    struct iwm_softc *sc = &com;
    struct ieee80211com *ic = &sc->sc_ic;
    struct _ifnet *ifp = IC2IFP(ic);
    int offFlag = 0;
    const bool macInPlaceOff = PE_parse_boot_argn("-iwmmacinplaceoff", &offFlag, sizeof(offFlag));
    const ItlIwmAC8260::MacApplyInput check = {
        (ifp->if_flags & IFF_RUNNING) != 0,
        static_cast<int>(ic->ic_state),
        static_cast<uint32_t>(sc->sc_flags),
        macInPlaceOff,
        isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_UMAC_SCAN) != 0,
    };
    if (!ItlIwmAC8260::canApplyMacInPlace(check))
        return kIOReturnUnsupported;

    uint8_t previous[ETHER_ADDR_LEN];
    IEEE80211_ADDR_COPY(previous, ic->ic_myaddr);
    IEEE80211_ADDR_COPY(ic->ic_myaddr, ((struct arpcom *)ifp)->ac_enaddr);

    // iwm_config_umac_scan sleeps with the gate released; only roll back if firmware wasn't restarted.
    const int generation = sc->sc_generation;
    if (iwm_config_umac_scan(sc) != 0 && generation == sc->sc_generation) {
        IEEE80211_ADDR_COPY(ic->ic_myaddr, previous);
        return kIOReturnUnsupported;
    }
    ++iwmMacInPlaceApplied;
    IORegistryEntry::getRegistryRoot()->setProperty("ItlIwmMacInPlaceApplied", iwmMacInPlaceApplied, 32);
    return kIOReturnSuccess;
}
#endif

static uint32_t iwmLeaveSent, iwmLeaveProtected, iwmLeaveDrained, iwmLeaveTimedOut;
static int iwmLeaveWait;
static bool iwmLeaving;

void ItlIwm::
leaveNetwork()
{
    iwm_leave_bss(&com);
}

void ItlIwm::
iwm_leave_bss(struct iwm_softc *sc)
{
    IOWorkLoop *loop = getMainWorkLoop();
    IOCommandGate *gate = getMainCommandGate();
    if (!loop || !gate)
        return;
    // commandSleep() panics (IOCommandGate.cpp:330) if entered off-gate (e.g. from iwm_init_task).
    if (!loop->inGate()) {
        gate->runAction(
            [](OSObject *, void *arg0, void *arg1, void *, void *) -> IOReturn {
                static_cast<ItlIwm *>(arg0)->iwm_leave_bss(static_cast<struct iwm_softc *>(arg1));
                return kIOReturnSuccess;
            }, this, sc);
        return;
    }

    struct ieee80211com *ic = &sc->sc_ic;
    struct ieee80211_node *ni = ic->ic_bss;
    struct _ifnet *ifp = IC2IFP(ic);
    const int qid = ItlIwmAC8260::mgmtTxQueueIndex(
        isset(sc->sc_enabled_capa, IWM_UCODE_TLV_CAPA_DQA_SUPPORT) != 0,
        IWM_DQA_MIN_MGMT_QUEUE,
        EDCA_AC_BE);
    if (qid < 0 || qid >= static_cast<int>(nitems(sc->txq)))
        return;

    const uint32_t effFlags = static_cast<uint32_t>(sc->sc_flags) |
        (sc->sc_fw_err ? ItlIwmAC8260::kFlagHwErr : 0U);
    const ItlIwmAC8260::LeaveBssInput check = {
        iwmLeaving,
        ic->ic_opmode == IEEE80211_M_STA,
        ic->ic_state == IEEE80211_S_RUN,
        ni != NULL,
        ni != NULL && ni->ni_port_valid != 0,
        (ifp->if_flags & IFF_RUNNING) != 0,
        (sc->sc_flags & IWM_FLAG_STA_ACTIVE) != 0,
        effFlags,
        ni != NULL && (ni->ni_flags & IEEE80211_NODE_MFP) != 0,
        ni != NULL && (ni->ni_flags & IEEE80211_NODE_TXRXPROT) == IEEE80211_NODE_TXRXPROT,
        ni != NULL && ni->ni_pairwise_key.k_cipher == IEEE80211_CIPHER_CCMP,
    };
    if (!ItlIwmAC8260::shouldSendLeaveDeauth(check))
        return;

    const uint32_t saved = ni->ni_flags;
    const bool protect = ItlIwmAC8260::shouldProtectLeaveDeauth(check);
    if (protect)
        ni->ni_flags |= IEEE80211_NODE_TXMGMTPROT;
    IEEE80211_SEND_MGMT(ic, ni, IEEE80211_FC0_SUBTYPE_DEAUTH, IEEE80211_REASON_AUTH_LEAVE);
    ni->ni_flags = (ni->ni_flags & ~IEEE80211_NODE_TXMGMTPROT) | (saved & IEEE80211_NODE_TXMGMTPROT);
    ++iwmLeaveSent;
    if (protect)
        ++iwmLeaveProtected;

    const int generation = sc->sc_generation;
    uint64_t limit = 0;
    clock_interval_to_deadline(100, kMillisecondScale, &limit);
    bool drained = sc->txq[qid].queued == 0;
    iwmLeaving = true;
    while (!drained && generation == sc->sc_generation) {
        AbsoluteTime step;
        clock_interval_to_deadline(5, kMillisecondScale, reinterpret_cast<uint64_t *>(&step));
        if (*reinterpret_cast<const uint64_t *>(&step) > limit)
            break;
        (void)getMainCommandGate()->commandSleep(&iwmLeaveWait, step, THREAD_UNINT);
        drained = sc->txq[qid].queued == 0;
    }
    iwmLeaving = false;
    ++(drained ? iwmLeaveDrained : iwmLeaveTimedOut);

    char text[96];
    snprintf(text, sizeof(text), "deauth sent %u (protected %u); sent in time %u, timed out %u",
             iwmLeaveSent, iwmLeaveProtected, iwmLeaveDrained, iwmLeaveTimedOut);
    IORegistryEntry::getRegistryRoot()->setProperty("ItlwmLeaveNetwork", text);
}
