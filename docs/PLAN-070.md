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
