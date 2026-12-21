# RidenLink Desktop 0.8.2 alpha

[Uživatelská příručka 0.8.0](../docs/RidenLink-0.8.0-cs.pdf) · Distribuční archivy pro Windows a Linux x64. Pro macOS je dostupné sestavení ze zdrojů. Electron zobrazuje tentýž web sestavený přes `web/bundle.cjs` jako firmware a předává pevně povolené požadavky API přímo do ESP v místní síti. Raspberry Pi ani MCP nejsou k provozu potřeba.

Novinkou verze 0.8.1 alpha je [průvodce první instalací firmwaru](../docs/DESKTOP-INSTALLER.md) pro samostatný ESP8266EX se 4 MB prázdné flash. Otevřete **RidenLink → Instalace firmwaru…**. Zápis i první start tímto průvodcem zatím čekají na ověření na fyzickém modulu.

## Použití

1. Rozbalte celý distribuční archiv do místní složky. Windows spouští `ridenlink.exe`, Linux `./ridenlink`, macOS aplikaci `RidenLink Desktop.app`.
2. Po prvním spuštění je zapnuté offline demo, které je na displeji označené „MÍSTNÍ DEMO“ a nekomunikuje s žádným přístrojem.
3. Klikněte na **Připojení** nebo otevřete **RidenLink → Připojení…**. Tlačítkem **Vyhledat přístroje v síti** vyhledejte ESP s firmwarem podporujícím službu mDNS RidenLink. Přístroj vyberte podle názvu, IP a MAC adresy, případně zadejte privátní IPv4 adresu ručně. Zadejte volitelný API klíč, vypněte offline demo a uložte připojení. Port HTTP je 80. V diagnostice lze zapnout **Vždy nahoře**.
4. Adresa, režim demo, poloha a připnutí okna jsou uložené v aplikačních datech uživatele. API klíč je uložený pomocí Electron safeStorage, při nedostupnosti bezpečného úložiště zůstává pouze v paměti. Změna adresy zruší vazbu dřívějšího klíče, volba zapomenutí klíče zruší jeho uložení. Prázdný klíč umožňuje anonymní čtení.

Položka **RidenLink → Otevřít web přístroje** otevře systémový prohlížeč na uložené IP adrese ESP, kde je dostupná správa přístroje. V místním demu je tato akce nedostupná. V prohlížeči se přihlaste přímo na ESP. **Nápověda → Vydání a aktualizace Desktopu** otevře oficiální seznam vydání na GitHubu, odkud můžete ručně stáhnout novou verzi Desktopu.

K dispozici je virtuální čelní panel RD6006, přehled hodnot, grafy U/I/P, statistika a diagnostika. Lokální historie zobrazení obsahuje až poslední hodinu a je dostupný její jednorázový CSV export. Při změně spojení nebo zdroje údajů panel neprezentuje dřívější hodnotu jako aktuální.

## Ovládání v místním demu

Simulace startuje s vypnutým výstupem na 5 V a 500 mA. Při OFF potvrďte U/I a samostatně ON. Při OFF se další zapnutí znovu podmiňuje potvrzením U/I. Model proměnné odporové zátěže okolo 18 Ω umí CV i CC. Meze 12 V, 2 A a 10 W patří jen simulátoru. Při přepnutí připojení se platnost příkazů ruší. Připojený zdroj umožňuje ovládání podle účinných oprávnění a možností vrácených ESP. Každý příkaz musí být potvrzen a vázán na aktuální stav.

## Dlouhý záznam CSV

V menu **Záznam → Zahájit záznam CSV…** vyberte vlastní nový soubor. Po zahájení se v titulku okna ukazuje `Záznam CSV`. Tlačítko **Ukončit záznam CSV** záznam uzavře, stejně jako změna připojení nebo zavření okna. Existující soubor aplikace nepřepisuje a záznam sama nespouští po restartu.

Zaznamenávají se dostupné platné vzorky z pravidelného čtení panelu přibližně po dvou sekundách, bez duplicit opakované sekvence. Záznam pokračuje při minimalizovaném okně a rozlišuje `uart`, `simulator` i místní offline demo (`local_demo=true`). Obsahuje UTC čas odvozený ze stáří vzorku, typ řádku `sample`, `gap` nebo `end`, zdroj, sekvenci, důvod výpadku/ukončení a U/I/P v SI jednotkách včetně nastaveného napětí a proudu. Výpadek nebo neplatný vzorek vytvoří jediný `gap` do obnovení dat. Čas mezery značí okamžik detekce. CSV používá středník a desetinnou tečku. Neobsahuje přihlašovací údaje. Tento záznam doplňuje krátkou historii firmware a hodinové grafy, které zůstávají v paměti panelu.

