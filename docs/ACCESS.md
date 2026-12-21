# Přístup na ESP

Měření, stav, historie, statistiky a paměti zůstávají veřejné. Nastavení sítě, vyhledávání Wi-Fi, restart a webová aktualizace vyžadují relaci správce. Podrobnosti viz [správa ESP](API.md). Autentizace je nezávislá na tom, zda konkrétní sestavení a stav zdroje dovolují fyzický zápis. Správce webu spravuje přihlašovací údaje. API klíč s rozsahem `write` smí řídit přístroj stejně jako správce webu. Klíč `read` identifikuje klienta. Správce vidí přes `GET /api/v1/audit` posledních 12 událostí řízení v RAM. Čtení telemetrie se neloguje.

## Přihlášení do webu

Na webu ESP zvolte **Přihlásit**. Vyplňuje se pouze heslo. Pro první přihlášení použijte obsah souboru `admin-password.txt` z původní instalace. Při vlastním sestavení je v `local/`, při první instalaci distribučního obrazu ve stejné složce jako `device.bin`. Jiný klon projektu může mít vlastní testovací údaje. Vytvoření API klíče heslo nemění.

- Při HTTP 401 s chybou `invalid_password` zkontrolujte, zda správce hesel nedoplňuje staré údaje. Položka `password` v `access.json` sloužila pro HTTP Basic do rc1. OTA má samostatné heslo. Klíč aplikace neopravňuje ke správě webu.
- Při HTTP 403 s chybou `origin_mismatch` otevřete stránku přímo na IP adrese ESP v důvěryhodné LAN.
- Po HTTP 429 s chybou `login_rate_limited` počkejte alespoň tři sekundy. Při `session_limit` odhlaste jinou relaci.

### Živé testy zařízení

Od 0.8.2-rc2 používejte pro jednu testovací sekvenci jednu relaci. V Pythonu 3.11+ s modulem `requests` nabízí [AdminSession](../tests/admin_session.py) správu přihlášení, Origin, CSRF a kontrolu odhlášení. Následující příklad spusťte z adresáře `tests` na důvěryhodné lokální síti.

```python
from getpass import getpass
from admin_session import AdminSession

with AdminSession(input("IPv4 ESP: "), getpass("Heslo správce: ")) as admin:
    response = admin.request("POST", "clock/panel", json={})
    response.raise_for_status()
    print(response.json())
```

Při výpadku ověřuje pomocník stav původní relace po návratu sítě. Odhlášení odešle nejvýše jednou. Stejnou kontrolu používají webové testy live.cjs a ota-live.cjs. Pokud klient vůbec neobdržel cookie, nedokáže touto cestou serverovou relaci ukončit. Další pokusy o přihlášení mohou zaplnit čtyři dostupná místa. Neaktivní relace vyprší čtyři hodiny od přihlášení.

Z kořene repozitáře spustí `python tests/session_turnover.py <IP_ESP>` pět přihlášení v řadě. Heslo se zadává skrytě. Druhá a čtvrtá zkouška záměrně ukončí práci výjimkou. Po každé zkoušce musí ESP označit původní relaci jako neplatnou. Test neovládá výstup.

## Souběh přihlášení od 0.7.0-rc2

Přihlášení stále používá jeden POST a jednu odpověď. ESP ponechá otevřené původní spojení a provádí stejných 10 000 iterací PBKDF2 po částech. Mezi dávkami nejvýše po 24 iteracích může obsloužit další HTTP požadavky a měření. Nejdelší výpočetní úsek v milisekundách ukazuje `login_slice_max_ms` v `/api/v1/system`. Celková doba přihlášení je delší než jeden úsek.

Další souběžný pokus dostane HTTP 429. Při změně úložiště nebo zániku nahrazované relace během výpočtu vrátí server HTTP 409. Odpojení klienta nebo překročení sedmi sekund ukončí čekající výpočet bez nové relace. Po ztrátě odpovědi nejdřív načtěte stav relace. Změna hesla a prvotní inicializace účtu nadále probíhají synchronně.

## HTTP

Všechny cesty jsou pod `/api/v1/auth/`. Odpovědi autentizace se nesmějí ukládat do cache. Požadavky s JSON mají hlavičku `Content-Type: application/json`. Operace webu používají cookie `riden_session` (HttpOnly, SameSite=Strict, Path=/, čtyři hodiny). Pro změny webového správce je vyžadováno `X-CSRF-Token` z odpovědi session/login, přesný Origin `http://<host>` a Host odpovídající IP přístroje, `ridenlink` nebo `ridenlink.local` (volitelně port 80). Login kontroluje Host a Origin. API klient používá `Authorization: Bearer <key>` bez cookie. Od rc3 ESP ignoruje starou hlavičku Basic z mezipaměti prohlížeče, sama o sobě má jen anonymní čtení. Kombinace Bearer s cookie je stále odmítána. Login vyžaduje správný původ i heslo. Chybné nebo kombinované aktivní údaje mají identitu `invalid` a nesmí řídit zařízení.

| Metoda a cesta | Tělo | Výsledek |
| --- | --- | --- |
| GET session | — | 200, identita a oprávnění |
| POST login | `{"password":"…"}` | 200, relace v cookie a CSRF v odpovědi |
| POST logout | — | 200, `{"ok":true}`, aktuální relace končí |
| POST password | `{"current_password":"…","new_password":"…"}` | 200, `{"ok":true}`, všechny webové relace končí |
| GET keys | — | 200, `{"keys":[{"id":"0123456789abcdef","name":"desktop","scope":"write"}]}` |
| POST keys | `{"name":"desktop","scope":"write"}` | 201, `{id,name,scope,key}`, tajný klíč pouze v této odpovědi |
| DELETE keys | `{"id":"0123456789abcdef"}` | 200, `{"ok":true}`, klíč zneplatněn |

