# RidenLink od instalátoru po 1.0

Stabilní firmware je [0.9.0](RELEASE-090.md). Etapy 0.8.3 až 0.9.0 vyšly společně. Původní zadání níže zachycuje i odložené cíle. Instalátor z etapy 0.8.1 je součástí desktopu a čeká na fyzický test na prázdném modulu. Další čísla určují pořadí plánovaných cílů bez závazných termínů. Každou etapu uzavře protokol s verzí sestavení, prostředím, výsledkem a otevřenými body.

ESP zůstává jediným klientem Modbus RTU. Web a API fungují samostatně. Anonymní přístup smí číst. Zápisy procházejí společnou kontrolou oprávnění, aktuálního stavu a výsledku. Po nejasném výsledku se nejprve čte stav. Žádné automatické opakování zápisu ani zapnutí po obnovení spojení.

[Stav vydání a historie měření](ROADMAP.md) · [Instalátor 0.8.1 alpha](https://github.com/MartinDejmal/RidenLink/blob/c33967a/docs/DESKTOP-INSTALLER.md) · [Fyzický test AP](https://github.com/MartinDejmal/RidenLink/issues/1)

<a id="v081"></a>

## 0.8.1 · První instalace z desktopu

Desktop je ve verzi alpha. Instalátor používá vydaný firmware 0.8.0.

Na izolovaném ESP8266EX se 4 MB prázdné flash ověřit ruční vstup do zavaděče, výběr USB–UART, stažení kompatibilního vydání, uložení individuálních hesel a zpětné čtení obou obrazů. Vyzkoušet také přerušené stažení, odmítnutí neprázdné flash a obnovu údajů podle MAC.

**Přejímka**

Po restartu ověřit QR kód, první připojení k AP, chybnou a správnou Wi-Fi, návrat po nedostupné síti, přihlášení a následnou OTA se zachováním údajů. Zápis a první start hodnotit odděleně. Zbývá náhradní modul a ověření aplikace na cílových systémech.

<a id="v082"></a>

## 0.8.2 · Vyhledání přístroje a čas

**Alpha 1** implementuje [vyhledání a čas na ESP](API.md) a [automatizovanou přípravu vydání](RELEASE.md). Lokálně prošlo 25 testů Pythonu, 27 webu a profilů, 53 desktopu, 13 scénářů C++ a zkoušky Electronu včetně restartu profilů a instalátoru. Při zkoušce vydání v oddělené kopii s dočasnou testovací dvojicí klíčů a odpovídajícími testovacími otisky vznikl podepsaný OTA obraz 530 196 B. Tento obraz není určený k nasazení.

### 0.8.2-rc1 · zkouška na RD6006 s UniSoft 1.42.1p

Podepsaný OTA obraz 530 180 B vznikl přes tools/release.py. Před aktualizací z 0.8.0 bylo dvakrát ověřeno OFF a nulové U/I/P. Webová OTA vrátila HTTP 200, změnil se boot_id a nastavení 5 V / 6 A zůstalo zachováno. Ověřena shoda webu se zdroji, přihlášení správce, seznam API klíčů a čtení všech deseti pamětí.

Hodiny ESP přijaly čas z počítače a synchronizaci přes pool.ntp.org. Praha odpovídala UTC+1. Obnoveno UTC a vypnuté NTP. Nastavení je nově uložené, běžící hodiny si do restartu ponechají synchronizovaný čas. Webový test s volbou `--clock` ověřil načtení obou formulářů. Hodiny RD6006 se neměnily.

Výchozí volba síťového adaptéru na Windows nezachytila mDNS odpovědi. Po opravě výběru rozhraní v desktopu proběhla všechna tři živá vyhledání úspěšně. Ruční IP zůstává dostupná.

Při krátkém souběhu s výstupem OFF prošlo 60 volání lokální implementace nástrojů MCP za 120 s. Desktop zapsal 62 vzorků bez mezer. Web zaznamenal 72 úspěšných odpovědí bez neplánovaných chyb a zastaralých odečtů. Při simulovaném odpojení prohlížeče bylo šest požadavků záměrně zablokováno, ovládání se zamklo a spojení se obnovilo bez PUT. Po 255 s od startu bylo evidováno 237 cyklů bez chyb UART, bez restartu HTTP a bez obnovení Wi-Fi. Minimum volné haldy 15 448 B.

### Hodinový souběh 0.8.2-rc1 při OFF · 21. 12. 2026

Na fyzickém RD6006 s UniSoft 1.42.1p běžely současně přihlášený web v Chromu, anonymní desktop v Electronu se záznamem CSV a místní server MCP přes HTTP. Souběh trval 3 600,188 s podle monotónních hodin. Web a desktop začaly před měřeným intervalem a skončily po něm, jejich součty zahrnují i tento přesah.

| Klient | Výsledek |
| --- | --- |
| Web | 1 820 úspěšných odpovědí, žádné chyby ani zastaralé odečty. Přihlášení a M0–M9 ověřeny. |
| Desktop | 1 816 vzorků CSV, žádná mezera, všechny vzorky s nulovým výstupem. |
| MCP | 1 800 z 1 800 volání všech osmi čtecích nástrojů po dvou sekundách. Medián 78 ms, p95 125 ms. Jedno čtení riden_status po 376 s uspělo na druhý pokus za celkem 1 422 ms. Příčina prvního neúspěchu nebyla určena. |

Za 3 600 s provozu ESP přibylo 3 413 měřicích cyklů a 9 650 HTTP požadavků. Žádné chyby UART ani CRC, timeouty UART, restarty HTTP či ESP nebo obnovení Wi-Fi. Minimum volné haldy 14 488 B. Výstup zůstal OFF při nastavení 5 V / 6 A, nejvyšší zaznamenaný výkon 0 W. Test neověřuje spínání ani provoz pod zátěží.

### Zátěž 47 Ω / 50 W · 21. 12. 2026

Na stejném přístroji proběhly čtyři samostatné cykly. Při OFF se nastavil pracovní bod, po jeho kontrole se zapnul výstup. Po každé sérii následovalo OFF, kontrola nulového napětí, proudu a výkonu a obnova 5 V / 6 A. Při zapínání byl součin nastaveného napětí a proudového limitu nejvýše 3,6 W při povolených 10 W. Ochrany zůstaly beze změny.

| Nastavení | Režim | Napětí | Proud | Výkon | Ustálené odečty |
|---|---|---:|---:|---:|---:|
| 5 V / 300 mA | CV | 4,99 V | 106 mA | 0,52 W | 5 |
| 9 V / 300 mA | CV | 8,99 V | 191 mA | 1,71 W | 36 |
| 12 V / 300 mA | CV | 11,98 V | 255 mA | 3,05 W | 5 |
| 5 V / 75 mA | CC | 3,41–3,42 V | 72 mA | 0,24 W | 5 |

Hodnoty hlásí RD6006 přes UART. Přesnost nebyla ověřena externím měřidlem. Během 105 s přibylo 99 cyklů a 230 HTTP požadavků bez nárůstu chyb měření, restartů HTTP nebo obnovení Wi-Fi. ESP evidovalo osm změn výstupu, dvě změny režimu a nejvýše 3,05 W.

Při 9 V proběhl krátký souběh anonymního webu (12 odpovědí bez chyb a zastaralých odečtů), desktopu (12 nenulových vzorků CSV bez mezer) a lokálního nástroje MCP (18 volání riden_measure). Hodinová zkouška výše proběhla při OFF.

Při přípravě testů se jednou uzavřelo spojení během přihlašování bez odpovědi. Po zátěžové zkoušce další přihlášení narazilo na HTTP 429 session_limit. Lokální skripty neodhlašovaly všechny relace. Při automatizaci opakovaně používat jednu relaci a v bloku finally provést odhlášení. [Přístup a limity](ACCESS.md).

### Hodiny panelu

[Referenční příručka UniSoft, str. 77](https://github.com/wildekek/rdtech-firmware-unisoft/blob/main/RD60xx%20Custom%20Firmware%20Reference.pdf) uvádí registry 48–53 v pořadí rok, měsíc, den, hodina, minuta, sekunda. Dosavadní snímky z 1.42.1p tento rozsah neobsahují. Při OFF připravit dvě čtení FC03 od adresy 48 v délce šesti slov s odstupem několika sekund, zkontrolovat rozsahy, posun času a shodu s panelem. Do ověření ponechat zápisy hodin RD6006 vypnuté.

### Restart ESP a návrat na Wi-Fi · 21. 12. 2026

Po ručním restartu zdroje desktop znovu našel RD6006 přes mDNS a přihlášení správce bylo dostupné. Před jednotlivými kroky a po nich byl ověřen výstup OFF.

Po synchronizaci s pool.ntp.org v pásmu Europe/Prague vrátil restart ESP HTTP 202. Nový start s platným odečtem OFF byl ověřen za 6,28 s. Uložený server a pásmo přežily restart, čas se znovu synchronizoval (UTC+1) a seznam API klíčů zůstal shodný. Obnoveno UTC bez NTP.

Při zkoušce připojení k nedostupnému náhodnému SSID se ESP skutečně odpojilo. Klient během čtení odpovědi POST /api/v1/network překročil časový limit 7 s a během odpojení selhalo i odhlášení. Požadavek nebyl opakován. Po návratu hlásilo API stav reverted, jedno obnovení Wi-Fi a žádný restart HTTP. Desktop znovu našel stejný modul na původní IP. Další restart ESP potvrdil stav configured, zachování sítě, jména, adresy a seznamu klíčů, UTC bez NTP a výstup OFF při 5 V / 6 A. Odhlášení vrátilo HTTP 200.

**Pro rc2** prověřit, zda přepnutí sítě v následujícím průchodu smyčkou nepředběhne doručení celé odpovědi 202. Otestovat dokončení odpovědi před odpojením a obnovu klienta při nejasném výsledku bez opakování zápisu. Ověřit i úklid testovacích relací při chybě.

Zkouška návratu z chybné konfigurace nepokrývá výpadek AP ani změnu adresy DHCP. Zbývá též ověřit hodiny fyzického panelu podle postupu výše.

### 0.8.2-rc2 · RD6006 s UniSoft 1.42.1p · 21. 12. 2026

Podepsaný OTA obraz 531 700 B má SHA-256 `c37da19b38e3ac1083e3041acc53ac57f9a28eefdee894ba1c08bc375e2472d6`. Příprava vydání při nesouladu klíče správně skončila před podpisem. S vydavatelským klíčem prošla včetně ověření desktopem. Připraveny lokální balíčky Windows a Linux x64. V obou ověřena verze, web, spustitelný soubor a licenční informace. V Electronu na Windows prošly testy instalátoru a profilů včetně restartu. Linuxový balíček nebyl spuštěn. Lokálně prošlo 29 testů Pythonu, 31 webu a profilů, 55 offline testů desktopu, samostatný test skutečného vydání 0.8.0, hostové testy OTA, sítě a hodin a sedm testů Modbus.

Před OTA se změnil nastavený proud ze 6 A na 0,5 A. Kontrola zastavila první pokus před zápisem. Po potvrzení nového stavu byl výstup vypnut, dvakrát ověřeny nulové hodnoty a proveden jediný upload (HTTP 200). Po restartu zůstalo OFF, 5 V / 0,5 A, UTC bez NTP a shodný seznam API klíčů. Ověřeno čtení všech deseti pamětí.

Při testu nedostupné sítě přišlo celé HTTP 202 za 171 ms. Za 43,98 s od požadavku mělo ESP opět funkční API, stav reverted, původní SSID, IP a hostname. Po 17 nedostupných sondách bylo evidováno jedno obnovení Wi-Fi, identifikátor startu se nezměnil. Vyhledání přes mDNS i odhlášení původní relace prošly. Jde o jeden fyzický test přechodu na nedostupnou síť.

Hodiny panelu vrátily přes FC03 48/6 datum 3. 1. 2020 a časy 12:29:58 a 12:30:02. Obsluha potvrdila shodu data i času s panelem. Kalendář zdroje neodpovídá skutečnému datu. Hodiny nebyly přenastaveny. Anonymní požadavek vrátil 401, chybný CSRF 403, nadbytečné pole 400 a zapnutý výstup 409.

Pět přihlášení v řadě včetně dvou záměrných výjimek skončilo ověřeným odhlášením. Limit čtyř souběžných relací zůstává stejný. Pokud se ztratí odpověď ještě před přijetím cookie, klient nemá jak tuto relaci odhlásit.

Po návratu na ON při 5 V / 0,5 A do 47 Ω / 50 W byl odečet 4,99 V, 106 mA a 0,52 W v CV. Souběh přihlášeného webu, desktopu a místního serveru MCP trval 180,172 s. MCP zvládlo 90 z 90 volání osmi čtecích nástrojů bez opakování, medián 94 ms, p95 141 ms. Web včetně přesahu zaznamenal 120 odpovědí bez chyb a zastaralých odečtů, desktop 109 nenulových vzorků CSV bez mezer. Ve společném intervalu přibylo 171 cyklů a 482 HTTP požadavků bez chyb UART, restartů nebo obnovení Wi-Fi. Počítadlo mezer ESP již před souběhem ukazovalo jednu mezeru a nezvýšilo se. Minimum volné haldy 15 832 B. Maximum výkonu 0,52 W.

Před stabilním vydáním zopakovat hodinový souběh na rc2, ověřit výpadek AP, změnu DHCP, dva přístroje, síť bez multicastu, nedostupný NTP a přechod letního času. První instalace a konfigurační AP na prázdném modulu zůstávají samostatným bodem. Electron při testech hlásil zastaralé synchronní metody safeStorage. Přechod na asynchronní rozhraní ověřit při údržbě desktopu.

### Půlhodinový souběh pod zátěží · 0.8.2-rc2 · 21. 12. 2026

Na RD6006 s UniSoft 1.42.1p běžely od 21:47:29 do 22:17:30 současně přihlášený web v Chromu, desktop v Electronu se záznamem CSV a místní server MCP přes HTTP. Společný interval trval podle monotónních hodin 1 800,234 s. Délka byla na žádost zkrácena z plánované hodiny na 30 minut. Web a desktop začaly před společným intervalem a skončily po něm. Jejich součty zahrnují i tento přesah.

Výstup zůstal ON v CV při 5 V / 0,5 A do TR646 47 Ω / 50 W. Kontrolní odečty ze zdroje ukázaly 4,99 V, 105–106 mA a 0,52 W. Maximum podle statistik ESP bylo 0,52 W při povolených 10 W. Za společný interval přibylo 0,2601 Wh a 52,86 mAh. Nastavení ani výstup se neměnily.

- Web zaznamenal 925 úspěšných odpovědí, žádné chyby ani zastaralé odečty. Ověřeno přihlášení, paměti M0–M9 a načtení nastavení sítě a hodin.
- Desktop uložil 916 nenulových vzorků CSV bez mezer.
- MCP dokončilo 900 z 900 volání osmi čtecích nástrojů po dvou sekundách. Medián byl 94 ms, p95 141 ms. Z 902 pokusů o čtení byla dvě opakování. Po 664 s uspěl riden_status na druhý pokus za celkem 1 406 ms a po 684 s riden_statistics za 281 ms. Příčina prvních neúspěšných pokusů není z protokolu určitelná.

Ve společném intervalu ESP zaznamenalo 1 707 cyklů a 4 526 HTTP požadavků. Žádné chyby UART ani CRC, timeouty UART, restarty ESP či HTTP nebo obnovení Wi-Fi. Počítadlo mezer ESP zůstalo na výchozí hodnotě 1. Minimum volné haldy kleslo z 15 832 na 13 840 B. V dalším testu sledovat vývoj volné paměti a zaznamenávat příčiny opakovaných čtení MCP. Zbývají samostatné zkoušky sítě a času.

### 0.8.2-rc2 · DHCP, Wi-Fi a nedostupný NTP · 21. 12. 2026

Před restartem ESP byl výstup vypnutý a dvakrát ověřený s nulovými U/I/P. Po změně pevné rezervace DHCP a restartu ESP (HTTP 202) našel desktop přes mDNS novou IPv4 bez ručního zadání cílové adresy. Ověřena shoda MAC, modelu RD6006, verze, seznamu API klíčů a ochran i funkční přihlášení správce. Krátce po startu byl zaznamenán jeden timeout UART registru 525. Nastal před deasociací.

Při jednorázovém Reconnect klienta v UniFi vypršely dvě HTTP sondy. Mezi úspěšnými odpověďmi uplynulo 6,86 s, což ohraničuje pozorovanou nedostupnost. Počítadlo obnovení Wi-Fi vzrostlo z 0 na 1, pořadí měření ze 100 na 107. Identifikátor startu ESP se nezměnil, nedošlo k restartu HTTP ani k nárůstu mezer nebo chyb měření. Výstup zůstal OFF. Desktop znovu našel přístroj přes mDNS. Test pokryl ztrátu asociace klienta, nikoli odstávku celého AP.

Při nastavení nedostupného serveru 192.0.2.1 (TEST-NET-1) před první synchronizací vracel modul po 90 s stále waiting, zdroj uptime a neznámé UTC, místní čas i stáří synchronizace. Web ukázal čekání a při 22 úspěšných odpovědích nezaznamenal chyby ani zastaralá data. Po změně serveru na pool.ntp.org byla synchronizace ověřena za 2,08 s.

Po návratu k nedostupnému serveru po dobu 45 s zůstal stav waiting a čas pokračoval od poslední synchronizace. Její stáří narostlo ze 2 na 47 s. Celá zkouška NTP zabrala 142 s a přibylo 136 měřicích cyklů bez nových chyb či restartů. Dvouhodinová hranice stale a přechody letního času pro Prahu prošly v hostové simulaci. Na ESP se dvouhodinové čekání neprovádělo.

Po obnovení UTC bez NTP a dalším restartu se potvrdila nová adresa, původní konfigurace, zdroj času uptime a neznámé UTC. Po tomto startu se vyskytl jeden timeout registru 527. Před stabilním vydáním prověřit časování prvních dotazů UART po restartu. Obnoveno ON při 5 V / 0,5 A do 47 Ω. Odezva 4,99 V, 105–106 mA, 0,52 W v CV. Na nové adrese prošlo čtení MCP a desktop uložil 12 nenulových vzorků CSV bez mezer.

### 0.8.2-rc3 · časování UART a příprava 0.8.2 · 21. 12. 2026

Na RD6006 s UniSoft 1.42.1p a UART 115200/001 byla při vypnutém výstupu porovnána opakovaná softwarová restartování ESP. Samotný zdroj zůstal pod napětím.

- rc2 při každém ze tří restartů zaznamenala právě jeden timeout. Dvakrát šlo o registr 525 a jednou o 527. Nejdelší cyklus trval 920–921 ms.
- rc3 po podepsané OTA i při šesti dalších restartech zaznamenala nulu chyb. Při šesti restartech měřila před zahájením dotazování vždy prodlevu 884 ms. První spuštění polleru nastalo za 4 175–4 176 ms. V kontrolních odečtech po 7–9 s měly cykly 51–61 ms. Samostatně po OTA začal poller až za 7 556 ms.
- Výsledky odpovídají prodlevě hlavní smyčky v době prvního čtení. Konkrétní původ prodlevy uvnitř ESP nebyl izolován. Nejde o důkaz vady konkrétního registru. Studený start celé sestavy nebyl v této sérii ověřen.

První čtení nyní počká na 250 ms bez mezery přes 50 ms a nezačne před 3 250 ms. Po 5 s od startu se na ustálení dále nečeká. Nevyžaduje se funkční Wi-Fi. Timeout rámce 250 ms, počítání chyb, limity a ochrany zůstaly beze změny. Diagnostiku popisuje API.

Po obnovení ON při 5 V / 0,5 A do 47 Ω proběhl na rc3 souběh po dobu 180,188 s. Web měl 120 odpovědí bez chyb a zastaralých odečtů, desktop 109 vzorků CSV bez mezer včetně přesahu, MCP 90/90 volání bez opakování. Přibylo 170 cyklů a 365 HTTP požadavků bez chyb UART, restartů a obnovení Wi-Fi. Maximum 0,52 W při limitu testu 10 W. Aktuální režim CV a odečet 4,99 V / 106 mA.

Pro stabilní 0.8.2 vznikly podepsaný OTA obraz a odpovídající tovární obraz, manifest, veřejný klíč, příručka a archivy pro Windows a Linux x64. Rozbalené aplikace prošly testem dema, deseti pamětí a profilů ve Windows a v Linuxu přes WSL. Původní archiv z Windows neuchoval spustitelné příznaky Linuxu. Do ověřené sady byl zařazen nově zabalený archiv se správnými právy. Ověřen podpis OTA, shoda továrních dat a součty všech sedmi příloh.

Příprava proběhla bez vydání tagu nebo zveřejnění příloh. Fyzicky testována rc3, finální obraz 0.8.2 ještě nebyl nahrán. Před publikací ověřit finální OTA, první odečty a přístup po restartu. Fyzický test instalátoru a AP na prázdném modulu zůstává v backlogu.

[Poznámky k vydání](RELEASE-082.md) · [Kontrolní součty vydání](SHA256SUMS-082.txt)

### Stabilní 0.8.2 · finální přejímka · 21. 12. 2026

Na RD6006 s UniSoft 1.42.1p a UART 115200/001 byla ověřena aktualizace z 0.8.2-rc3. Před přenosem prošla kontrola podpisu a kontrolních součtů. Po vypnutí výstupu a dvojím ověření OFF a nulových hodnot přijal modul podepsaný OTA obraz 531 876 B (HTTP 200). Nový start potvrdil verzi 0.8.2 a OFF při 5 V / 0,5 A.

Po OTA a třech dalších softwarových restartech ESP nebyla zaznamenána žádná chyba UART. První spuštění polleru po dalších restartech nastalo za 4 176, 3 250 a 4 176 ms. Ověřeno vyhledání přes mDNS, přihlášení správce, seznam API klíčů, shoda M0–M9 a ochran a zachování UTC s vypnutým NTP. Dva odečty hodin panelu při OFF se lišily o dvě sekundy. Při ON diagnostika správně vrátila HTTP 409.

Po obnovení ON do TR646 47 Ω / 50 W byl v CV naměřen odběr 105–106 mA při 4,99 V. Maximum bylo 0,52 W při povolených 10 W. Společný interval trval 180,156 s. Web a desktop zahrnují krátký přesah před intervalem i po něm.

- Web měl 120 odpovědí bez chyb a zastaralých odečtů. Desktop zapsal 109 nenulových vzorků CSV bez mezer.
- MCP dokončilo 90 z 90 volání osmi čtecích nástrojů bez opakování. Medián 93 ms, maximum 187 ms.
- ESP zaznamenalo 170 cyklů a 366 HTTP požadavků bez nových chyb UART, restartů a obnovení Wi-Fi. Minimum volné haldy 17 768 B.

Při vydání prošlo 56 testů desktopu, 31 webu a profilů, 30 MCP, 29 dalších testů Pythonu a hostové kontroly OTA, sítě, hodin a Modbusu. Fyzická přejímka první instalace a konfiguračního AP na prázdném modulu a studený start celé sestavy zůstávají otevřené.

[Vydání v0.8.2](https://github.com/MartinDejmal/RidenLink/releases/tag/v0.8.2) · [Příručka](RidenLink-0.8.2-cs.pdf) · [Kontrolní součty](SHA256SUMS-082.txt)

### Původní zadání 0.8.2

Uživatel najde zdroj v desktopu i bez znalosti IP adresy.

Na ESP navázat na mDNS používané ArduinoOTA. Zveřejnit _http._tcp a _ridenlink._tcp s modelem, verzí API a funkcemi. V desktopu zachovat ruční IP, rozlišit shodná jména a ověřit identitu přes API. Přidat volitelný NTP server, časové pásmo a synchronizaci z PC. U časových značek rozlišit UTC, dobu od startu a neověřený čas.

**Přejímka**

Prověřit změnu DHCP, dva přístroje, síť bez multicastu, výpadek NTP a přechod letního času. Délku měření dál počítat z monotónních hodin. Zápis hodin RD6006 povolit až po ověření registrů UniSoftu a zpětném přečtení na panelu.

<a id="v083"></a>

## 0.8.3 · Nastavení přístroje, paměti a ochrany

Zpřístupnit ověřené funkce panelu přes společné API pro web a desktop.

Nejprve ověřit registry jasu, zvuku, jazyka a loga. Potom přidat JSON zálohu, porovnání, kopírování a obnovu M1–M9. M0 ponechat jako aktuální stav. Samostatně ověřit OVP a OCP, OPP jen při doložené podpoře. Před vyvoláním paměti prověřit, zda nemůže spustit výstup. Kalibraci nezapisovat, změnu automatického zapnutí ponechat mimo běžné profily.

**Přejímka**

Při OFF zálohovat původní hodnoty, změnit jednu položku, ověřit panel i API, obnovit a porovnat všechny paměti. Testovat i nepovolený zápis, zásah na panelu, částečný přenos a nejasný výsledek. Změnu prahu a skutečné vybavení ochrany evidovat zvlášť. Nezabudovat limity konkrétního adaptéru.

<a id="v084"></a>

## 0.8.4 · Rychlost měření a diagnostika

Změřit dosažitelnou frekvenci úplných platných vzorků na současných 115200 Bd.

Oddělit rychlou skupinu U/I/P a CV/CC od nastavení, teplot, ochran a pamětí. Experimentální cíle jsou 5–10 Hz pro výstup, 2 Hz pro nastavení a 1 Hz pro pomalé veličiny. Před řízením vyžádat čerstvé ochrany. U každé skupiny evidovat čas a platnost. Přidat statistiky klientů, fronty, timeoutů, chyb UART, volné paměti a největšího volného bloku.

**Přejímka**

Srovnat výchozí a nový režim při OFF, CV a CC se stejnou zátěží klientů. Po dobu alespoň hodiny sledovat mezery, latenci p95, přesnost integrace Wh/Ah a odezvu ovládání. Při nestabilitě snížit frekvenci. Změnu baudrate řešit až podle výsledků.

<a id="v090"></a>

## 0.9.0 · Laboratorní protokoly

Připojit nástroje třetích stran bez dalšího klienta na UART.

Začít volitelným čtecím SCPI na TCP 5025. Pokrýt *IDN?, MEAS:VOLT?, MEAS:CURR?, MEAS:POW?, VOLT?, CURR?, OUTP?, OUTP:MODE? a frontu chyb. Poté přidat čtecí Modbus TCP na 502 s výslovným seznamem registrů, jednotek a měřítek. Obě služby mají používat poslední platná data a hlásit jejich zastarání. Omezit počet klientů a délku příkazů. VXI-11 posoudit až po změření rezerv ESP.

**Přejímka**

Ověřit PyVISA přes SOCKET, druhého klienta Modbus TCP, neúplné rámce, dlouhá spojení a souběh s HTTP, desktopem a MCP. Odmítnuté zápisy nesmějí změnit stav zdroje. Před vydáním ověřit profil instalátoru pro novou řadu, protože alpha připouští pouze 0.8.x. Síťové zápisy vyžadují zvláštní návrh ověření identity a stejných kontrol jako REST.

<a id="v091"></a>

## 0.9.1 · Modelové profily RD60xx

Oddělit vlastnosti modelu od přenosu a společného API.

Popsat identifikaci modelu, variantu firmwaru, mapu registrů, přesnost, proudové rozsahy, podporované ochrany a oprávnění jednotlivých operací. RD6006 s UniSoftem ponechat jako referenci. Kandidáty jsou RD6012, RD6018, RD6024, RD6030 a varianty P podle dostupnosti podkladů.

**Přejímka**

Pro každý profil porovnat referenční rámce s displejem včetně krajních hodnot a přepnutí rozsahu. Zveřejnit matici ověřených kombinací. Neznámé zařízení omezit na identifikaci, neověřené profily nejvýše na experimentální čtení. Zápisy povolovat podle fyzických testů konkrétní kombinace.

<a id="v0100"></a>

## 0.10.0 · Společné pracoviště RidenLink a OwonLink

Přesun původního plánu 0.9.0. Desktop zobrazí RD6006 a OWON XDM2041 vedle sebe.

Přidat adaptéry obou API, společný model veličin, rozložení panelů, grafy, statistiky a záznamy s poznámkami. Párovat pouze srovnatelné hodnoty s uvedením časového rozdílu. Zachovat samostatný chod ESP a čtecí MCP na nezávislém serveru. Sekvence zatím jen simulovat.

**Přejímka**

Porovnat údaje s oběma panely, odpojit jednotlivé přístroje a ověřit pokračování druhého záznamu. Po otevření relace a exportu CSV musí zůstat původní časy, mezery i změny nastavení. Ověřit klienty na Windows, Linuxu a macOS.

<a id="v100"></a>

## 1.0.0 · Stabilní vydání a přejímka

Vydat doloženou kombinaci firmwaru, webu, desktopu, API a MCP.

Zmrazit veřejná rozhraní a matici kompatibility. Ověřit čistou instalaci, aktualizaci z podporovaných verzí, uchování nastavení a servisní obnovu. Připravit automatizované sestavení, kontrolu artefaktů, distribuční balíčky, aktualizovanou PDF příručku a přehled známých omezení.

**Přejímka**

Alespoň 24 hodin nepřetržitého souběhu na kandidátovi. Samostatně ověřit výpadky Wi-Fi a UART, návrat klientů, ruční obsluhu, ochrany a neúplné aktualizace. Zapsat mezery, restarty, chyby a konečný stav. Nevydávat při nevysvětlené změně výstupu, ztrátě přístupů nebo neověřené obnově.

## Návaznosti a podklady

- [Společné pracoviště 0.10.0](PLAN-090.md) zachovává původní rozdělení práce a návrh ověření. Název souboru zůstal kvůli existujícím odkazům.
- Inspirací pro síťové protokoly a další modely je [riden-dongle](https://github.com/morgendagen/riden-dongle/tree/1ebbc768e0303b2bde5258b3f47f7cde4a374b1c). Jeho výkon a pokrytí modelů nelze přenést na naši sestavu bez měření. Referencí zůstává [vlastní mapa registrů](../firmware/lib/RidenModbus/README.md).
- [Řízení zdroje](API.md) a [oprávnění](ACCESS.md) platí i při rozšíření počtu klientů.

<a id="distribuce"></a>

## Automatizace vydávání · souběžně s 0.8.2

Podpisy zůstávají součástí 0.8.0. Současný ESP kontroluje autenticitu aktualizace, publikační nástroje porovnávají oba obrazy a Desktop 0.8.1 ověřuje tovární soubor proti podepsanému OTA. Změna formátu by zasáhla již instalovaná zařízení i nové instalace. Schváleno je zachování podpisů a automatizace přípravy vydání jedním příkazem. Stávající formát OTA i důvěryhodný klíč zůstávají zachovány.

1. Zkontrolovat verzi, závislosti a testy před sestavením. Oddělit běžné ověřování od úkonů s privátním klíčem vydavatele.
2. Sestavit distribuční profil, podepsat, ověřit veřejným klíčem a porovnat oba obrazy. Vytvořit manifest a kontrolní součty v novém adresáři bez hesel, klíčů či instalačních záznamů.
3. Prověřit kompatibilitu desktopu a připravit podklady pro GitHub Release. Publikaci a nasazení oddělit od lokální přípravy.
4. Přejímka zahrne neplatný podpis, nesprávnou verzi, neúspěšný test i pokus přepsat existující vydání. Při chybě nesmí vzniknout publikovatelná sada.

### Rizika případné změny formátu

| Oblast | Dopad změny |
| --- | --- |
| [Sestavení](../tools/build.py) a [balení](../tools/package_firmware.py) | Formát obrazu, podpisová metadata manifestu, kontrola shody factory a OTA, testy vydání. |
| [Webová OTA](../firmware/src/WebOta.cpp) a [servisní OTA](../firmware/src/OtaService.cpp) | Obě cesty používají ověřování v ESP. Nepodepsaný OTA soubor současná instalace nepřijme. Ověření cílové konfigurace je další samostatná kontrola. |
| [Nasazení](../tools/deploy.py) a [desktop](https://github.com/MartinDejmal/RidenLink/blob/c33967a/desktop/releases.cjs) | Starší klienti očekávají stávající formát. Prověřit výběr vydání, offline mezipaměť, odmítnutí poškozeného obrazu a návrat na ověřenou verzi. |
| Provoz a podpora | Přihlášení správce ověřuje uživatele. Podpis ověřuje vydavatele obrazu. Kontrolní součet ze stejného zdroje sám původ nedokládá. |

Viz [instalace a obnova](INSTALL-080.md) a [dokumentace OTA ESP8266](https://arduino-esp8266.readthedocs.io/en/3.1.2/ota_updates/readme.html).
