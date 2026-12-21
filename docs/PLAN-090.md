# Společné měřicí pracoviště RidenLink a OwonLink

**Odloženo 21. 12. 2026.** Číslo 0.9.0 je pracovní označení původního návrhu. Termín ani zařazení do vydání nejsou závazné. Přednost má samostatný návrh instalátoru firmwaru v desktopu. [Přehled vydání](ROADMAP.md)

## Co má uživatel získat

Uživatel uvidí vedle sebe nastavení a odečet zdroje RD6006 a nezávislé měření multimetru OWON XDM2041. Při měření napětí na stejných svorkách porovná obě hodnoty, označí změnu zátěže a později záznam znovu otevře. Výpadek jednoho přístroje nepřeruší záznam druhého.

- Web a API zdroje zůstanou na ESP8266. RidenLink bude dál fungovat samostatně bez počítače, Raspberry Pi i MCP.
- [Desktop](../desktop/README.md) bude číst obě API přímo. Adaptér OwonLinku využije existující snímky kolektoru na Raspberry Pi (`/snapshot?channel=1`, druhý kanál podle dostupnosti a platnosti). Nebude vytvářet další relaci SCPI. Přechod kolektoru na ESP32 se má omezit na adaptér.
- Každý vzorek ponese přístroj, kanál, veličinu, jednotku SI, původ hodnoty, čas měření nebo příjmu s rozlišením jejich původu, platnost a stáří. Výpadky a zastaralá data budou viditelné.
- V záložkách Přístroje, Pracovní plocha, Profily a Sekvence půjde uložit rozložení, kombinovat kompaktní a věrné panely a používat světlý i tmavý režim.
- Graf nabídne více řad a os, minimum, maximum, průměr a populační směrodatnou odchylku. Rozdíl půjde počítat jen pro srovnatelné veličiny a jednotky po potvrzení stejného měřicího bodu a při dodržení tolerance časového rozdílu. Pro nulovou referenci se relativní rozdíl nezobrazí.
- Dlouhé záznamy zůstanou v počítači. Uložení, otevření a export CSV zachovají původní časy, časové rozdíly, mezery, poznámky a změny nastavení. Časové párování vzorků nezaručuje hardwarovou synchronizaci.

## Volitelné řízení a automatizace

Nejdřív ověřit [osm stávajících čtecích nástrojů MCP](../mcp/README.md) na samostatném serveru. Nasazení vyžaduje samostatný provozní postup s testem a návratem. Desktop nebude na serveru závislý.

Zápisy vyžadují zvláštní schválení. Kandidáty jsou `riden_set_voltage_current` při OFF, `riden_output_on`, `riden_output_off`, `riden_verify_state` a `riden_apply_profile` se samostatnou serverovou knihovnou profilů JSON. Vyžadovat oprávnění, potvrzení zásahu, čerstvý stav a zpětné čtení. Po nejasném výsledku neopakovat zápis naslepo.

Sekvence začnou editorem, validací a simulací. Příklad simulace projde 1 až 5 V po 1 V s limitem 100 mA, každý krok trvá 10 s a poslední akcí je OFF. Při ztrátě sítě může výstup zůstat zapnutý. Před živým provozem vyřešit bezpečné ukončení nezávislé na spojení, výpadek klienta a přednost ručního zásahu.

## Původní návrh rozdělení práce

| Vlna | Balíky pro agenty Sol 6.2 Medium | Výsledek |
| --- | --- | --- |
| 1 | A datový model, B adaptér OWON, G MCP | Smlouvy rozhraní, simulátory a čtecí testy |
| 2 | C konfigurace přístrojů, D panely a pracovní plocha, F záznamy | Oba přístroje a nezávislé ukládání dat |
| 3 | E grafy a porovnání, H simulátor sekvencí, I automatické sestavení | Analýza a balíčky pro Windows, Linux x64 a ARM64 a macOS |
| 4 | J přejímka spolu s autory částí | Reprodukovatelné výsledky, dokumentace a rozhodnutí o vydání |

## Postup ověření po obnovení vývoje

1. Alpha 1 ověří model a klienty na simulátorech. Alpha 2 zobrazí oba živé panely.
2. Alpha 3 ověří grafy, časové párování a opětovné otevření záznamu. Alpha 4 prověří čtecí MCP a simulaci sekvencí.
3. RC1 porovná údaje s fyzickými panely RD6006 a XDM2041. RC2 prověří výpadky, ruční zásahy a obnovu klientů. RC3 prověří dlouhodobý provoz, instalaci na cílových systémech a příručku.
4. Pro 1.0 počítat alespoň s 24 hodinami souběhu. Další možné směry jsou pokročilá automatizace (1.1) a Siglent přes LAN (1.2). LabLink je pouze pracovní název případného společného řešení.
