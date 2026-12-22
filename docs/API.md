# RidenLink · rozhraní ESP

## 0.9.0 · řízení a měření

V plné UART sestavě může správce nebo zapisující klíč při OFF upravit jednotlivé paměti M1–M9 a aktivní prahy ochran. [Pole a kontrola předchozí hodnoty](QA-083.md). Nastavení panelu a RTC jsou v tomto vydání pouze pro čtení. Zápisy na tyto dvě cesty jsou blokované.

Měření U/I/P má vlastní sekvenci. [Rychlosti a časování](QA-084.md) · [Nastavení protokolů, diagnostika a mapa registrů](PROTOCOLS.md)

## 0.8.2 · vyhledávání a čas

Po zahájení ArduinoOTA přidá ESP do mDNS služby `_http._tcp` a `_ridenlink._tcp` na portu 80. TXT pro RidenLink obsahuje `api=1`, `model=RD6006` a `version`. Desktop ověřuje privátní adresu odesílatele anonymním GET na `/api/v1/system`. Porovnává hostname, IP a verzi, ověřuje zdroj UART, kód modelu 60062, formát MAC a přítomnost boot_id. Jde o výběr zařízení v důvěryhodné LAN bez ověření vlastníka pomocí certifikátu. Pro starší firmware a sítě bez multicastu zůstává ruční IP.

Hodiny ESP se spravují v prohlížeči v nastavení přístroje po přihlášení správce. Zápis vyžaduje platný Origin, CSRF a ověřené OFF jako změna sítě. NTP je po čisté instalaci vypnuté. Přenos času není autentizovaný. Nepoužívá se pro řízení zdroje, délku měření ani expiraci relací.

| Požadavek | Význam |
| --- | --- |
| GET `/api/v1/clock` | Vrací server, pásmo, zdroj času `uptime`, `pc` či `ntp`, unixové sekundy UTC a místní čas včetně posunu. Před synchronizací jsou `utc`, `local` a `syncAgeSeconds` null. |
| POST `/api/v1/clock` s `{"ntpServer":"pool.ntp.org","timeZone":"Europe/Prague"}` | Uloží dvojici do síťového svazku. Pásmo může být i `UTC`. Prázdný server vypne NTP. Jméno serveru může mít až 127 ASCII znaků. |
| POST `/api/v1/clock` s `{"utc":1792890000}` | Jednorázově nastaví čas ESP z počítače v rozsahu let 2000 až 2099. Nastavení může přepsat další synchronizace. |

Stav `ntpStatus` nabývá hodnot `disabled`, `waiting`, `synchronized` nebo po dvou hodinách bez obnovení `stale`. Uložení konfigurace potvrzuje `configPersistent`. Samotný čas se do flash nezapisuje. Hodiny panelu RD6006 nejsou touto verzí měněny.

### Diagnostika hodin RD6006 od 0.8.2-rc2

Přihlášený správce odešle `POST /api/v1/clock/panel` s tělem `{}`, platným Origin a CSRF. Požadavek vyvolá samostatné čtení UART. Použijte ho při vypnutém výstupu, mimo probíhající aktualizaci nebo změnu sítě. Nikdy nezadávejte číslo registru. Příklad skutečné odpovědi při HTTP 200 je níže.

```json
{"year":2020,"month":1,"day":3,"hour":12,"minute":30,"second":2}
```

Jde o hodnoty z hodin panelu bez informace o pásmu. Mohou být platné a přitom nesprávně nastavené. Neovlivňují synchronizaci ESP. Čtení je omezené na podporovaný fyzický RD6006 s UniSoft 1.42.1p, protokol 8, blok FC03 od 48 v délce šesti slov. Zápis hodin není dostupný.

| HTTP | Význam |
|---|---|
| 400 | Neplatné tělo nebo nadbytečné parametry |
| 401 / 403 | Chybí přihlášení správce, platný Origin nebo CSRF |
| 409 | Nepodařilo se potvrdit OFF a nulové hodnoty bez aktivní ochrany |
| 502 | Selhalo čtení, kontrola rámce nebo ověření kalendáře |
| 503 | Nedostupný fyzický přístroj nebo nepodporovaná mapa |

## Základní rozhraní od 0.8.0

Veřejné GET včetně webu používají HTTP bez přihlášení. [Přístup](ACCESS.md) popisuje relace a klíče. Klient s oprávněním write načte z `GET /api/v1/status` objekt `control`. Před každou operací převezme aktuální `epoch`, `revision` a `request_id`. Tělo je JSON s těmito třemi poli, `confirm: true` a následujícími údaji.

