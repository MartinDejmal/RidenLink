# RidenLink 0.9.0

Stabilní vydání pro RD6006 s UniSoftem 1.42.1p, mapou 8 a ESP8266 se 4 MB flash. Firmware, desktop a čtecí MCP mají shodnou verzi.

- Upravujte M1–M9 po jedné předvolbě, porovnejte zálohu JSON a nastavte aktivní prahy OVP, OCP a OPP při vypnutém výstupu.
- Sledujte U/I/P až pětkrát za sekundu při 115200 Bd. Diagnostika rozlišuje rychlá měření, nastavení a pomalé odečty.
- Připojte měřicí software přes [SCPI nebo Modbus TCP](https://github.com/MartinDejmal/RidenLink/blob/v0.9.0/docs/PROTOCOLS.md). Obě služby jsou pouze pro čtení, bez ověření klienta a při první instalaci vypnuté. Používejte je v důvěryhodné místní síti.

## Instalace

Pro aktualizaci při OFF vyberte v administraci podepsaný soubor `ridenlink-0.9.0-esp8266-ota.bin`. Předem zkontrolujte SHA-256 a shodu cílového profilu a podpisového klíče. Obraz factory je určen pro první sériovou instalaci s individuální konfigurací. Balíčky pro Windows a Linux jsou pro x64.

[Příručka v češtině](https://github.com/MartinDejmal/RidenLink/releases/download/v0.9.0/RidenLink-0.9.0-cs.pdf) · [SHA-256](https://github.com/MartinDejmal/RidenLink/releases/download/v0.9.0/SHA256SUMS.txt)

## Omezení

Zápisy nastavení panelu a RTC zůstávají zablokované po výpadku komunikace při změně jasu. Zbývá fyzická zkouška první instalace a konfiguračního AP na prázdném ESP a ověření skutečného vybavení ochran. Linux byl vyzkoušen ve WSLg. Pro macOS jsou k dispozici zdroje.

## Finální přejímka 22. 12. 2026

Po [dvouhodinové zkoušce RC3](https://github.com/MartinDejmal/RidenLink/blob/v0.9.0/docs/QA-090.md) proběhla samostatná kontrola vydané binárky. Po dvojí kontrole OFF a ověření obou podpisů přijal modul aktualizaci z RC3 (556 868 B, HTTP 200). Nový start potvrdil OFF a verzi 0.9.0, verzi potvrdil i dotaz `*IDN?`.

Při nastavení 5 V / 0,5 A a odporu 47 Ω ukázal zdroj 4,99 V, 105–106 mA a 0,52 W. Za společných 180 s přibylo 898 rychlých odečtů, 359 čtení nastavení, 179 pomalých odečtů a 556 HTTP požadavků. Bez chyb UART, restartu HTTP, obnovy Wi-Fi a mezer v integraci.

| Klient | Výsledek |
| --- | --- |
| Web | 121 platných odečtů, žádné chyby ani zastaralé vzorky |
| Desktop | 112 řádků CSV bez mezer |
| MCP | 90 volání všech osmi nástrojů bez opakování |
| SCPI a Modbus TCP | Každý 90 dotazů bez chyby |

Po testu ověřeny OFF, nulové U/I/P, paměti, ochrany, panel, API klíče a návrat služeb do původního stavu.

Prošly testy Pythonu (29), webu (37), desktopu včetně online testu (59), MCP (34), hostové testy C++ a simulace výpadku Wi-Fi. Oba rozbalené archivy prošly spuštěním dema, načtením deseti pamětí a uložením profilu na Windows a v Ubuntu ve WSLg.
