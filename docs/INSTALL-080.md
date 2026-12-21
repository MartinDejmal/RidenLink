# Instalace a aktualizace 0.8.0

[Příručka](RidenLink-0.8.0-cs.pdf) a [stav přejímky](PLAN-080.md). Na skutečném RD6006 proběhl přechod ze stávající instalace. První spuštění prázdného ESP a přechod mezi sítěmi zatím prošly pouze simulací. [Ověření AP na samostatném modulu zůstává otevřené](https://github.com/MartinDejmal/RidenLink/issues/1).

## Aktualizace kompatibilní instalace s webovou OTA

Stáhněte [vydání 0.8.0](https://github.com/MartinDejmal/RidenLink/releases/tag/v0.8.0). Porovnejte SHA-256 souboru `ridenlink-0.8.0-esp8266-ota.bin` se záznamem v `SHA256SUMS.txt`. Použijte původní název souboru. Vypněte výstup, ověřte nulové hodnoty a ukončete záznam. Přihlaste se do webu ESP jako správce. Pod ozubeným kolem vyberte obraz OTA, stiskněte **Nahrát a restartovat** a potvrďte verzi. Po ověření restartu obnovte stránku, znovu se přihlaste a ověřte čerstvá data UART.

## Přechod z 0.7.0 s vlastním klíčem

U verze 0.7.0 se používá individuální podpisový klíč. Přechod vyžaduje původní prostředí se zálohou `local/`, zejména podpisovým klíčem, servisním heslem a původním heslem správce. Předem ověřte, že máte k dispozici funkční obraz pro návrat. Pokud původní klíč nemáte, nepokračujte přes OTA.

1. Ukončete záznamy, vypněte výstup na panelu a zkontrolujte nulové hodnoty. Při aktualizaci nepřepínejte výstup. Využijte [servisní postup](OTA.md).
2. Sestavte soukromou přechodovou verzi ze zdrojů vydání 0.8.0 příkazem `python tools/build.py 0.8.0-bridge --baud 115200 --address 1 --control full --migrate-070`. Nahrajte ji přes `python tools/deploy.py 0.8.0-bridge --ip <IPv4> --output-off`. Tento obraz obsahuje tajné údaje. Nesdílejte ho.
3. Po restartu ověřte původní přihlášení, stav výstupu, účty a přístup do sítě. V `GET /api/v1/system` musí být `installation_saved` a `ota_ready` true. Po přihlášení zkontrolujte v nastavení sítě stav configured. Při chybě úložiště zůstaňte u servisní cesty.
4. Sestavte `python tools/build.py 0.8.0 --baud 115200 --address 1 --control full --distributable` se stejným klíčem. Použijte soubor `local/0.8.0/ota.bin` přejmenovaný na `ridenlink-0.8.0-esp8266-ota.bin`. Pro vydavatele je níže uveden balicí nástroj.
5. Přihlaste se na webu jako správce, otevřete ozubené kolo a vyberte soubor. Po volbě **Nahrát a restartovat** potvrďte verzi. Ověřte restart, připojení UART a stav panelu. Obnovte webovou stránku, aby se načetl nový web. Přihlaste se znovu.

Každý další obraz musí odpovídat důvěryhodnému podpisovému klíči instalace a shodné konfiguraci. Přechodový obraz zachovává původní klíč. Instalace s vlastním klíčem automaticky nepřijme cizí vydání.

## Nový, prázdný ESP8266 s 4 MB flash

Postup je určen pro samostatný modul s rozložením 4M/1M. U již používaného modulu nepřepisujte instalační záznam. Řiďte se [ověřeným zapojením a postupem sériové obnovy](HARDWARE.md). Před první instalací ověřte velikost flash, zálohujte původní obsah a zkontrolujte součty stažených souborů.

- Na vlastním počítači spusťte `python tools/device_config.py local/new-device`. Vytvoří nový soukromý adresář s `device.bin` a třemi individuálními hesly. Uchovejte ho mimo distribuci.
- Na izolovaném modulu nahrajte sériovým nástrojem ESP8266 obraz končící na `-factory.bin` na adresu `0x000000` a samostatný `device.bin` na `0x3C0000`. Zápis samotného univerzálního firmwaru na čistou flash nestačí.
- Po restartu se připojte k síti `RidenLink-XXXXXX` heslem ze `setup-password.txt`. Na `http://192.168.4.1/` vyplňte jméno zařízení a síť 2,4 GHz. Novou adresu najdete v DHCP routeru. Přihlaste se pomocí `admin-password.txt`. Heslo v `ota-password.txt` platí pouze pro servisní ArduinoOTA.
- Zatím je podporováno DHCP. Ověřená konfigurace UART je 115200 Bd a adresa 001. Změna UART v běžícím systému není součástí této verze.

## Provoz a obnova

Web používá nešifrované HTTP v důvěryhodné lokální síti. API klíč ani s oprávněním k řízení nestačí ke správě sítě nebo firmwaru. Nastavení nového připojení přeruší spojení a po úspěchu restartuje ESP. Původní síť se použije, pokud se nová do 35 s neosvědčí. Získání IP nepotvrzuje dostupnost nové sítě z původního počítače.

Přenos obrazu může během zápisu dočasně pozastavit obsluhu klientů a pravidelný sběr vzorků. Výstup se ověřuje samostatným čtením před přenosem a před dokončením. Při nejasném výsledku zkontrolujte panel, novou IP, verzi a identifikátor startu. Neopakujte automaticky zápis.

Návrat k dřívějšímu kompatibilnímu sestavení je ruční. Pro 0.7.0 bez nových metadat použijte původní servisní postup. Starší verze načte původní Wi-Fi z EEPROM. Při neúspěšném startu může být nutné sériové nahrání. Automatický návrat po poruše bootu není implementován.

## Distribuce

`python tools/package_firmware.py 0.8.0 --distributable --input-dir local/0.8.0 --public-key <PEM> --output-dir local/dist-080` přijímá veřejnou část klíče a kontroluje podpis, verzi, typ sestavení i shodu obou obrazů. Vytvoří factory, OTA, manifest a SHA256SUMS. Soukromé sestavení nástroj odmítne. Soubor SHA256SUMS z balicího nástroje pokrývá pouze firmware a manifest. Vydání na GitHubu obsahuje souhrnný SHA256SUMS.txt včetně desktopu a PDF. Pro veřejné vydání používejte vyhrazený vydavatelský klíč a nepřikládejte individuální instalační soubory.