| PUT pod /api/v1/ | action | Další pole |
|---|---|---|
| setpoint | set | voltage_mv, current_ma jako celá čísla při OFF |
| output | on | stejné voltage_mv, current_ma po ověřeném set pod stejnou identitou |
| output | off | žádná |
| output | reconcile | žádná, kontrola stavu po nejistém výsledku |

Akce jsou samostatné. Při ztrátě odpovědi čti stav a ověř výsledek, neopakuj příkaz naslepo. Přístup k auditu má pouze správce. Ochrany se pouze čtou.

## Správa ESP od 0.8.0

`GET /api/v1/system` nově uvádí boot_id, hostname, ip, mac a installation_saved. Veřejný `GET /api/v1/ota` vrací ready, busy a max_size. Pro webové nahrání je navíc potřeba uložený instalační záznam a funkční konfigurace sítě.

Následující cesty vyžadují relaci správce. POST musí obsahovat odpovídající Origin a X-CSRF-Token. Webové řízení správy vyžaduje u fyzické sestavy ověřený vypnutý výstup s nulovým U/I/P a bez aktivní ochrany, kromě čtení konfigurace.

| Metoda a cesta | Chování |
|---|---|
| GET /api/v1/network | SSID, hostname, IP, maska, brána, MAC a stav. Bez hesla. |
| GET /api/v1/networks | 202 při vyhledávání, poté 200 s polem networks, až 16 položek ssid/rssi. |
| POST /api/v1/network | JSON s řetězci ssid, password a hostname. Prázdné heslo zachová původní jen pro stejnou síť. 202 značí přijetí ke zkoušce. |
| POST /api/v1/restart | JSON s jediným polem confirm nastaveným na true. 202 před restartem. |
| POST /api/v1/ota | Multipart s jediným souborem firmware a délkou přenosu. 200 po kontrole podpisu. Po restartu ověřit nové boot_id, verzi a čerstvá data UART. |

Od 0.8.2-rc2 čeká ESP po odeslání 202 na potvrzení přenosu nejvýše sekundu a změnu sítě odloží o další sekundu. Přijetí požadavku ještě nepotvrzuje uložení sítě. Po návratu spojení čtěte jako správce GET /api/v1/network a ověřte jméno sítě i stav. Při reverted se obnovila původní konfigurace, storage_error značí chybu úložiště. Při nejasném výsledku web blokuje další ovládání do načtení stavu.

Viz [instalace a obnova](INSTALL-080.md). Při výpadku odpovědi se POST automaticky neopakuje.

## Paměti a profily od 0.7.0

Veřejné `GET /api/v1/memories` vrací pole `memories`, `GET /api/v1/memories/{id}` objekt `memory` pro jednu číslici 0–9. Vedle `source` a `valid` dostanete v každé položce `id`, `voltage_mv`, `current_ma`, `ovp_mv`, `ocp_ma`, `opp_mw` jako celá čísla. M0 je aktuální nastavení. [Paměti](MEMORIES.md) lze číst při `memory_read`, zatímco `memory` a `memory_write` zůstávají false.

Při `profile_set` lze do požadavku na setpoint přidat [meze zátěže](PROFILE-CONTROL.md) v objektu `load`. Výstup musí být OFF. Tato operace nemění ochrany ani předvolby M1–M9.

### První čtení po restartu od 0.8.2-rc3

GET `/api/v1/system` uvádí `poll_start_ms` (čas prvního spuštění Modbus polleru od startu ESP, do té doby 0) a `poll_start_max_gap_ms` (nejdelší mezera mezi kontrolami před tímto spuštěním). Druhá hodnota nezahrnuje dobu před první kontrolou. Obě jsou v milisekundách. Dokud není platný vzorek, čekejte na `valid: true`.

První čtení začne nejdříve ve 3 250 ms a po 250 ms bez mezery delší než 50 ms. Od 5 000 ms se při nejbližší příležitosti pokračuje i bez ustálení. Inicializace ESP či údržba mohou první příležitost posunout. Start nezávisí na přidělení IP. Po prvním spuštění se podmínka znovu neuplatňuje. Časový limit jednotlivých rámců zůstává 250 ms.

## Spojení HTTP od verze 0.6.0

