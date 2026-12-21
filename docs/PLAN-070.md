# RidenLink 0.7.0 · Profily a paměti

Knihovna je místní pro daný prohlížeč nebo instalaci desktopu. Přenáší se přes [JSON formátu 1](../profiles/README.md). Profil má jméno, napětí a proud a odkazuje na zátěž s výslovnými mezemi U, I a P. Oblíbené položky jsou místní preference. Import ani volba položky neodesílá příkaz. Do profilu nepatří údaje o přihlášení ani stav výstupu.

## Rozhraní

- Veřejné GET `/api/v1/memories` a `/api/v1/memories/{id}` pro číslice 0 až 9 vracejí `source`, `valid` a pole `memories` nebo jeden objekt `memory`. Každá položka má celočíselná pole `id, voltage_mv, current_ma, ovp_mv, ocp_ma, opp_mw`. M0 představuje aktuální nastavení. Nula v OPP není potvrzený limit výkonu zátěže.
- V capabilities označuje `memory_read` podporu čtení. Původní `memory` i `memory_write` zůstávají false. Žádné ukládání ani vyvolání hardwarového slotu. Při nedostupné mapě nebo chybě přenosu je čtení odmítnuto.
- Čtecí MCP přidává `riden_list_memories` a `riden_get_memory` s celočíselným argumentem `id`.
- Použití profilu vyžaduje čerstvý stav, oprávnění k zápisu a vypnutý výstup. Po potvrzení se odešle jediný PUT `/api/v1/setpoint` s dosavadním kontextem příkazu a navíc `load` s poli `max_voltage_mv, max_current_ma, max_power_mw`. Ochrany se nemění. Výstup se automaticky nezapíná. Po ztrátě odpovědi se příkaz neopakuje.

## Přejímka

1. Alpha 1. Přenos dat Python a JavaScript, simulace pamětí, ověření mezí a zamítnutí neplatných vstupů před zápisem.
2. Alpha 2. Editor, import a export, zálohy na desktopu, přístup bez sítě, náhled před použitím a samostatná demonstrace. Ověřit shodu vloženého webu napříč sestaveními.
3. RC1. Po kontrole výstupu a zapojení nahrát podepsaný kandidát s připraveným návratem na 0.6.0. Ověřit čtení M0–M9 proti panelu, nedostupný UART, historii, paměť ESP a souběh klientů.
4. RC2. Ověřit nastavení U/I s vypnutým výstupem, ruční zásah, ztrátu relace, zamítnutí nepovolených hodnot a zvlášť řízenou zkoušku s ověřenou zátěží. Uložené údaje neprokazují fyzické zapojení.
5. Vydání po dokončení fyzické přejímky, kontrole balíčků, dokumentace a regresí. Soukromé obrazy a konfigurace zůstávají mimo Git.

## Čtecí přejímka RC1

Po OTA při vypnutém výstupu ponechte nastavení a paměti beze změny. Testy spouštějte z kořene odpovídající verze zdrojů. Pro souběh potřebujete také Chrome, Node.js, závislosti desktopu a Python s requests. Nastavte RIDEN_TEST_PASSWORD_FILE na cestu k soukromému souboru s heslem správce dané instalace. Bez této proměnné použije test local/admin-password.txt z aktuálního klonu, který může patřit jiné sestavě.

```sh
python tests/memory_live.py <IPv4> 0.7.0-rc1
python tests/installed_idle.py <IPv4> 0.7.0-rc1
python tests/soak.py <IPv4> 170 --idle --memories
```

První test porovnává seznam M0–M9 a jednotlivé sloty s průběžnou kontrolou výstupu, M0 také s nastavením a ochranami. Druhý vyžaduje čisté statistiky od startu, úplnou historii a shodu obsluhované stránky. S přepínačem `--anonymous` prohlížeč heslo nepoužije a zůstane nepřihlášený. Výchozí souběh přihlašuje a odhlašuje správce v dočasném prohlížeči, čte paměti tlačítkem MEM a sleduje Electron s CSV. Lokální MCP střídá osm čtecích nástrojů po dvou sekundách. Při běžné odezvě pokryje za 160 sekund deset detailů. V local/soak-*/mcp.jsonl ověřte pokrytí všech čísel slotů i případná opakování transportu. Žádný z těchto testů neposílá příkazy SET ani ON/OFF.

## Fyzická přejímka 0.7.0-rc1 dne 21. 12. 2026

