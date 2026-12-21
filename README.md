# RidenLink

Web a REST API pro laboratorní zdroj RIDEN RD6006 běží přímo na ESP-12F. Přístroj komunikuje přes UART a Modbus. Pro provoz stačí lokální Wi-Fi a prohlížeč. Volitelné jsou aplikace pro počítač a samostatná čtecí brána MCP.

**[Stabilní vydání 0.7.0](https://github.com/MartinDejmal/RidenLink/releases/tag/v0.7.0)** obsahuje [uživatelskou příručku v PDF](docs/RidenLink-0.7.0-cs.pdf), zdroje a desktopové balíčky pro Windows a Linux x64. Ověřeno na RD6006 s UniSoftem 1.42.1p, mapou 8 a ESP8266 se 4 MB flash. Jiné varianty hardwaru mohou mít odlišné zapojení. [Výsledky zkoušek a otevřené body](docs/ROADMAP.md).

## Začínáme

1. **Bez přístroje** spusťte v adresáři [desktop](desktop/README.md) příkazy `npm ci` a `npm start`. První spuštění otevře místní demo. Pro vývoj je k dispozici také [HTTP simulátor](simulator/README.md).
2. **Nový modul** nejprve ověřte mimo zdroj podle [zapojení](docs/HARDWARE.md). Pokračujte [sestavením, prvním nahráním a nastavením Wi-Fi](docs/BUILD.md). Konfigurační AP zatím není k dispozici.
3. **Osazený modul** otevřete na `http://<IP-ESP>/`. Adresu zjistíte v DHCP podle jména `ridenlink`. Měření, grafy, historie a export CSV fungují bez přihlášení. Web a API používejte jen v důvěryhodné oddělené LAN. HTTP přenáší údaje bez šifrování.
4. **Správce** se přihlásí prvním heslem z `local/admin-password.txt` z původní instalace ESP. Při HTTP 401 ověřte, že používáte tento soubor. Údaje z `access.json` pro přihlášení do webu od rc2 neplatí. Ve správě lze heslo změnit a vytvořit či odvolat klíč pro čtení nebo čtení a zápis. Desktop potřebuje IP a volitelný klíč. [Pravidla přístupu](docs/ACCESS.md).

## Vývojová větev 0.8.0

[Plán a přejímka](docs/PLAN-080.md) · [Instalace a obnova](docs/INSTALL-080.md) · [Příručka pro RC2](docs/RidenLink-0.8.0-rc2-cs.pdf)

Webové nastavení přidává správu Wi-Fi, restart a aktualizaci firmwaru. Ověřená cesta ze starší soukromé instalace vyžaduje původní klíč a jednorázovou migraci.

## Ovládání

Před zapnutím zkontrolujte zátěž, napájení a ochrany na přístroji. V režimu OFF potvrďte napětí a proud, zkontrolujte zpětný odečet a samostatně potvrďte ON. ESP nezná výkonové meze konkrétní vestavby ani zátěže. Ochrany se přes API nemění. Ztráta spojení sama výstup nevypíná. Při nejasném výsledku ověřte stav na panelu před dalším příkazem.

- [REST API a datové jednotky](docs/API.md) · [Modbus](firmware/lib/RidenModbus/README.md) · [Zápis a ověření](docs/TRANSPORT.md)
- [Podepsaná OTA a obnova](docs/OTA.md) · [Čtecí MCP](mcp/README.md) · [Testy přístupu a souběhu](tests/rc2/README.md)
- [Vývojové etapy](docs/PLAN.md) · [Profily a paměti ve verzi 0.7.0](docs/PLAN-070.md) · [Formát JSON](profiles/README.md)

## Soubory a licence

Verzují se zdroje, testy a sestavovací předpisy. Adresář `local/`, generované hlavičky, výpisy flash a sestavený firmware mohou obsahovat přístupové údaje. Uchovávejte je mimo repozitář a veřejné přílohy.

Vlastní kód projektu je dostupný pod [licencí MIT](LICENSE). Externí součásti mají vlastní licenční podmínky.
