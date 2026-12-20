# RidenLink 0.6.0-rc2 · zadání a přejímka

Rozhodnutí pro další vývoj nahrazuje původní návrh HTTPS, mTLS a oddělených rolí pro nastavení a zapnutí. Na ESP je nasazen rc2. Web, API a rozhodování zůstávají na ESP-12F bez Raspberry Pi. Provoz přes HTTP v důvěryhodné LAN, bez certifikátů. MCP na samostatném serveru zůstává čtecí.

## Dvě úrovně přístupu ke zdroji

| Přístup | Web, měření, historie, stav a diagnostika | U/I, ON i OFF | Heslo a správa klíčů |
|---|---|---|---|
| Anonymní nebo klíč read | ano | ne | ne |
| Klíč read/write | ano | ano | ne |
| Přihlášený správce webu | ano | ano | ano |

Správa přihlašovacích údajů je funkcí webového přihlášení. Web i klient s klíčem read/write mají stejné právo write na přístroj. Read klíč umožní rozpoznat identitu klienta, čtení funguje i bez něj. Nepřihlášený web ukáže panel bez dialogu pro heslo. Veřejná data nesmí obsahovat tajné údaje.

- Web má jedno změnitelné heslo bez jména, při prvním spuštění statickou výchozí hodnotu. Konkrétní hodnotu nastaví lokální konfigurace sestavení mimo Git. Zobrazit upozornění při používání výchozího hesla a doporučit změnu. Změnu uchovat přes restart a OTA. Při poškození uložených údajů uzamknout zápis a správu, neobnovovat automaticky výchozí přístup.
- Přihlášení vytvoří náhodnou relaci s omezenou platností v cookie HttpOnly a SameSite=Strict. Odhlášení, změna hesla a restart ukončí relace. Omezit pokusy o přihlášení. U změn z webu ověřit Host, Origin a CSRF token. Žádné změny přes GET ani zápisové CORS pro cizí weby.
- Ve správě webu lze vytvořit pojmenovaný klíč read nebo read/write, zobrazit ho jednou, vypsat jména, identifikátory a rozsahy a jednotlivé klíče zrušit. Nový klíč generuje ESP z kvalitního zdroje náhody. Uložit ověřovací hodnoty místo čitelných klíčů, heslo ověřovat pomocí standardní knihovny se solí. Nikdy nezapisovat tajné údaje do URL, auditního logu, CSV ani Gitu. Zrušení platí i pro příkaz čekající ve frontě.
- Desktop má pro připojení jen IP adresu a API klíč. Prázdný klíč znamená anonymní čtení. Posílat v hlavičce Authorization: Bearer, pouze na zadanou IP, bez přesměrování. Uložení přes bezpečné úložiště OS, při jeho nedostupnosti pouze v paměti. Při změně IP vymazat vazbu starého klíče. Demo zůstává oddělené. Staré údaje Basic nepřevádět na klíč.
- ESP vrací v capabilities účinné možnosti relace podle oprávnění, fáze sestavení a stavu zdroje. Chybějící nebo neplatné údaje nikdy nepovolí zápis. Veřejné GET zůstanou dostupné, neplatný klíč viditelně označit při ověření identity. Zápis bez platného přihlášení vrací 401, nedostatečné oprávnění 403. Nepřipustit kombinování relace a klíče pro zvýšení práv. Ověřit každou operaci na ESP.
- HTTP umožňuje odposlech hesla, relace i klíče a změnu provozu. Jednorázové zobrazení klíče, CSRF a kontrola pořadí příkazů toto riziko neřeší. Doporučená je izolovaná LAN bez přesměrování portů, mimo LAN přístup přes VPN. Viz [OWASP REST Security](https://cheatsheetseries.owasp.org/cheatsheets/REST_Security_Cheat_Sheet.html#https). Podepsané OTA se samostatným heslem zůstává oddělené od práv k přístroji.

## Práce agentů Sol 6.2 Medium

| Vlna | Agent | Dodávka a podmínka převzetí |
|---|---|---|
| 1 | A · Transport | Jediný správce UART, FC03 a omezený FC06 pro 8, 9 a 18. Oddělit sestavení pro čtení, U/I a výstup. Zpětný odečet po každém kroku, při ztrátě potvrzení žádné automatické opakování. |
| 1 | B · Přístup na ESP | HTTP, veřejné GET, webové relace, správa hesla a klíčů, ověření identity, odvolání a audit bez tajných údajů. Předat popis cest, stavů a testovací odpovědi. |
| 1 | C · Pravidla řízení | Pouze oprávnění read a write. Nahradit podmínku secureChannel výslovným vyhodnocením lokálního přístupu bez předstírání TLS. Revize, epochy, fronta, limity, ochrany, blokace při OTA a změnách z panelu. |
| 2 | D · Web | Anonymní panel, přihlášení a odhlášení, změna hesla, generování a rušení klíčů, editor U/I a samostatné potvrzení ON. Po vypršení relace přechod na čtení. |
| 2 | E · Desktop | IP a klíč, anonymní režim, rozlišení neplatného a čtecího klíče, přepnutí mezi cíli, bezpečné uložení a oddělení dema. |
| 2 | F · QA | Matice přístupů na všech cestách, zákaz správy přes API klíč, expirace, odvolání ve frontě, CSRF, souběh, restart, porucha úložiště, OTA a návrat na rc1. Regrese desktopu, CSV a čtecího MCP. |

Integrace po první vlně sjednotí kontrakt a ověří jej na emulátoru. Po druhé vlně následuje společná kontrola, testy, ověření zdrojů na GitHubu, velikosti a podpisu obrazu. Agenti nepřistupují k fyzickému zdroji.

## Skutečné pořadí sestavení 20. 12. 2026

1. **rc2a** umožnila pouze vypnutí. Čtecí rc1 neuměla vypnout výstup. Pro první dva přechody byl výjimečně povolen podepsaný přenos při stabilní malé pasivní zátěži po třech kontrolních odečtech. První sestavení při nedostupnosti úložiště správně zamklo ovládání.
2. **rc2a.1** oddělila svazek přístupů. Přihlášení a správa klíčů prošly, OFF potvrzen nulovým odečtem. Další OTA proběhly při OFF s připojeným odporem.
3. **rc2b** ověřila nastavení 4,50 V a 5 V při 150 mA s vypnutým výstupem. Čtecí klíč přežil OTA do rc2c a byl zrušen.
4. **rc2c** přidala ON a ověřila CV a CC. Po změně stavu se měření aktualizovalo později než bit výstupu.
5. **rc2** čeká po ON/OFF 450 ms před odečtem. Režim CV/CC při přechodu ověř podle dalšího vzorku. [Výsledky](ROADMAP.md) a [API](API.md).

Povolení pro tento test není obecná výjimka pro aktualizace. Pro běžnou OTA ověř OFF a odpoj zátěž. Žádné automatické ON při startu, přihlášení, obnově spojení nebo změně U/I. Firmware respektuje rozsah modulu a čtené ochrany. Neodvozuje mez ze štítku adaptéru ani z připojeného odporu. OPP 0 znamená, že se nelze spoléhat na výkonové omezení. Ochrany se nemění.