Příklad anonymní identity při zdravém úložišti:

```json
{"identity":"anonymous","authenticated":false,"can_write":false,"can_manage":false,"default_password":true,"storage_ready":true,"id":""}
```

`identity` může být `anonymous`, `invalid`, `read`, `write`, `admin`. `id` je šestnáctimístné hexadecimální číslo v textu, u neověřených identit prázdné. `csrf` je u správce dostupné pouze přes povolený host/origin. `can_write` zde popisuje přístupové právo, efektivní možnosti sestavení a stav přístroje vyjadřuje capabilities. `default_password` informuje o počátečním hesle. V případě poškození úložiště je `storage_ready:false`, relace ani klíče nelze ověřit, veřejné čtení funguje.

Chybové odpovědi obsahují `{"error":"kód"}`. 400 značí chybné tělo nebo parametry, 401 neplatné přihlášení či údaje, 403 nedostatečná práva nebo chybný CSRF/Origin, 404 neexistující klíč, 409 plnou kapacitu klíčů, 429 omezení přihlášení (minimální odstup tři sekundy mezi začátky pokusů, čtyři současné relace), 503 uzamčené úložiště.

Klíče mají 256 bitů, kódovaných do 64 malých hexadecimálních znaků. Maximálně je možné uložit osm klíčů, jméno do 32 bajtů a nové heslo 8–128 bajtů. Identifikátor klíče není jeho tajnou hodnotou. Kontrolní hash klíče je SHA-256. Heslo se ukládá jako PBKDF2-HMAC-SHA256 s nezávislou 128bitovou solí a 10 000 iteracemi, s využitím BearSSL. Náhoda tokenů, identifikátorů a solí pochází z `ESP.random()` při zapnuté Wi-Fi. HTTP v LAN neposkytuje důvěrnost ani integritu přenosu.

## Integrace ve firmware

`riden::Access access(server);` a v setup `access.begin(RIDEN_ADMIN_PASSWORD)` registrují HTTP cesty. `RIDEN_ADMIN_PASSWORD` je počáteční hodnota z neveřejné konfigurace sestavení. `access.identity()` vrátí `AccessIdentity` s typem, identifikátorem, metodami `authenticated()` a `canWrite()`. Při zápisu se volá `access.requireWrite()`, funkce v případě odmítnutí sama odešle odpověď. `access.generation()` se mění při změně klíčů, relací či hesla a zneplatnění úložiště. `access.isActive(id)` znovu ověřuje aktuální zapisující identitu před provedením čekající operace. Řadič nesmí zaměnit identifikátor za samotný důkaz oprávnění. Audit používá ID, typ a výsledek operace, přenosové hlavičky ani těla autentizace se do něj neukládají.

## Ukládání a přejímka

Výchozí heslo pro tuto instalaci je v lokálním souboru `local/admin-password.txt`. Po změně používej nové heslo. Soubor s počáteční hodnotou se nezmění. Návrat k počátečnímu heslu přes API je zakázán a změna zneplatní webové relace. Přenos je po HTTP v důvěryhodné LAN. Změny přístupů ruší platnost dřívějšího ověření U/I pro ON.

Samostatný svazek o 64 KiB začíná 512 KiB od začátku rezervované oblasti FS. LittleFS má vypnuté automatické formátování. Při prvním startu lze založit identitu výhradně v ověřeně vymazaném svazku. Pokud již obsahuje data, porucha mount nebo chybějící či poškozený záznam uzamknou přístup. Síťová konfigurace v EEPROM zůstává oddělená. Úložiště má dvě samostatné kontrolované kopie `/access-a`, `/access-b`. Změna se zapisuje a kontroluje v dočasném souboru, který je atomicky přejmenován na cílový slot. Obě kopie musí mít platný kontrolní součet a souvislou revizi. Při přerušení mezi aktualizacemi obou se použije vyšší revize a opraví starší kopie. Nečitelný slot může obsahovat novější odvolání oprávnění, proto se při této chybě zápis uzamkne. Obnova z výroby vyžaduje výslovný servisní zásah. OTA musí zachovat oddíl FS. Relace jsou v RAM a restart je ukončuje.

Rozsah přejímky (výsledky viz [přehled verzí](ROADMAP.md)) zahrnuje anonymní GET, login a vypršení relace, změna hesla s oběma staršími relacemi, dva rozsahy API klíčů, zrušení klíče při čekajícím příkazu, chybějící a chybné Origin/Host/CSRF, kombinované údaje, plná kapacita klíčů i relací, restart a OTA, poškození jednoho slotu, výpadek mezi zápisy slotů, prázdný oddíl. Fyzické zkoušky popisuje [přejímka rc2](RC2.md).

## Test bez připojeného ESP

Po kontrolním sestavení `uart_full` podle [návodu](BUILD.md) spusťte z kořene projektu v prostředí s MSVC (Developer Command Prompt) nebo s C a C++17:

```text
python tests/access/test_access.py
python tests/api/test_api.py
```

První test sestaví skutečný Access.cpp s ArduinoJson a zdrojovými soubory BearSSL z PlatformIO. HTTP, Wi-Fi, hodiny, náhodná data a soubory flash nahrazuje testovací prostředí. Ověřuje změnu hesla, zrušení relací a klíčů, limity jejich počtu, expiraci při přetečení hodin a spuštění nové instance nad dříve uloženými daty. Simuluje poruchu mezi zápisy, poškozený záznam a obsazený oddíl. Nedokládá spolehlivost fyzické flash ani chování při výpadku napájení.

Druhý test ověřuje odpovědi v simulaci obou sestavení a činnost hlavní smyčky během výpadku sítě. Oba testy fungují bez přihlašovacích údajů uživatele.