Vestavěný web čte každé dvě sekundy `GET /api/v1/status?panel=1`. Dostane běžný stav a navíc objekt `session` se stejnými oprávněními jako při samostatném čtení `/api/v1/auth/session`. Odpověď správce může obsahovat CSRF token. Neukládejte ji do historie měření ani do logů. Samostatný stav bez parametru zůstává beze změny. Desktop používá původní dvě cesty.

Při chybě přenosu před přijetím odpovědi web zablokuje ovládání a zkusí ještě jednou načíst panel po 120 ms. Oba pokusy sdílejí časový limit 1,9 s. Po vypršení limitu, chybovém kódu HTTP nebo neplatném JSON pokračuje až další pravidelná aktualizace. Změny oprávnění a zápisy se takto neopakují.

V `GET /api/v1/system` udává `http_requests` počet požadavků zachycených při zpracování prvního řádku, `http_max_ms` nejdelší dobu jednoho volání obsluhy HTTP a `http_restarts` počet obnov HTTP při čekajících datech bez pokroku po dobu alespoň 12 s. Kontrola probíhá mezi voláními obsluhy. Neřeší uváznutí uvnitř obsluhy nebo vyčerpání spojení bez dat ve frontě. Neprovádí restart ESP ani žádnou operaci na výstupu.

ESP obsluhuje vždy jedno spojení. Od rc4 výslovně odpovídá `Connection: close` i na žádost o keep-alive. Každý dotaz používá vlastní spojení. Cookie relace je na TCP spojení nezávislá. Po nejasném výsledku PUT znovu načtěte stav a příkaz automaticky neopakujte.

Test `python tests/http_session.py <IPv4> 150` provádí jen GET na ověřený RD6006. Tři klienti čtou ve dvousekundových intervalech. Jeden se pokusí využít předchozí spojení, pokud HTTP odpověď dovolí jeho zachování. Dva ostatní vždy žádají o uzavření. Nástroj nepoužívá automatické opakování. Po dvou chybách jednoho klienta za sebou zastaví všechny tři. Od rc4 očekává všechny platné odpovědi bez opětovného použití spojení, rostoucí pořadí vzorku a čas provozu bez nových chyb UART či obnov Wi-Fi.

## Starší rozhraní 0.5.0 až 0.6.0-rc1

Změny pro rc2 popisuje [zadání HTTP a API klíčů](RC2.md). Následující pravidla platí do rc1 včetně.

Web a tabulka čtecích cest používají GET, HTTP Basic a Cache-Control no-store. HTTP provoz patří jen do důvěryhodné lokální sítě. Klienti čtou sdílený stav v RAM. Dotaz nespouští čtení UART. Žádná cesta na ESP neovládá výstup.

Od 0.5.0 vrací GET `/api/v1/capabilities` na ESP příznak `read_only: true`, kapacitu historie a podporu statistik a diagnostiky. Nastavení, výstup a paměti mají hodnotu false. PUT na `/api/v1/setpoint` a `/api/v1/output` vrátí bez přihlášení 401 a s přihlášením 403 control_disabled. Funkční zápisové API je dostupné výhradně v [lokálním modelu](../simulator/README.md). Starší 0.4.0 nemá capabilities a zůstává čtecí.

## Čtecí cesty společné pro 0.5.0 až rc3

Od rc2 je telemetrie veřejná. V rc3 vrací také `GET /api/v1/capabilities` dostupné funkce. Pro příkazy vždy použij aktuální `control` ze statusu.

| Cesta pod /api/v1/ | Obsah |
|---|---|
| status | Verze ESP, uptime, paměť, Wi-Fi, OTA, čítače a poslední měření. Zachovává formát 0.1.3. |
| measurement | Identifikace přístroje, stav čtení a objekt measurement bez údajů o ESP. |
| protection | Kód protection a objekt limits z posledního úplného vzorku. Mapa 8 poskytuje ovp_v, ocp_a, opp_w, uvp_v, ucp_a, orp_raw a ucpt_raw. Mapa 7 vrací limits jako null. |
| history | Nejvýše 60 úplných vzorků od nejstaršího, každý s age_ms, voltage_v, current_a a power_w. Přenos po blocích HTTP/1.1. |
| statistics | Souhrn od restartu ESP, nezávislý na kapacitě historie a otevření webu. |
| system | Status rozšířený o příčinu restartu, fragmentaci a největší blok haldy, obnovení Wi-Fi, UART, délky cyklů, úspěšnost a chyby. |

## Platnost