## Zabezpečení

Renderer načítá pouze lokálně zabalený web prostřednictvím `riden://panel/`; vlastní síťové spojení zakládá hlavní proces. Povolené jsou pouze přesné cesty `/api/v1/status`, `/system`, `/measurement`, `/protection`, `/history`, `/statistics`, `/auth/session`, `/capabilities`, `/memories` a `/memories/0` až `/memories/9` pod `/api/v1/`, vždy metodou GET. Příkazy U/I a výstupu jsou dostupné přes omezené IPC a předávány pouze metodou PUT na `/setpoint` nebo `/output`. Klíč se posílá pouze na zadanou IP v hlavičce Bearer. Adresa musí být privátní IPv4 z RFC 1918 nebo `127.0.0.1`; URL, porty, DNS názvy a přesměrování nejsou podporovány. Příchozí JSON má omezenou velikost a požadavek časový limit. Renderer má aktivní Chromium sandbox, izolovaný kontext, zakázaný Node.js, navigaci a nová okna. CSP povoluje pouze hash lokálního JS, lokální CSS a relativní API. Nativní menu otevírá dialog pro diskový záznam. Nativní dialogy importu a exportu knihovny otevírá hlavní proces přes omezené IPC. Renderer nedostane cestu k souboru. Uživatelský webový CSV export je omezený na lokálně vytvořené CSV blob soubory.

HTTP přenos klíče k ESP není šifrovaný. Aplikaci používejte v důvěryhodné lokální síti.

Vyhledání používá mDNS službu `_ridenlink._tcp.local` na portu 80. Hlavní proces nezávisle ověří každý oznámený přístroj anonymním GET `/api/v1/system`. Porovná adresu, název a verzi s oznámením a zobrazí MAC adresu z API. Toto je kontrola konzistence údajů v místní síti. Výběr výsledku vyplní formulář, připojení se změní až po uložení. Pokud se multicast nepřenáší nebo přístroj službu nezveřejňuje, je možné připojení zadat ručně. Skutečná funkce multicastu a změna DHCP čekají na ověření.

## Sestavení a ověření

Sestavujte z adresáře `desktop` pomocí Node.js 22.12 nebo novějšího a Pythonu 3.9+. Závislosti jsou uzamčené v `package-lock.json`: Electron 45.8.2 a @electron/packager 20.3.1, stejně jako u OWON Link. `npm ci` stáhne závislosti a runtime Electronu. Pro čistě lokální sestavení s připravenou npm/Electron cache lze použít `npm ci --offline`; pokud instalační politiku npm nelze změnit, rozbalení Electronu z cache lze vyvolat `node node_modules/electron/install.js`.

```sh
npm ci
npm test
npm run smoke
npm run smoke:installer
```

`npm run smoke:installer` otevře průvodce ve skrytém okně s dočasným profilem. Zruší skutečný dialog výběru portu a pro další kroky nahradí sériový modul simulací. Ověří odmítnutí neprázdné flash, výslovné spuštění zápisu, bezpečné uložení a načtení hesel, QR kód a export. Vyžaduje funkční systémové úložiště hesel. Pro živé stažení z GitHubu nastavte před testy prostředí `RIDEN_TEST_LIVE_RELEASE=1`. Žádný test neotevírá fyzický port.

U vývojové verze 0.8.1 prošlo 49 automatických testů včetně stažení vydání 0.8.0, kontroly podpisu a zápisu do paměťové simulace přes esptool-js. Na Windows prošel také průvodce s živým stažením, panel a obnova profilů po restartu. Sestaveny a zkontrolovány archivy Windows a Linux x64. Spuštění na nativním Linuxu a macOS i fyzická instalace zůstávají otevřené.

`npm test` používá mock HTTP pouze na izolované loopback adrese, testuje nastavení, přenos, demo i diskový záznam. `npm run smoke` načte skutečný Electron v neviditelném okně, používá dočasný profil a simulaci, ověřuje IPC, zabezpečení, pin, diskový i webový CSV export. Test nezapisuje do normálních uživatelských dat a nepřistupuje k ESP. Na Linuxu potřebuje smoke dostupné grafické prostředí, například `xvfb-run -a npm run smoke`.

Distribuce používá skutečný Electron runtime, není potřeba mít Node.js nainstalovaný na cílovém počítači. Sestavení jednotlivých platforem:

