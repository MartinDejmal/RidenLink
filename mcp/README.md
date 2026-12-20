# RidenLink MCP (E5)

Samostatná čtecí brána překládá šest nástrojů MCP na HTTP GET rozhraní RidenLinku. Běží v Pythonu 3.9+ pouze se standardní knihovnou. Používá bezstavový Streamable HTTP protokol jako OWON Link a podporuje verze 2025-11-25, 2025-06-18 a 2025-03-26. Nástroje nepotřebují přímé spojení s UART zdroje.

| Nástroj | Co poskytuje |
| --- | --- |
| `riden_statistics` | Statistiky od startu, čas, mezery, Ah, Wh a MIN/MAX/AVG (od 0.4.0) |
| `riden_diagnostics` | Výsledky čtení UART, chyby, paměť, důvod restartu a obnovení Wi-Fi (od 0.4.0) |
| `riden_status` | Verze firmware, uptime, paměť, RSSI, dostupnost OTA a platnost vzorku |
| `riden_measure` | Aktuální U/I/P, nastavení, další měření, CV/CC a výstup ze vzorku |
| `riden_history` | Posledních až 60 dostupných historických vzorků U/I/P a stáří v chronologickém pořadí (výchozí limit 20) |
| `riden_protection` | Číselný stav ochran z platného aktuálního vzorku |

V každém výsledku je `source` převzaté z firmware a `simulated` výslovně true pro `simulator`, false pro `uart` a null pro neznámý či vypnutý zdroj. Pro aktuální měření a ochrany musí být `valid` pravda a `age_ms` menší než 3000. Při starém, neplatném nebo nedostupném vzorku je `valid: false`, `state` upřesní příčinu a měření či ochrana jsou null. Historie má příznak `historical: true`, u každého vzorku stáří vzhledem k okamžiku odpovědi a slouží pouze k retrospektivnímu čtení. Číselná ochrana je surový kód firmware, zatím bez ověřeného překladu všech stavů UniSoftu.

## Místní test

Z kořene repozitáře spustit:

```powershell
python -m unittest discover -s mcp -v
```

Testy běží s mock daty a lokálními HTTP servery na dynamických portech. Ověřují protokol, Basic autentizaci k firmware, Bearer autorizaci MCP, odmítnutí nepovoleného přístupu a platnost měření i historie. Testy nevolají přístroje.

## Nasazení serveru

Brána očekává prostředí s následujícími hodnotami:

- `RIDEN_API_URL` – základní URL ESP, např. `http://192.0.2.10` (ilustrační adresa, nastavit aktuální IP RidenLinku).
- RC2 čte anonymně nebo s volitelným klíčem read v `RIDEN_API_KEY`. MCP nikdy nepotřebuje oprávnění write. Samostatný `RIDEN_MCP_KEY` je nadále povinný.
- Pouze u staršího firmwaru nastavte pro HTTP Basic `RIDEN_API_PASSWORD` a `RIDEN_API_USER` podle původního lokálního access.json. Výchozí jméno pro nové sestavení je `riden`.
- `RIDEN_MCP_KEY` – samostatný klíč pro autorizaci MCP přes `Authorization: Bearer ...`.
- `RIDEN_MCP_BIND` – výchozí `127.0.0.1`; v izolovaném kontejneru `0.0.0.0`.
- `RIDEN_MCP_PORT` – výchozí 8768.

MCP endpoint je `POST /mcp`. `GET` a všechny další metody jsou odmítnuty, odeslání MCP notifikace nevolá žádný nástroj. Backend používá čtyři pevné GET cesty pod `/api/v1/` pro status, history, statistics a system. Brána nezískává ani nepřeposílá OTA heslo nebo soukromý klíč.

Připravený `compose.yaml` lze nasadit se samostatnou místní konfigurací a klíči mimo Git; vyžaduje zadanou IP hostitele `BIND_IP`. Před použitím ověřit, že přístup z potřebné části sítě vede přes zabezpečený proxy a že obě autentizační vrstvy fungují. HTTP Basic na ESP nešifruje komunikaci a běží pouze v důvěryhodné lokální síti.

Přejímka po autorizovaném nasazení: porovnat všech šest nástrojů s přímým API, ověřit odmítnutí chybného oprávnění, simulaci, stáří a chování při odpojeném ESP. Zastavit bránu a ověřit nezávislou dostupnost webu na ESP. Návrat spočívá v zastavení a odebrání služby `riden` z Compose a odebrání jejího proxy/MCP endpointu; firmware změnu nevyžaduje. Přenos MCP byl ověřen proti testovacímu serveru. Všech šest funkcí prošlo přes lokální MCP proti skutečnému RD6006.

Při timeoutu, ztrátě spojení nebo nedokončeném přenosu čtecí klient zopakuje GET jednou na novém spojení. První pokus má časový limit socketu 1,25 s, druhý 1 s. Před opakováním klient počká 120 ms. Stejné pravidlo platí při nedostatku vyrovnávací paměti socketu (ENOBUFS). Při chybovém kódu HTTP nebo neplatném JSON se dotaz neopakuje. Klient neposílá příkazy k ovládání zdroje.
