# RidenLink MCP (E5)

Samostatná čtecí brána překládá osm nástrojů MCP na HTTP GET rozhraní RidenLinku. Běží v Pythonu 3.9+ pouze se standardní knihovnou. Používá bezstavový Streamable HTTP protokol jako OWON Link a podporuje verze 2025-11-25, 2025-06-18 a 2025-03-26. Nástroje nepotřebují přímé spojení s UART zdroje.

| Nástroj | Co poskytuje |
| --- | --- |
| `riden_statistics` | Statistiky od startu, čas, mezery, Ah, Wh a MIN/MAX/AVG (od 0.4.0) |
| `riden_diagnostics` | Výsledky čtení UART, chyby, paměť, důvod restartu a obnovení Wi-Fi (od 0.4.0) |
| `riden_status` | Verze firmware, uptime, paměť, RSSI, dostupnost OTA a platnost vzorku |
| `riden_measure` | Aktuální U/I/P, nastavení, další měření, CV/CC a výstup ze vzorku |
| `riden_history` | Posledních až 60 historických vzorků U/I/P (nejnovější skutečný vzorek v každé sekundě) a stáří v chronologickém pořadí (výchozí limit 20) |
| `riden_protection` | Číselný stav ochran z platného aktuálního vzorku |
| `riden_list_memories` | Všech deset pamětí M0–M9 a jejich U/I, OVP/OCP/OPP (od 0.7.0) |
| `riden_get_memory` | Paměť podle povinného celočíselného argumentu `id` 0–9 (od 0.7.0) |

V každém výsledku je `source` převzaté z firmware a `simulated` výslovně true pro `simulator`, false pro `uart` a null pro neznámý či vypnutý zdroj. Pro aktuální měření a ochrany musí být `valid` pravda a `age_ms` menší než 3000. Při starém, neplatném nebo nedostupném vzorku je `valid: false`, `state` upřesní příčinu a měření či ochrana jsou null. Historie má příznak `historical: true`, u každého vzorku stáří vzhledem k okamžiku odpovědi a slouží pouze k retrospektivnímu čtení. Číselná ochrana je surový kód firmware, zatím bez ověřeného překladu všech stavů UniSoftu.

Paměti se čtou z čerstvého výsledku firmware s `valid: true` a rozpoznaným zdrojem `uart` nebo `simulator`. Každá položka má přesně pole `id, voltage_mv, current_ma, ovp_mv, ocp_ma, opp_mw`. M0 představuje aktuální nastavení. Při chybě čtení, neplatném výsledku, chybějící či opakované paměti nebo neshodě čísla vyžádané paměti nástroj vrací chybu. Hodnoty ochrany v paměti neposkytují potvrzení bezpečných limitů zátěže.

## Místní test

Z kořene repozitáře spustit:

```powershell
python -m unittest discover -s mcp -v
```

Testy běží s mock daty a lokálními HTTP servery na dynamických portech. Ověřují protokol, Basic autentizaci k firmware, Bearer autorizaci MCP, odmítnutí nepovoleného přístupu a platnost měření, historie a pamětí, včetně ověření povolených cest, argumentů a přesného obsahu výsledků. Testy nevolají přístroje.

## Nasazení serveru

Brána očekává prostředí s následujícími hodnotami:

- `RIDEN_API_URL` – základní URL ESP, např. `http://192.0.2.10` (ilustrační adresa, nastavit aktuální IP RidenLinku).
- RC2 čte anonymně nebo s volitelným klíčem read v `RIDEN_API_KEY`. MCP nikdy nepotřebuje oprávnění write. Samostatný `RIDEN_MCP_KEY` je nadále povinný.
- Pouze u staršího firmwaru nastavte pro HTTP Basic `RIDEN_API_PASSWORD` a `RIDEN_API_USER` podle původního lokálního access.json. Výchozí jméno pro nové sestavení je `riden`.
- `RIDEN_MCP_KEY` – samostatný klíč pro autorizaci MCP přes `Authorization: Bearer ...`.
- `RIDEN_MCP_BIND` – výchozí `127.0.0.1`; v izolovaném kontejneru `0.0.0.0`.
- `RIDEN_MCP_PORT` – výchozí 8768.

MCP endpoint je `POST /mcp`. `GET` a všechny další metody jsou odmítnuty, odeslání MCP notifikace nevolá žádný nástroj. Backend povoluje pouze pevné GET cesty pod `/api/v1/` pro status, history, statistics, system, memories a memories/0 až memories/9. Brána nezískává ani nepřeposílá OTA heslo nebo soukromý klíč.

Připravený `compose.yaml` lze nasadit se samostatnou místní konfigurací a klíči mimo Git; vyžaduje zadanou IP hostitele `BIND_IP`. Před použitím ověřit, že přístup z potřebné části sítě vede přes zabezpečený proxy a že obě autentizační vrstvy fungují. HTTP Basic na ESP nešifruje komunikaci a běží pouze v důvěryhodné lokální síti.

Přejímka po autorizovaném nasazení: porovnat všech osm nástrojů s přímým API, ověřit odmítnutí chybného oprávnění, simulaci, stáří a chování při odpojeném ESP. Zastavit bránu a ověřit nezávislou dostupnost webu na ESP. Návrat spočívá v zastavení a odebrání služby `riden` z Compose a odebrání jejího proxy/MCP endpointu; firmware změnu nevyžaduje. Přenos MCP byl ověřen proti testovacímu serveru. Původních šest funkcí prošlo přes lokální MCP proti skutečnému RD6006. Nové dva nástroje mají nativní testy s mock API a čekají na fyzickou přejímku čtení pamětí.

Při timeoutu, ztrátě spojení nebo nedokončeném přenosu čtecí klient zopakuje GET jednou na novém spojení. První pokus má časový limit socketu 1,25 s, druhý 1 s. Před opakováním klient počká 120 ms. Stejné pravidlo platí při nedostatku vyrovnávací paměti socketu (ENOBUFS). Při chybovém kódu HTTP nebo neplatném JSON se dotaz neopakuje. Klient neposílá příkazy k ovládání zdroje.

Diagnostika brány od 0.8.4 obsahuje objekt "mcp_backend" s kumulativními počty GET dotazů ("requests"), pokusů ("attempts"), opakování ("retries"), úspěšných a chybných dotazů ("successes", "failures") a právě zpracovávaných dotazů ("inflight"). "latency_ms" obsahuje poslední, maximální a průměrnou dobu celého ukončeného GET včetně opakování a čekání; p95 je percentil nejvýše 128 posledních dokončených dotazů, jejichž počet uvádí "p95_samples". Hodnoty se počítají od startu brány, bez ukládání adres, hesel či obsahu požadavků.