```sh
npm run build -- win32 x64
python package.py win32 x64
npm run build -- linux x64
python package.py linux x64
npm run build -- linux arm64
python package.py linux arm64
npm run build -- darwin arm64
python package.py darwin arm64
npm run build -- darwin x64
python package.py darwin x64
```

Pro macOS sestavujte na macOS a proveďte následné platformní podepsání/notarizaci podle způsobu distribuce. Linuxový archiv obnovuje spouštěcí příznaky Electronu i při sestavování na Windows. Cílová Linux distribuce musí umožňovat standardní Chromium sandbox. Archiv rozbalte pomocí `tar -xzf`. Nepoužívejte přepínač pro vypnutí sandboxu.

Veškeré balíčky a rozbalená distribuce jsou ve `desktop/dist/`, závislosti v `desktop/node_modules/`; obě cesty jsou ignorované v Gitu. Před vydáním ověřte, že sestavení obsahuje aktuální výstup `renderWeb()` a sdílený validátor `profiles/library.js`.

Ve verzi 0.8.0 prošlo 20 testů desktopu. Po rozbalení finálních archivů x64 prošlo místní demo, nastavení, deset pamětí a uložení profilu na Windows i na Ubuntu ve WSLg s vypnutou akcelerací GPU.

U 0.8.0-alpha1 byly 21. 12. 2026 rozbaleny a spuštěny archivy pro Windows x64 a Ubuntu 24.04 x64 ve WSLg. V obou prošlo místní demo včetně nastavení, deseti pamětí a uložení profilu. Ubuntu vyžadovalo knihovny NSS a NSPR (balíčky libnss3 a libnspr4). Ve WSLg s výchozí akcelerací hlásil Chromium při vykreslování chyby SharedImage. Při spuštění `./ridenlink --disable-gpu` zmizely. Nativní Linux mimo WSL a macOS nejsou tímto testem pokryty.

Ve vydání 0.7.0 prošla kontrola obsahu obou archivů a shody aplikace včetně webu se zdroji. Po rozbalení prošlo offline demo s pamětmi a profily na Windows x64 i pod Ubuntu 24.04 x64 ve WSLg s doplněnými knihovnami NSS a NSPR a vypnutou akcelerací GPU. Nativní Linux mimo WSL a macOS zůstávají k ověření. [Uživatelská příručka](../docs/RidenLink-0.7.0-cs.pdf).

Ve vydání 0.6.0 z 21. 12. 2026 byly na Windows ověřeny offline demo, testy desktopu a shoda zdrojů včetně webu s oběma archivy x64. Linuxový archiv nebyl spuštěn na cílovém systému.

Na Windows 20. 12. 2026 prošlo 16/16 Node testů i skrytý Electron smoke. Windows x64 ZIP a Linux x64 tar.gz vznikly lokálně. Linuxový balíček byl vytvořen a zkontrolován na Windows, na živém Linuxu ani macOS zde nebyl spuštěn. Skryté okno na Windows ověřilo U/I a ON/OFF v demu i čtení z reálného ESP 0.6.0-rc3 pod zátěží včetně zápisu CSV.

Volitelný test na zařízení se spouští pouze proti ověřené adrese vlastního ESP pomocí `npm run smoke -- --live-ip=<IPv4>`. Použije anonymní čtení, kontroluje vypnutý výstup (nebo při `--expect-load` zapnutý výstup a kladná měření) a do `local/web-preview/electron-uart.png` uloží náhled. Bez přepínače běží pouze offline test.

## Profily a paměti ve verzi 0.7.0

Desktop ukládá knihovnu formátu 1 a seznam oblíbených profilů do místního souboru `riden-profiles.json` v adresáři Electron `userData`. Změny knihovny se validují v hlavním procesu a zapisují atomicky. Při potvrzeném nahrazení knihovny importem vznikne `riden-profiles.backup.json` s předchozím obsahem včetně oblíbených; soubor obsahuje jedinou poslední takovou zálohu. Import i export JSON používají nativní dialog a sdílený validátor. Export přenáší pouze knihovnu, oblíbené zůstávají místní.

Čtení pamětí je omezeno na `/api/v1/memories` a jednotlivé cesty `/api/v1/memories/0` až `/api/v1/memories/9`. V místním demu jsou hodnoty pamětí simulované. Při nastavení profilu se ověří meze napětí, proudu a výkonu v hlavním procesu před odesláním firmware. Nastavení profilu nemění výstup na ON.

`npm run smoke:profiles` spustí dva skryté procesy Electron nad stejným dočasným adresářem. Ověří ukládání a import/export knihovny, SET s mezemi a výstupem OFF, čtení pamětí, restart a zachování zálohy i oblíbených profilů.