Na RD6006 s UniSoftem 1.42.1p a UART 115200/001 proběhla OTA z 0.6.0 na kandidáta [9a9ba02](https://github.com/MartinDejmal/RidenLink/commit/9a9ba027e2ab6f605bfc63bbfe8d0bcca1d1fd9a). Ověřen podpis obou obrazů a shoda servírovaného webu. Výstup OFF po celou dobu, bez příkazů SET, ON nebo OFF. Ochrany a nastavení se nezměnily.

- FC03 pro 60 registrů od 920 uspěl. M0 souhlasí s aktuálním nastavením i ochranami, všech deset detailů se shoduje se seznamem. Ověřeno přes API a MCP. Web přes MEM zobrazil deset karet s ochranami. Fyzické porovnání uložených předvoleb s panelem zůstává otevřené.
- Dvouminutový souběh s přihlášením při startu prošel. Web 68 odpovědí, bez chyb a zastaralých odečtů, Electron 62 vzorků CSV bez mezer a MCP 65 volání bez opakování.
- Při dvou pokusech přihlásit web do již běžícího souběhu se přerušilo HTTP. V prvním scénáři předcházelo chybné heslo z oddělené testovací sestavy a nové spuštění webu, ve druhém byl web spuštěn znovu po neúspěšné kontrole MEM s otevřeným dialogem správce. Zaznamenáno 14 a 12 neúspěšných volání MCP. Po zastavení klientů v prvním případě a samotného desktopu ve druhém se spojení obnovilo bez restartu ESP. Maximální doba obsluhy HTTP 2 012 ms. Časová souvislost s přihlášením neurčuje příčinu. Před vydáním ověřit zvlášť připojení klienta v průběhu provozu, dobu přihlášení a chování fronty při souběžných opakováních GET.
- Anonymní souběh s `--idle --memories --anonymous` prošel. Web 88 odpovědí bez chyb, MEM zobrazilo i ochrany, Electron 87 nulových vzorků bez mezer a MCP 90/90 na první pokus s nejdelším voláním 141 ms. Ověřeno všech deset detailů proti seznamu.
- Po 628 s běhu 552 vzorků, bez hlášených mezer, chyb UART, obnovení Wi-Fi nebo HTTP. Minimum volné haldy 20 424 B. Zkouška použití profilu na skutečném zařízení a porovnání s panelem zůstávají otevřené.

## RC2 · Ověření přihlášení během provozu

Na stejném zařízení se ověřovací GET spouštěl 200 ms po zahájení přihlášení. Na RC1 trval 1 344 ms při přihlášení dlouhém 1 532 ms. Na RC2 trval 78 ms při přihlášení 1 672 ms a v dalším měření 94 ms při přihlášení 1 719 ms. Při výpočtu nyní pokračuje příjem ostatních požadavků. [Zpracování přihlášení](ACCESS.md) zachovává formát relace i hesla. Změna se týká přihlášení, nikoli změny hesla.

Při výstupu OFF nastavte proměnnou prostředí RIDEN_TEST_PASSWORD_FILE na soubor s heslem dané instalace. Adresu nahraďte skutečnou privátní IPv4. První test vytvoří jednu přihlašovací relaci a odhlásí ji. Před dalším přihlášením dodržte alespoň tři sekundy od předchozího pokusu.

```sh
python tests/login_latency.py <IPv4> 0.7.0-rc2
python tests/soak.py <IPv4> 180 --idle --memories --anonymous --late-logins 4
```

Druhý test spustí anonymní Chrome, Electron se záznamem CSV a osm nástrojů MCP. V časech 20, 60, 100 a 140 s se vždy připojí další Chrome s novým dočasným profilem, přihlásí se jako správce, sleduje měření a odhlásí se. Příkazy zdroji se neposílají.

### Výsledek na RD6006 dne 21. 12. 2026

Firmware [bc96940](https://github.com/MartinDejmal/RidenLink/commit/bc96940236f6a1cf66ceadf27b4776312cb0562f) nasazen přes OTA. Oba běhy měly 180 s souběhu a 10 s doběhu MCP. V každém dokončily všechny čtyři přidané relace přihlášení i odhlášení. Každý běh měl 95 úspěšných volání MCP na první pokus, všech deset detailů pamětí a 92 nulových vzorků CSV bez mezer.

1. První běh nesplnil přísné kritérium nulového počtu síťových chyb. Chrome zaznamenal jedinou chybu ERR_NO_BUFFER_SPACE po 2 ms. Další GET uspěl za 138 ms, žádný zastaralý odečet. Původ chyby není potvrzený.
2. Opakování prošlo včetně všech 93 odpovědí hlavního webu a 16 odpovědí v každé přidané relaci. Nejdelší MCP volání 203 ms.

Po 428 s od startu 401 vzorků bez mezer, 1 306 HTTP požadavků, nejdelší obsluha HTTP 238 ms, výpočetní úsek 4 ms. Nula restartů HTTP, obnovení Wi-Fi, chyb UART a změn výstupu. Fyzické čtení pamětí a přejímka OFF po skončení prošly. Dlouhodobá stabilita a ověření zápisů zůstávají otevřené.

## RC2 · Hodinové měření a fyzické ověření profilů 21. 12. 2026

Na stejném firmwaru bc96940 proběhl hodinový souběh s vypnutým výstupem. V prvních čtyřech minutách se postupně přihlásilo a odhlásilo šest dalších prohlížečů. Později pokračoval hlavní web, desktop s CSV a osm nástrojů MCP.

```sh
python tests/soak.py <IPv4> 3600 --idle --memories --anonymous --late-logins 6
```

| Kontrola | Výsledek |
|---|---|
| Web | 1 799 úspěšných odpovědí, žádné chyby ani zastaralé odečty |
| Desktop | 1 801 nulových vzorků CSV bez mezer |
| MCP včetně doběhu | 1 805 z 1 805, medián 78 ms, 95. percentil 125 ms |
| Paměti přes MCP | 225 seznamů a 225 detailů, každý slot alespoň 22krát |
| ESP | Žádná chyba UART, mezera v telemetrii, restart HTTP ani obnovení Wi-Fi. Minimum volné haldy 18 384 B |

Jedno čtení statusu přibližně po 37 minutách narazilo na časový limit navázání TCP. Druhý pokus uspěl, volání celkem trvalo 1 469 ms. Dlouhé výpadky známé z RC1 se neprojevily.

### Zkouška s odporem 47 Ω

Nejprve proběhla [zkouška na lokálním simulátoru](../tests/rehearse_profiles.py) bez komunikace s přístrojem. Vyžaduje Python s requests a websockets se synchronním klientem a podporou parametru proxy (ověřeno s 17.4) a Chrome nebo Chromium. Cestu k prohlížeči lze zadat přes CHROME_PATH.

```sh
python tests/rehearse_profiles.py
```

**Fyzický test [profile_bench.py](../tests/profile_bench.py) třikrát zapíná výstup.** Patří pouze na připravený RD6006 s výstupem OFF, dostupným panelem a jedinou ověřenou zátěží 47 Ω dimenzovanou pro test. Parametry dostupné přes `--help` vyžadují výslovné potvrzení zátěže i zapnutí a znalost původního nastavení. Používá RIDEN_TEST_PASSWORD_FILE a dvě relace správce. Při ztrátě sítě nelze zaručit vzdálené vypnutí. Přerušení testu vyžaduje kontrolu panelu a nastavení.

V dočasném profilu Chromu vznikla zátěž s testovacími mezemi 5 V, 150 mA a 750 mW. Tři samostatné pokusy přes API s příliš nízkou mezí U, I nebo P vrátily HTTP 409 unsafe. Nastavení se nezměnilo. U každého platného profilu bylo nejprve potvrzeno samotné U/I s vypnutým výstupem a teprve poté samostatné ON a OFF. Druhá relace kontrolovala stav. Průměry jsou z deseti rozdílných vzorků interní telemetrie RD6006 pro každý bod.

| Profil | Režim | Napětí | Proud | Výkon |
|---|---|---:|---:|---:|
| 3,3 V / 100 mA | CV | 3,290 V | 69,1 mA | 0,221 W |
| 5 V / 150 mA | CV | 4,990 V | 106 mA | 0,520 W |
| 5 V / 60 mA | CC | 2,719 V | 57 mA | 0,150 W |

Celkem šest změn výstupu, 36,691 s zapnuto, 2,9096 mWh, bez mezer. Po zkoušce bylo obnoveno původní U/I při OFF a potvrzena shoda ochran a všech M0–M9 s výchozím snímkem. Zkouška ověřila řízení a přechod do CC. Přesnost měření externím přístrojem ani vybavení fyzických ochran se nezkoušely.

## Stabilní 0.7.0 · 21. 12. 2026

Obsluha potvrdila shodu tabulky předvoleb na fyzickém panelu. Podepsaný obraz 491 172 B se stejnými zdroji ESP a webu jako u RC2 byl nahrán přes OTA při OFF. Ověřena shoda webu, všech deseti pamětí a mezí ochran. Nastavení 5 V a 6 A zůstalo zachováno.

Při následné přejímce za 190 s prošlo 93 čtení webu, čtyři další přihlášení s 16 čteními na klienta, 92 vzorků desktopového CSV bez mezer a 95 volání MCP bez chyby nebo opakování. Bez restartu HTTP, obnovy Wi-Fi i chyb UART. Výstup zůstal vypnutý. Hodinový souběh a fyzické cykly pod zátěží patří k RC2.

[Kontrola balíčků](../desktop/README.md) zahrnula oba archivy x64. [Českou příručku](RidenLink-0.7.0-cs.pdf) znovu sestavíte příkazem `python docs/manual/build.py` s ReportLab a fonty DejaVu Sans Regular a Bold ve složce `local/` nebo v systémové cestě uvedené ve skriptu.
