# RidenLink 0.8.0 · správa zařízení

Vývoj vychází z v0.7.0. Cílem je aktualizovat ESP z prohlížeče bez instalace vývojových nástrojů. Ověření podpisu již existuje v ArduinoOTA. Podepisuje vydavatel, uživatel vybírá hotový soubor. Správa je vyhrazena webové relaci správce. Aplikační klíč write dál řídí výstup, nezíská správu zařízení.

## Stabilní 0.8.0 · 21. 12. 2026

[GitHub Release](https://github.com/MartinDejmal/RidenLink/releases/tag/v0.8.0) · [Příručka](RidenLink-0.8.0-cs.pdf) · [Instalace](INSTALL-080.md) · [Kontrola sestavení](https://github.com/MartinDejmal/RidenLink/actions/runs/50825256481)

- Firmware, desktop a MCP uvádějí 0.8.0. Zdrojový kód ESP a webu se proti RC2 nezměnil. Úspěšně ověřena shoda vloženého webu, podpis a opakované zabalení. Obraz factory má 512 960 B, OTA 513 220 B. V distribučních obrazech nebyl nalezen původní instalační záznam ani instalační hesla.
- Webový formulář provedl jeden přenos RC2 → 0.8.0. Po HTTP 200 ověřena změna boot_id, správná verze, platná data UART a stav OFF. Nastavení 5 V / 6 A, ochrany, M0–M9 a metadata API klíčů zůstaly zachované. Funguje původní přihlášení správce.
- Při souběhu po OTA za 190 s prošlo 93 čtení webu, 92 vzorků CSV bez mezer, 95 volání MCP bez chyby i opakování a čtyři přihlášení po 16 čteních. Prošla následná kontrola historie, všech deseti pamětí a obsluhy požadavků během přihlášení. Hodinový běh níže patří RC2.
- Na počítači prošlo 30 testů MCP a 20 testů desktopu. Ověřen obsah obou desktopových archivů x64 a shoda aplikace včetně webu se zdroji. Testy rozbalených aplikací proběhly na Windows a v Ubuntu 24.04 přes WSLg s vypnutou akcelerací GPU. PDF má osm stran a odkazy na označenou verzi.

## Původní postup vývoje

1. A/B/D · Oddělit údaje jednotlivého modulu od distribučního obrazu. Zachovat starý formát Wi-Fi a úložiště účtu. Přidat typ sestavení a verzi do podepsaného obrazu, vázat změny zařízení na potvrzený stav OFF.
2. B/D/G · Přenos do volné oblasti flash, kontrola integrity a cíle, restart a nové ověření verze. Neúspěšný přenos nesmí spustit restart. Připravit manifest a kontrolu veřejných příloh.
3. C/E · Nastavení v prohlížeči, změna sítě s návratem, první konfigurace přes individuálně chráněný AP. Výpadek běžné Wi-Fi nesmí sám aktivovat AP.
4. F/H · Přístup z desktopu, verze vydání, simulace chyb přenosu a regresní testy. MCP zůstává čtecí.
5. RC1 · Na izolovaném modulu ověřit první instalaci a obnovu. Na osazeném modulu při OFF použít soukromý přechodový obraz stejným klíčem jako 0.7.0. Zkontrolovat přihlášení, klíče, paměti, ochrany a souběh klientů.
6. RC2/RC3 · Ověřit další aktualizaci z webu a návrat ke kompatibilnímu podepsanému vydání. Pro 0.7.0 bez nových metadat zachovat servisní cestu. Automatická obnova po selhání bootu není zaručena. Záloha na PC a sériová obnova zůstávají potřebné.
7. Stabilní vydání · Zopakovat přejímku, zkontrolovat absenci osobní konfigurace, aktualizovat PDF a vydat ověřené balíčky.

Vývojové obrazy a testovací klíče se nepublikují. Testy ztráty napájení, smazání konfigurace nebo chybného bootu patří na náhradní modul.

## Ověřeno 21. 12. 2026

Zdrojový stav [4d0d028](https://github.com/MartinDejmal/RidenLink/commit/4d0d0287a8a4f8ae37ae22f6389345fdb6aa7a30). Zkoušky na RD6006 s UniSoftem 1.42.1p, mapa 8, 115200 Bd, adresa 001. Výstup OFF. Bez povelů ke změně U/I nebo výstupu.

- Na 0.7.0 byla servisní cestou nasazena soukromá přechodová 0.8.0-rc1 (513 636 B). Původní přihlášení prošlo. Wi-Fi se přenesla z EEPROM, uložený instalační záznam byl potvrzen.
- Skutečný formulář webu v Chromiu odeslal jeden požadavek s obrazem 0.8.0-rc2 (513 236 B) sestaveným bez instalačních hesel. HTTP 200, nová hodnota boot_id, správná verze, platné čtení UART a OFF. Shoda obsahu webu, ochran, všech pamětí i metadat API klíčů. Vyhledání Wi-Fi prošlo bez změny sítě.
- Za 190 s prošlo 93 čtení webu, 92 vzorků desktopového CSV bez mezer, 95 volání MCP bez chyby a opakování a čtyři další přihlášení s 16 čteními na klienta. Při kontrole po 302 s žádné chyby UART ani restart HTTP či obnova Wi-Fi. Minimální zaznamenaná volná paměť 17 592 B.
- Ruční návrat z RC2 na zálohu 0.7.0 a opětovné nasazení RC2 přes ArduinoOTA prošly. Po obou restartech ověřeno přihlášení a porovnání se stavem před migrací.
- Offline proběhly simulace [sítě](../tests/network/sim/README.md) a [přenosu firmwaru](../tests/ota/README.md), kontrola sestavení a distribuce. [GitHub Actions](https://github.com/MartinDejmal/RidenLink/actions/runs/50806314910) ověřily sadu regresních testů i oba typy obrazu s jednorázovými testovacími přístupy.

## Hodinový souběh RC2 a kontrola distribuce · 21. 12. 2026

Na fyzickém RD6006 proběhl čtecí test s výstupem OFF. Web načítal obsah z ESP, Electron běžel ze zdrojů a všech osm nástrojů MCP volalo ESP přes lokální bránu. Přihlášení správci jen četli. Celkový čas včetně ukončení klientů byl 3 613 s.

```sh
python tests/soak.py <IPv4> 3600 --idle --memories --anonymous --late-logins 12
```

Pro dodatečná přihlášení nastavte `RIDEN_TEST_PASSWORD_FILE` na cestu k soukromému souboru s heslem správce.

| Kontrola | Výsledek |
|---|---|
| Web v Chromiu | 1 798 úspěšných čtení, žádná chyba ani zastaralý stav |
| Další relace správce | 12 přihlášení během prvních osmi minut, každé 16 čtení bez chyby |
| Desktop | 1 798 nulových vzorků v CSV bez mezer |
| MCP | 1 805 úspěšných volání včetně M0–M9, z toho 1 803 na první pokus |
| Odezva MCP | Medián 79 ms, 95. percentil 125 ms, maximum 1 422 ms |
| ESP | Volná halda při prvním i posledním diagnostickém odečtu 20 360 B, zaznamenané minimum 15 456 B |
| Komunikace | Bez chyb UART, restartu HTTP, obnovy Wi-Fi a výpadků vzorkování ESP |

V 16. sekundě se po překročení času pro připojení opakovala diagnostika (celkem 1 422 ms). Ve 170. sekundě klient při čtení historie ztratil spojení před přijetím hlaviček (celkem 328 ms). Oba čtecí požadavky uspěly napodruhé. Příčina na síti nebo zařízení není potvrzena. Po testu byl výstup stále OFF, nastavení 5 V / 6 A, paměti i ochrany se shodovaly s výchozím snímkem.

### Kontrola balíčků

- Firmware 0.8.0-rc2 · factory 512 976 B, OTA 513 236 B. Ověřen podpis OTA, shoda těla s factory, cílová konfigurace, verze, otisk veřejného klíče, manifest, součty SHA-256 a vložený web. Kontrola nenašla původní instalační záznam ani tři instalační hesla. Opakované zabalení stejných vstupů dalo totožné soubory.
- Desktop 0.8.0-alpha1 · 20 testů prošlo. Windows x64 ZIP (74 souborů) a Linux x64 tar.gz (73 souborů) souhlasí po bajtech se sestavenými adresáři. Ověřena licence, oprávnění Linuxu a obsah ASAR vůči zdrojům včetně vloženého webu. Po rozbalení prošly v demu nastavení, paměti i uložení profilu. [Prostředí a omezení](../desktop/README.md).
- Příručka RC2 · 7 stran, 7 záložek, všech pět odkazů míří na existující soubory ve větvi. Výsledky pro finální balíčky jsou v oddílu o stabilní verzi.

## Omezení verze 0.8.0

Na skutečném zařízení zatím nebylo ověřeno první spuštění čisté flash s instalačním souborem, AP a ztráta nové sítě při konfiguraci. Přerušení zápisu se testovalo v simulaci. Sériovou obnovu a tyto zkoušky provádět na samostatném modulu. Fyzické ověření konfiguračního AP je odložené.

V této verzi je IP z DHCP a UART určuje sestavení. Desktop 0.8.0 otevírá správu ESP v prohlížeči a z nabídky odkazuje na vydání. Automatickou instalaci desktopu ani automatický návrat po poruše startu nepodporuje. [Průvodce](INSTALL-080.md) · [PDF](RidenLink-0.8.0-cs.pdf).
