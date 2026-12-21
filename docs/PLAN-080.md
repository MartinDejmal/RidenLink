# RidenLink 0.8.0 · správa zařízení

Vývoj vychází z v0.7.0. Cílem je aktualizovat ESP z prohlížeče bez instalace vývojových nástrojů. Ověření podpisu již existuje v ArduinoOTA. Podepisuje vydavatel, uživatel vybírá hotový soubor. Správa je vyhrazena webové relaci správce. Aplikační klíč write dál řídí výstup, nezíská správu zařízení.

## Postup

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

## Omezení kandidáta

Na skutečném zařízení zatím nebylo ověřeno první spuštění čisté flash s instalačním souborem, AP a ztráta nové sítě při konfiguraci. Přerušení zápisu se testovalo v simulaci. Sériovou obnovu a tyto zkoušky provádět na samostatném modulu. Zbývá delší přejímka a kontrola distribučních balíčků před stabilním vydáním.

V této verzi je IP z DHCP a UART určuje sestavení. Desktop v 0.8.0-alpha1 otevírá správu ESP v prohlížeči a z nabídky odkazuje na vydání. Automatickou instalaci desktopu ani automatický návrat po poruše startu nepodporuje. [Průvodce](INSTALL-080.md) · [PDF](RidenLink-0.8.0-rc2-cs.pdf).
