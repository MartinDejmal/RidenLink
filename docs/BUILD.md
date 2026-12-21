# Sestavení RidenLinku 0.8.0

Pro hotové soubory z GitHubu a migraci ze starší verze použijte [instalační postup](INSTALL-080.md). Následující příklady popisují vlastní sestavení.

## Vývojové prostředí

Použijte Python 3.11 s PlatformIO (zde distribuce pioarduino), nástroje spouštějte z kořene repozitáře. Pro webové testy použijte Node.js 24. Verze platformy ESP8266 a ArduinoJson určuje [platformio.ini](../firmware/platformio.ini). Následující příkazy pro PowerShell počítají s instalací PlatformIO v uživatelském profilu.

```powershell
$env:PYTHONUTF8 = '1'
python -m venv .venv
$env:Path = "$PWD/.venv/Scripts;$env:Path"
python -m pip install -r tools/requirements.txt
python tools/build.py check --baud 115200 --address 1 --control full --check
python tests/test_release.py
# Následující dva testy potřebují také překladač C/C++ (na Windows prostředí MSVC)
python tests/access/test_access.py
python tests/api/test_api.py
python -m unittest discover -s mcp
node --test tests/web/panel.test.cjs
```

I kontrolní sestavení vytvoří lokální údaje. Před sestavením pro již osazené ESP obnovte původní zálohu. Vývojové prostředí vyžaduje při prvním stažení balíčků připojení k internetu. Chraňte soubory v `local/` i vygenerované hlavičky.

| Soubor v local/ | Účel |
|---|---|
| signing.pem | Soukromý klíč pro podpis OTA. Po jeho ztrátě je nutná sériová obnova. |
| access.json | Heslo OTA a údaje pro kompatibilitu s původním Basic. |
| admin-password.txt | Statické počáteční heslo konkrétní instalace. Změněné heslo uchovává ESP. |
| setup-password.txt | Heslo první konfigurace AP u soukromého sestavení. |
| wifi.json | Ručně vytvořený JSON s řetězci `ssid` a `password` pro stolní nastavení. |

Wi-Fi a přístupy mají oddělené svazky. Při přechodu z 0.7.0 se Wi-Fi načte z původní emulované EEPROM. Zachovejte rozložení 4 MB flash s 1 MB pro FS. Běžné soukromé sestavení obsahuje instalační hesla. Pro distribuci použijte výhradně `--distributable` a [kontrolu balíčku](INSTALL-080.md#distribuce).

## Varianty a první instalace

[Čtecí knihovna](../firmware/lib/RidenModbus/) má také nativní C++ testy. Skript build.py vytváří místní hlavičky pro autentizaci, variantu a komprimovaný web. Bez příznaku --check vznikne pod local/<verze>/ sériový obraz serial.bin a podepsaný ota.bin. Každé změně sestavení dát novou verzi. Výstup PlatformIO v .pio nepoužívat k ručnímu nahrání. Může pocházet z jiného testovacího sestavení.

| Příznaky build.py | Chování |
| --- | --- |
| žádné | Výchozí tichý režim. UART aplikace neaktivní, žádné měření. Boot ROM může při startu vyslat vlastní výpis. |
| --bench | Jen mimo zdroj. Nastavení Wi-Fi a diagnostika přes FT231X. |
| --simulator | Interní simulace Modbus. Vzorky označené simulator. |
| --serial-fixture | Jen na stole s PC. 115200 Bd, 8N1, adresa 1. Označeno simulator. |
| --baud a --address | Pouze čtecí UART pro ověřený UniSoft. Mapy 7 a 8 ověřeny na zdroji, mapa 8 i se zátěží. |
| --baud 115200 --address 1 --control full | Řízení přes UART. Vyžaduje kompatibilní UniSoft. Varianty off a set omezují dostupné příkazy. |

Nástroje pro sériové nasazení očekávají FT231X (VID 0403, PID 6015) a konkrétní ověřenou 4MB flash. Kontrola identifikace vychází z výstupu esptool 3.0 z balíčku PlatformIO tool-esptoolpy. Při nesouladu se zápis zastaví.

Při prvním sériovém nahrání použít [stolní zapojení](HARDWARE.md) a ručně vyvolaný bootloader. Příklady s proměnnými pro ověřený port, ID čipu, verzi a IP

```powershell
$benchVersion = 'bench-01'
$nextVersion = 'silent-01'
# $port je ověřený sériový port. $chipId a $ip doplňte po příslušných odečtech.
python tools/build.py $benchVersion --bench
python tools/deploy.py $benchVersion --serial $port
python tools/provision.py $port
python tools/provision.py $port --configure $chipId
python tools/build.py $nextVersion
python tools/deploy.py $nextVersion --ip $ip --isolated-bench
python tests/bench.py $ip disabled $nextVersion
```

Před --configure vyplnit v local/wifi.json hodnoty ssid a password jako JSON řetězce. Pokud po nahrání není odpověď, nejdřív zkontrolovat port a stav. Pro normální start po odpojení USB nechat GPIO0 volný. Firmware pro vestavbu nepřijímá sériovou konfiguraci.

Aktualizovat jen při vypnutém výstupu, s ověřeným napájením. Při aktivním zdrojovém UART nástroj vyžaduje navíc --output-off po fyzické kontrole panelu. Před opakováním přerušeného přenosu ověřit aktuální verzi a stav. Návrat je ručním odesláním dříve ověřeného podepsaného obrazu, při nedostupné síti přes FT231X mimo zdroj. Automatický návrat po chybě aplikace není implementovaný.


## Přechod do přístroje

Ještě na izolovaném stole lze z tiché varianty přejít na UART. Před zapojením do zdroje odpojte USB převodník i jeho napájení. Na RD6006 nastavte TTL+EN, 115200 Bd a adresu 001. Začněte s vypnutým výstupem bez zátěže. Ověřte čtení, verzi UniSoftu, mapu registrů a ochrany. Teprve pak přejděte na sestavení s řízením.

```powershell
# Samostatný modul s tichým firmwarem, mimo zdroj
python tools/build.py read-01 --baud 115200 --address 1
python tools/deploy.py read-01 --ip $ip --isolated-bench

# Po osazení a ověření čtení, výstup OFF a zátěž odpojená
python tools/build.py 0.8.0 --baud 115200 --address 1 --control full
python tools/deploy.py 0.8.0 --ip $ip --output-off
python tests/installed_idle.py $ip 0.8.0
```

Při každé změně obrazu použijte novou verzi. Ověřte [přístup](ACCESS.md) a [postup návratu](OTA.md). Před nahráním musí být na PC dostupný balíček PlatformIO s nástrojem espota.py pod uživatelským profilem.
