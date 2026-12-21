# Testování přístupu a souběhu klientů

Ověření identity a správy klíčů před další fází zkoušek na přístroji. V kořeni RidenLink spusťte Python s balíčkem `requests`.

```powershell
python tests/rc2/access_live.py <IPv4> 0.6.0-rc5
python -m unittest discover -s tests/rc2 -v
```

Použijte přesnou verzi běžící na ESP. Heslo načte z `local/admin-password.txt`, nesmí být součástí argumentů. Vytvoří pojmenované dočasné klíče, ověří jejich oprávnění a zneplatnění, následně je odstraní a odhlásí se. Při chybě během tvorby zkusí vyhledat vlastní klíče podle jedinečných jmen a odstranit je. Potřebuje dva volné sloty klíčů. Pokud úklid selže, vypíše pouze jména dočasných klíčů pro dohledání ve webové správě.

Skript testuje pouze veřejné GET a autentizaci/správu. Všechny pokusy o změnu hesla obsahují prázdné JSON a očekávají odmítnutí. Žádné PUT na přístroj, OTA, restart, změna hesla ani příkaz výkonové části. Otestované jsou také neplatné a kombinované přihlašovací údaje, CSRF, Origin a Host, cache policy a atributy cookie. Výtisk obsahuje pouze stav a popis chyby bez těl odpovědí a tajných údajů.

Expirace čtyřhodinové relace, zachování klíčů po restartu a OTA, porucha úložiště, přesná autorizace fyzického zápisu, odvolání operace ve frontě, souběh a fyzické výkonové zkoušky vyžadují další samostatné ověření podle `docs/RC2.md`. Stávající `tests/installed_idle.py` ověřuje i čtecí MCP v anonymním režimu RC2 při potvrzeném OFF po čistém startu.

## Přihlášení po aktualizaci a souběh od rc3

Na důvěryhodné LAN s vlastním ESP, lokálním výchozím heslem, Chrome nebo Edge, Node.js 24 a nainstalovaným desktopem spusť z kořene projektu tyto testy. Dočasný profil Chrome se přihlašuje přes skutečný formulář. Přepínač `--legacy` simuluje přetrvávající Basic z rc1 pomocí fiktivních údajů. Před testem s přihlášením dokonči rozpracované nastavení U/I, nová relace zruší jeho ověření.

```powershell
node tests/web/live.cjs <IPv4> 0 --legacy
node tests/web/live.cjs <IPv4> 0 --outage
python tests/soak.py <IPv4> 600 --idle
python tests/soak.py <IPv4> 3600
```

Pro přístupové testy v jiném pracovním adresáři lze nastavit `RIDEN_TEST_PASSWORD_FILE` na cestu k souboru s heslem. Nikdy nezadávejte přímo hodnotu hesla jako argument příkazu. Výchozí cesta je `local/admin-password.txt`.

Souběh s `--idle` vyžaduje OFF. MCP kontroluje výstup a nulové hodnoty v aktuálních odečtech. Desktop kontroluje nulové vzorky v celém CSV. Pro ověření souvislého stavu doplňte kontrolu čítačů ESP před a po testu.

Volba `--candidate` u `tests/soak.py` nebo `tests/web/live.cjs` načte v dočasném profilu Chromu lokální HTML nad skutečným API. Používejte pouze s důvěryhodnými zdroji, web má přístup k přihlášené relaci. Pro přejímku nasazeného webu přepínač vynechte. Při výpadku MCP uvidíte v `mcp.jsonl` fázi spojení, třídu chyby a případně číslo systémové chyby. I při úspěšném opakování zůstane první chyba v záznamu.

Volba `--outage` simuluje nedostupnost sítě pouze v prohlížeči a kontroluje obnovení bez odeslání PUT. Poslední test očekává trvale zapnutý výstup s malou stabilní zátěží. Ověř ji samostatně. Test výstup nijak neovládá. Po dobu testu nech PC vzhůru. Web v Chromu, skrytý Electron s CSV a lokální MCP přes HTTP čtou stejný zdroj. MCP střídá šest nástrojů po dvou sekundách. Výsledky v `local/soak-*/` zahrnují web.log (sekundy, úspěchy, chyby, zastaralé kontroly, pořadí vzorku), desktop.log, mcp.jsonl a result.json. Nulové kódy klientů a nulové chyby MCP doplň kontrolou vývoje připojení, paměti a latencí. Test neověřuje produkční server MCP.

V `web.log` uvádí `read failed` u sledovaných GET cestu, čas od začátku sledování v ms, délku požadavku v ms, stav HTTP nebo `no-headers` a chybu. Řádek `read recovered` měří od první chyby do dokončení nového úspěšného GET stejné cesty v ms. Řádek `stale check` rozlišuje platnost dat, stav přihlášení a změnu pořadí vzorku. Při `--outage` se očekávaná odpojení také zapisují, do počtu neočekávaných chyb se nezahrnou.

## Druhý počítač a obnova Wi-Fi

Na druhém počítači ve stejné LAN stačí Python 3.9 nebo novější. Pro srovnání je vhodný Raspberry Pi připojený kabelem. Příkaz spusťte z kořene projektu na každém měřeném počítači.

```text
python3 tests/peer.py <IPv4> --rounds 144
```

Test používá pouze standardní knihovnu a moduly `mcp/riden_tools.py` a `mcp/riden_mcp.py`. Dočasný server poslouchá jen na loopbacku. Šest nástrojů střídavě čte ESP bez přihlášení. Po každém volání následuje dvousekundová pauza. Porovnejte fáze opakovaných spojení, medián, p95 a maximum. Úvodní kontrola zařízení se do počtu volání nezapočítává. Při chybě nebo narušení průběhu test končí. Srovnání vyžaduje firmware s čítačem `http_restarts` od rc5.

Pro skutečný výpadek ukončete ostatní testy, ověřte vypnutý výstup na panelu a spusťte následující příkaz z počítače se stabilním připojením. Monitor pouze čte stav a statistiky.

```text
python3 tests/wifi_recovery.py <IPv4> --seconds 300
```

Po zprávě `READY` v přístupovém bodě odpojte pouze modul RidenLink od Wi-Fi na 45 až 60 sekund. Potom připojení povolte a zkontrolujte na panelu, že výstup zůstal vypnutý. ESP i zdroj musí zůstat napájené a po návratu musí být modul dostupný na původní IP. Zákaz přístupu k internetu sám neprokáže odpojení rádia. Monitor vyžaduje pozorovanou nedostupnost alespoň 15 s, nárůst čítače Wi-Fi, pokračování vzorkování bez nové chyby nebo mezery, stejná nastavení U/I, nulový výstup a připravenou OTA. Naměřený interval závisí na periodě dotazů a časovém limitu spojení.

Volbu `--brief` použijte pro jednorázovou deasociaci v přístupovém bodě. Vyžaduje přírůstek čítače `wifi_reconnects`, i když se klient stihne připojit mezi dvěma odečty. Hlášený čas je interval mezi platnými odečty, nikoli délka výpadku rádia. Krátká zkouška neověří třicetisekundovou větev obnovy.
