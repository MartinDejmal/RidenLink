# Příprava podepsaného vydání firmwaru

Přípravu spouštějte z kořene repozitáře s Pythonem PlatformIO, který má nainstalované přesné verze z `tools/requirements.txt`. Dále potřebujete Node.js, npm, nainstalované závislosti desktopu podle `desktop/package-lock.json`, g++ a POSIX shell (na Windows ve WSL) a pro úplné webové testy Chrome nebo Chromium.

```powershell
python tools/release.py 0.9.0 --output-dir local/dist-090
```

Jde o přípravu nového adresáře. Nadřazený adresář musí existovat. Příkaz kontroluje verzi a závislosti, spouští offline testy Pythonu, webu, desktopu a hostové C++ testy. Teprve poté načte stávající vydavatelský podpisový klíč v `local/signing.pem` a sestaví distribuční profil UART 115200/001 s plným řízením. Proměnnou `RIDEN_RELEASE_KEY_FILE` lze určit cestu k existujícímu souboru vydavatele mimo pracovní kopii. Platí jen pro přípravu vydání. Klíč musí odpovídat pevnému veřejnému klíči desktopu. Nástroj chybějící klíč nevytváří. Formát obrazu a podpis RSA-2048/SHA-256 zůstávají kompatibilní s 0.8.0.

Po sestavení se samostatně ověří podpis veřejným klíčem, shoda továrního a podepsaného OTA obrazu, cílová konfigurace, verze, velikosti a kontrolní součty. Výsledek následně ověří přímo desktopový ověřovač vydání. Vše probíhá v dočasném adresáři vedle cíle. Teprve po úspěchu se kompletní adresář přejmenuje na požadovaný cíl. Existující vydání se nepřepisuje. Při chybě úloha odstraní dočasné soubory a nevytvoří cílový adresář.

Takto vytvořený adresář obsahuje:

- `ridenlink-0.9.0-esp8266-factory.bin`
- `ridenlink-0.9.0-esp8266-ota.bin`
- `manifest.json`
- `SHA256SUMS`
- `RELEASE-NOTES.md` jako místní podklad pro vydání

První čtyři soubory jsou přílohy firmware pro GitHub Release. Podklad pro vydání doplňte o výsledky přejímky, omezení a změny. Pokud bude vydání doplněno o PDF a desktopové balíčky, připravte celkový soupis jejich kontrolních součtů, viz [instalace 0.8.0](INSTALL-080.md). Příkaz neposílá soubory na GitHub ani nenahrává firmware do zařízení. Publikaci a nasazení provádějte samostatně po review a přejímce.

Izolované testy koordinátoru lze spustit samostatně bez PlatformIO sestavení i bez vydavatelského klíče.

```powershell
python tests/test_release_pipeline.py
```
