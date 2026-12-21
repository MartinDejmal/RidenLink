# RidenLink 0.8.2 · poznámky k vydání

## Co je nového od 0.8.0

- Desktop vyhledá přístroje v místní síti přes mDNS. Při blokovaném multicastu stále můžete zadat IPv4 ručně.
- Čas ESP lze nastavit z počítače nebo přes volitelný NTP server. Podporována jsou pásma UTC a Praha. Správce může při OFF přečíst hodiny podporovaného RD6006. Zápis do hodin panelu není dostupný.
- Při změně Wi-Fi dostává klient čas na převzetí potvrzení. Po ztrátě odpovědi web vyčká na ověření výsledku.
- Po restartu ESP začne komunikace se zdrojem až po úvodním ustálení smyčky. První platný odečet může přijít o něco později.
- Desktop obsahuje průvodce první instalací pro samostatný ESP8266EX se 4 MB prázdné flash. Instalátor a konfigurační AP zatím čekají na ověření na prázdném modulu.

## Ověření na RD6006

Aktualizace z rc3 a tři následné restarty ESP prošly bez chyb UART. Při tříminutovém souběhu pod zátěží web zaznamenal 120 odpovědí bez chyb, desktop 109 vzorků bez mezer a MCP dokončilo všech 90 volání bez opakování. Nastavení přístroje, paměti M0–M9 i seznam API klíčů zůstaly zachované.

## Výběr souboru

- Pro stávající kompatibilní instalaci použijte soubor končící na `-ota.bin`. Pro první instalaci potřebujete `-factory.bin` a jedinečný instalační záznam modulu.
- Desktop x64 stáhněte pro Windows jako ZIP nebo pro Linux jako tar.gz. Rozbalte celý archiv. Aplikace se poprvé otevře v režimu demo.
- Příručka je v souboru `RidenLink-0.8.2-cs.pdf`. Kontrolní součty sedmi příloh jsou v `SHA256SUMS.txt`. Manifest a veřejný klíč slouží k ověření firmwaru. Desktop používá vlastní vestavěný důvěryhodný klíč.
- Čtecí server MCP najdete ve [zdrojových souborech vydání](../mcp/README.md).

## Aktualizace a návrat

Ověřená sestava používá RD6006 s UniSoft 1.42.1p, protokol 8 a UART 115200/001. Před aktualizací zastavte záznam, ověřte OFF a nulové hodnoty. Uložte si údaje k přístupu a poslední funkční kompatibilní obraz. V nastavení webu zvolte podepsaný soubor `ridenlink-0.8.2-esp8266-ota.bin`. Zkontrolujte po restartu verzi, stav UART, výstup a přihlášení. Pokud se odpověď ztratí, nejdříve přístroj znovu vyhledejte a ověřte jeho stav.

Pro návrat použijte při OFF předchozí obraz OTA se stejnou cílovou konfigurací a odpovídajícím podpisovým klíčem. Sériovou obnovu provádějte mimo zdroj s vlastní zálohou konfigurace. Tovární obraz nepatří do webového formuláře OTA. Web a API používejte jen v důvěryhodné lokální síti.

[Uživatelská příručka](RidenLink-0.8.2-cs.pdf) · [První instalace](DESKTOP-INSTALLER.md) · [Obnova a přechod ze starších verzí](INSTALL-080.md) · [Výsledky zkoušek](ETAPY.md#v082)
