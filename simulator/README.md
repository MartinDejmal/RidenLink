# Lokální simulátor příkazů 0.6.0-rc2

Pouze vývoj na PC. Server poslouchá na 127.0.0.1 a volá nativní C++ knihovnu [ControlPolicy](../firmware/lib/ControlPolicy/) přes standardní vstup a výstup. Nemá klienta pro spojení se zdrojem ani ovladač UART. Simulace pracuje s vymyšlenou zátěží ID 1, maximálně 12 V, 2 A a 10 W. Hodnoty nepopisují skutečnou sestavu.

Z kořene repozitáře s Pythonem 3.9+ a g++ nebo v prostředí MSVC spustit `python simulator/test_http.py`. Pro ruční test `python simulator/server.py`. Ukončit Ctrl+C. V konzoli se objeví dočasné tokeny dvou rolí, platné jen v tomto běhu. Klient používá hlavičku `Authorization: Bearer <token>`. Přístup z prohlížeče s hlavičkou Origin je odmítnut. Tokeny nesdílet. Údaje z ESP se nepoužívají.

## Protokol modelu

| Cesta pod /api/v1/ | Oprávnění a význam |
| --- | --- |
| GET capabilities | Veřejné, i bez klíče. Vrací dostupné akce dané role. |
| GET status | Stav modelu a poslední výsledek, vždy source simulator. Nejde o telemetrii z ESP. |
| PUT setpoint | Jen role write. Nastaví oba cíle při vypnutém výstupu, vždy se zpětnou kontrolou. |
| PUT output | Jen role write. Vyžaduje samostatné potvrzení včetně vypnutí. |

Před každým příkazem načíst status. Do JSON přenést aktuální epoch, revision jako expected_revision a load_id. Zvolit celé request_id větší než last_id. Čísla řízení musí být přesně reprezentovatelná v JavaScriptu. Stav je platný méně než tři sekundy. Revize se při čerstvém vzorku stejných řídicích hodnot nemění. Nová relace mění epoch. Nepřeposílat příkaz po výpadku, ověřit stav. Příklady níže ilustrují tvar zpráv s fiktivní epochou a revizí.

```json
{"epoch":123,"request_id":1,"expected_revision":1,"load_id":1,"voltage_mv":5000,"current_ma":500}
```

Zapnutí navazuje na potvrzené nastavení a vyžaduje přesnou shodu obou hodnot.

```json
{"epoch":123,"request_id":2,"expected_revision":2,"load_id":1,"enabled":true,"confirm":true,"voltage_mv":5000,"current_ma":500}
```

Vypnutí neodesílá napětí ani proud.

```json
{"epoch":123,"request_id":3,"expected_revision":3,"load_id":1,"enabled":false,"confirm":true}
```

Všechny PUT požadavky mají Content-Type application/json, nejvýše 1024 bajtů a přesnou sadu polí. Neznámé položky, duplicitní klíče, desetinná čísla a záměna jednotek v názvech se odmítají. Souběžné požadavky server předává modelu postupně. Dvě stejná ID neprovedou dvě změny. Kód 401 signalizuje chybějící či neplatný klíč, 403 nedostatečné oprávnění, 409 konflikt nebo opakování, 422 překročení limitu a 503 nejistý výsledek či nedostupný model. Paměti a obecné zápisy registrů nejsou dostupné.

Výsledky jsou v RAM do restartu. HTTP model simuluje okamžité potvrzení příkazu. Ztrátu odpovědi, vypršení platnosti fronty a změny panelu ověřují nativní testy. Dosud není ověřen protokol zápisu skutečného UniSoftu. Dostupnost fyzického zápisu na ESP určuje fáze sestavení.
