# ForbiddenItlwm-AC8260 — Release Archive (macOS 26 Tahoe)

Kho lưu trữ toàn bộ các phiên bản kext (`ForbiddenItlwm.kext` + `BTLEAdvFixup.kext`) cho **Dell Latitude 5410 — Intel Dual Band Wireless-AC 8260 (`8086:24F3` / `iwm-8000C-36.ucode`) + Intel Bluetooth 4.2 (`8087:0A2B`)** chạy **macOS 26.7.3 (Tahoe, `25G342`)**, kèm bản gốc upstream để đối chiếu / khôi phục nhanh.

> Mỗi file `.zip` giải nén **1 lần** là có ngay `ForbiddenItlwm.kext`, `BTLEAdvFixup.kext` và `SHA256SUMS.txt` (không chứa `config.plist` hay SMBIOS cá nhân).

## Danh sách các phiên bản

| Phiên bản | File | Commit / Tag | Dung lượng | Trạng thái & Thay đổi chính |
| --- | --- | --- | ---: | --- |
| **Gốc (Original)** | [`v0.0-original-stock-tahoe.zip`](v0.0-original-stock-tahoe.zip) | Upstream stock (`0.6.0` + `0.9.11`) | 14.52 MB | Bản gốc ổn định trước khi mod AC 8260 (Wi-Fi 2.4/5 GHz + BT hoạt động bình thường, chưa có AirDrop/AWDL trên `iwm`). |
| **v1.0** | [`v1.0-airdrop-working-3cec9ef.zip`](v1.0-airdrop-working-3cec9ef.zip) | `3cec9ef` (`v1.0-airdrop-working-3cec9ef`) | 14.66 MB | Bản đầu tiên chạy được AirDrop thật trên AC 8260 + BT 4.2 (6 Mbps; lưu mốc lịch sử, có lỗi panic sau truyền). |
| **v1.1** | [`v1.1-airdrop-nopanic-cd570eb.zip`](v1.1-airdrop-nopanic-cd570eb.zip) | `cd570eb` (`v1.1-airdrop-nopanic-cd570eb`) | 14.66 MB | Sửa triệt để panic `commandSleep` trên `hal_iwm`; iPad → Mac ổn định không đơ (6 Mbps). |
| **v1.2 (Verified)** | [`v1.2-airdrop-full-44cb6e7.zip`](v1.2-airdrop-full-44cb6e7.zip) | `44cb6e7` (`v1.2-airdrop-full-44cb6e7`) | 14.66 MB | **Đã xác thực chạy đủ 2 chiều iPad ↔ Mac trên SSD:** lặp mDNS 64 TU, UMI/MI-first, ưu tiên BLE `0x05`, tăng tốc thích nghi HT20 2x2 MIMO lên **130 Mbps** (>600 MB @ 98.78% ACK). |
| **v1.3** | [`v1.3-airdrop-selfheal-6cf6cf9.zip`](v1.3-airdrop-selfheal-6cf6cf9.zip) | `6cf6cf9` (`v1.3-airdrop-selfheal-6cf6cf9`) | 14.66 MB | Sửa lỗi `err=5` tự tắt vĩnh viễn AWDL sau khi truyền file nặng: backoff lũy thừa, chờ gỡ TE, tự phục hồi có cooldown và tự bật lại khi tắt/bật Wi-Fi. |
| **v1.4 (Turbo)** | [`v1.4-airdrop-turbo-3cf434e.zip`](v1.4-airdrop-turbo-3cf434e.zip) | `3cf434e` (`v1.4-airdrop-turbo-3cf434e`) | 14.66 MB | Bật **RX Block Ack (A-MPDU receive)** cho chiều iPad → Mac, **VHT80 2x2 MIMO TX tới 780 Mbps PHY**, cửa sổ TE 96 TU + re-arm 10 ms + vòng TX 64 gói. |

## Boot-args & Cấu hình OpenCore khuyến nghị (`v1.2`–`v1.4`)

- **Thứ tự `Kernel → Add`:** `Lilu.kext` → `IntelBluetoothFirmware.kext` → `BlueToolFixup.kext` → `BTLEAdvFixup.kext` (tắt `IntelBTPatcher.kext`) → `ForbiddenItlwm.kext`.
- **`Kernel → Quirks → PowerTimeoutKernelPanic`:** `false` (tránh `pf` chặn `enable_netagent` / QUIC AirDrop trên Tahoe).
- **`boot-args` dùng hằng ngày (logo Táo sạch):**
  ```text
  debug=0x100 keepsyms=1 -igfxblt -vi2c-force-polling -btleadv -btlelegacy42 -iwmawdltest
  ```
- **Các cờ tắt nhanh khi cần test (chỉ thêm vào `boot-args`):**
  - `-iwmawdlnoba`: tắt RX Block Ack (`v1.4`)
  - `-iwmawdlnovht`: giới hạn tốc độ phát về tối đa 130 Mbps HT20 (`v1.4`)
  - `-iwmawdlnoht`: giới hạn tốc độ phát về tối đa 54 Mbps OFDM (`v1.2`+)
  - `-iwmawdloff`: tắt hoàn toàn AWDL, chỉ chạy Wi-Fi thường

## SHA-256 Checksums

```text
6C76DEE865E707B6A1382CF99D4F5A61C725A95315891E2AEB50551FF9A63B90  v0.0-original-stock-tahoe.zip
6A4B319045C887172BE97EEA10843D6DEBC5C42A4678CDE00D33C5EB61CCEA1F  v1.0-airdrop-working-3cec9ef.zip
8873CFF7865BAC3CFC9E1A3988B78B76644A7914788AA8DF4B3AB9AC4BE885E3  v1.1-airdrop-nopanic-cd570eb.zip
A64805AD07121DF9D8C67C17A1D7C2B9F370FAFB3ABA7FC16409AE7D9DD28E8E  v1.2-airdrop-full-44cb6e7.zip
8C1D4EBCD88F472A7F8323AA092501063858F2AD155D91933E3D3C42E5BE95A1  v1.3-airdrop-selfheal-6cf6cf9.zip
88B788793C26D9C505DAEFD57735CB61133D805B1FFD233C9A10544D78D0BDA9  v1.4-airdrop-turbo-3cf434e.zip
```
