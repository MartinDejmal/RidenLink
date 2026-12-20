# Stolní sestava

19. 12. 2026 · Ai-Thinker ESP-12F na samostatné desce RIDEN. Fotografie a měření se vztahují k tomuto kusu. Stav připojení ověřit před každým dalším zásahem.

| FT231X AH/Bastlíř | Deska mimo zdroj |
| --- | --- |
| 5V OUT | Vstup 5V nosné desky |
| GND | GND |
| TX | RXD |
| RX | TXD |
| 3V3, DTR, RTS | Nezapojeno |

Konektor 3V3 nemá potvrzené přímé spojení s VCC ESP. Pět voltů patří pouze na vstup nosné desky. VCC ESP i EN měly 3,28 V. EN bez externího vodiče. GPIO0 byl ručně přidržen na GND při připojení USB a následně uvolněn. Po uvolnění samotném nelze usuzovat na aktuální režim.

Čtení pomocí esptool 3.0 při 115200 Bd bez automatického resetu potvrdilo ESP8266EX, krystal 26 MHz a flash 4 MB (ID 20 4016). Po tomto odečtu proběhlo nahrání stolního firmwaru a čtyři OTA aktualizace. Původní obraz se podle dohody nezálohoval. Návrat je možný k ověřeným verzím RidenLinku.

## Obnova

Ověřit správný převodník a port. Pro návrat do sériového bootloaderu na stole zopakovat ruční start s GPIO0 na GND. Pro normální spuštění při dalším startu ponechat GPIO0 volný. Po prvním ověření RidenLinku uchovat sestavitelné verze v Gitu. Při neúspěšné vestavbě odpojit zdroj od sítě, vyjmout modul a obnovit původní stav podle fotografie. Nepřipojovat současně napájení z USB převodníku a ze zdroje.

## Reference

- [UniSoft – komunitní příručka](https://github.com/wildekek/rdtech-firmware-unisoft/blob/main/RD60xx%20Custom%20Firmware%20Reference.pdf)
- [Espressif – režimy startu](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html)
- [Převodník U2S](https://github.com/ah01/u2s)
- [Varianty desek RIDEN](https://github.com/morgendagen/riden-dongle)