Pole source nabývá uart, simulator nebo disabled. Pro aktuální měření a ochrany požadovat valid rovno true. Při chybě nebo stáří alespoň 3000 ms zůstává dřívější vzorek dostupný jako neplatný. Před prvním vzorkem je age_ms i měření null. Nový vzorek poznáme podle sequence. Hodnota external_temperature_c je údaj registru 528 u mapy 8 v rozsahu −10 až 100 °C, jinak null. Přítomnost sondy nelze z hodnoty potvrdit.

## Statistika

samples počítá úplné vzorky. Kanály voltage_v, current_a a power_w obsahují min, max a časově vážený avg. Bez vzorků jsou všechny tři hodnoty null. Průměr vyžaduje alespoň jeden souvislý interval. energy_wh a charge_ah vycházejí z lichoběžníkové integrace měřených hodnot. covered_ms uvádí pokrytou dobu. output_ms používá stav na začátku intervalu. output_changes a mode_changes počítají pozorované přechody. Chyba nebo odstup nad 3000 ms přeruší integraci a zvýší gaps jednou za výpadek. Nový vzorek začíná další úsek.

## Diagnostika

poll_error popisuje aktuální stav, last_error poslední selhání i po zotavení. Nula znamená bez chyby. Pole error_counts obsahuje postupně počty pro kódy 1 až 9 v pořadí timeout, adresa, funkce, délka, CRC, výjimka, přenos, neplatná data a nepodporované zařízení. last_error_age_ms je před první chybou null. success_pct vyjadřuje podíl úspěšných dokončených cyklů v procentech.

## Ověření

Na PC spustit v kořeni repozitáře s g++ nebo v prostředí MSVC.

```text
python tests/api/test_api.py
python tests/test_release.py
python -m unittest discover -s mcp
node --test tests/web/panel.test.cjs
```

Nativní sady CMake jsou v tests/modbus a tests/telemetry. Test API volá skutečné obsluhy cest nad simulátorem s náhradami rozhraní Arduino a HTTP.

Na osazeném RD6006 s mapou 8 po restartu ESP a s výstupem vypnutým od startu spustit `python tests/installed_idle.py <IP_ESP> 0.5.0` ze stejné revize webu. Test pouze čte. Čeká na 60 vzorků, kontroluje HTTP 401, obsah webu, API včetně capabilities, statistiky a šest lokálních funkcí MCP.

Při nasazení 0.4.0 prošel také souběh dvou klientů s 24 požadavky na klienta během 24 sekund. Limity souhlasily s dřívějším odečtem přes USB. Registr 528 vracel 36 až 37 °C. Připojení sondy zbývá potvrdit. Pro návrat je uložen podepsaný obraz 0.1.3.

### Test pod zátěží

Po startu s nulovými odečty a alespoň 60 vzorky v historii provést na panelu jedno zapnutí do známé zátěže v režimu CV. Spustit do 30 sekund od zapnutí v kořeni projektu. Nechat běžet přibližně 95 sekund. Příkazy na zdroji nic nenastavují.

```text
python tests/loaded_session.py --capture <IP_ESP>
python tests/loaded_session.py
node tests/web/replay_load.cjs
```

První příkaz pořídí místní záznam local/load040-series.json a po úspěchu přepíše předchozí záznam. Druhý zopakuje výpočet z překrývajících se historií. Kontroluje také průměry za celou relaci včetně počátečních nul. Třetí přehraje U/I/P přes skript panelu s náhradou Canvas a zkontroluje vykreslovací příkazy a počet řádků CSV. Výpočty využívají data stejného zdroje, přesnost měření proti nezávislému přístroji tím nelze určit.


### Odběr po předchozím chodu naprázdno

Když je výstup již zapnutý a historie ještě zachycuje počátek prvního nenulového odběru od restartu, lze použít následující test. Ověřuje přírůstky a počítá Ah/Wh z celé zachycené zátěže. Změnu počtu chyb během zkoušky považuje za selhání. Dřívější chyby posoudit zvlášť. Příkazy používají jen čtení a soubor musí být nový.

```text
python tests/load_step.py local/step.jsonl --capture <IP_ESP>
python tests/load_step.py local/step.jsonl
node tests/web/replay_load.cjs local/step.jsonl
```

V desktopu lze použít v adresáři desktop variantu `npm run smoke -- --live-ip=<IPv4> --expect-load`. Vyžaduje ON a nenulové hodnoty U/I/P v CSV. Stav výstupu nemění. Bez přepínače --expect-load zůstává síťový test určen pro OFF.
