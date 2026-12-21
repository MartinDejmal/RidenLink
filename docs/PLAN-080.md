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
