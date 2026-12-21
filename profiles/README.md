# Lokální knihovna profilů RidenLink · návrh 0.7.0

Tato složka obsahuje přenositelnou knihovnu pojmenovaných setpointů. Validátor a převod běží na PC v Pythonu 3.9+ ze standardní knihovny. Stejná pravidla používá samostatný JavaScript pro web a Electron. Validátory nemají přístup k zařízení ani k síťovému rozhraní. Nepřidávají se profily do pamětí zdroje, příkazy k zapnutí, automatické použití profilů ani tajné údaje.

Vlastní knihovny ukládejte mimo Git, například do místní složky ignorované Gitem. Zde je pouze [fiktivní příklad](example.json) se stejnou zátěží jako v [lokálním simulátoru](../simulator/README.md).

## Formát 1

Jeden přenositelný soubor UTF-8 obsahuje tři přesně pojmenovaná pole.

| Kde | Pole | Význam |
| --- | --- | --- |
| Kořen | schema_version | celé číslo 1 |
| Kořen | loads | pole obálek pojmenovaných zátěží |
| Kořen | profiles | pole pojmenovaných profilů |
| Zátěž | load_id | jedinečný kladný celočíselný identifikátor |
| Zátěž | name | jedinečný čitelný název zátěže |
| Zátěž | max_voltage_mv | kladná mez napětí zátěže v mV |
| Zátěž | max_current_ma | kladná mez proudu v mA |
| Zátěž | max_power_mw | kladná výslovná mez výkonu v mW |
| Profil | name | jedinečný čitelný název profilu |
| Profil | load_id | identifikátor již definované zátěže |
| Profil | voltage_mv | požadovaný setpoint napětí v mV, násobek 10 |
| Profil | current_ma | požadovaný setpoint proudu v mA |

Hodnoty i ID jsou přesná celá čísla JSON v rozsahu uint32. Limity zátěže a ID jsou kladné. Setpointy mohou být i nulové, protože představují pouze návrh nastavení. Každý profil se ověřuje proti mezím napětí, proudu a výkonu zátěže. Volitelné meze sestavy předané validátoru tyto meze dále sníží. Formát je univerzální a v souboru knihovny se meze sestavy neukládají. Používá se přesný součin mV × mA v mikrowattech a limit v mW se násobí 1000. Zaokrouhlování, implicitní převody a automatické odvozování výkonového limitu se nepoužívají.

Limit výkonu je nezávislá mez potvrzená pro konkrétní zátěž. Její zaznamenání ani úspěšná validace nedokládají skutečné zapojení, vhodnost zátěže, dostupný trvalý výkon nebo aktivní ochrany zdroje. Před případným řízením musí čerstvě ověřit OVP/OCP/OPP a další podmínky [model řízení](../docs/CONTROL.md).

Názvy zátěží jsou jedinečné mezi zátěžemi a názvy profilů mezi profily. Porovnávají se bez ohledu na velikost písmen po normalizaci Unicode. Z názvů se odstraňují krajní běžné mezery, povolená délka je 1 až 80 znaků. Řídicí znaky, neviditelné formátovací znaky a jiné druhy mezer v názvech se odmítají. Do názvů se neukládají přihlašovací údaje. Porovnávání používá úplný Unicode case folding. Dostupnost nově přidaných znaků Unicode se může lišit podle verze běhového prostředí.

Neznámé položky, duplicitní klíče, chybějící údaje, logické hodnoty místo čísel, desetinný nebo exponentový zápis a nečíselné konstanty znamenají chybu. Schéma neobsahuje paměťové sloty, pole enabled, auto_on, pokyny k zapnutí, přihlašovací údaje ani volná metadata.

Vstupní soubor má nejvýše 1 MiB včetně případného BOM. Knihovna má nejvýše 1000 zátěží a 1000 profilů.

## Ověření a přenos

Z kořene repozitáře lze bez zápisu ověřit ukázku.

```sh
python profiles/profile_library.py check profiles/example.json
```

Při ověření proti konkrétní sestavě lze přidat její meze ve stejných celočíselných jednotkách jako u zátěže. Tyto argumenty přijímají i příkazy `import` a `export`.

```sh
python profiles/profile_library.py check profiles/example.json --max-voltage-mv 28000 --max-current-ma 4000
```

Import a export používají shodně přísnou validaci a zápis normalizovaného JSON. Import přebírá vstupní soubor do nové místní knihovny. Export vytvoří nový přenositelný soubor z místní knihovny. Ani jeden příkaz nezmění původní soubor nebo nesloučí knihovny.

```sh
python profiles/profile_library.py import profiles/example.json local/profiles-fiktivni.json
python profiles/profile_library.py export local/profiles-fiktivni.json local/profiles-fiktivni-export.json
```

Cílový soubor nesmí existovat. Nadřazená složka musí být vytvořena předem. Výstup má kódování UTF-8 bez BOM, dva odsazovací znaky a ukončovací nový řádek. Zátěže se seřadí podle load_id a profily podle normalizovaného názvu bez ohledu na velikost písmen. Opakované zpracování vede ke shodnému obsahu výstupu, který je nezávislý na původním pořadí klíčů a záznamů. Vstup může mít UTF-8 BOM.

Příkazy vracejí stav 0 při úspěchu, 1 při chybě čtení, zápisu nebo validace a 2 při chybě argumentů. Při neúspěšné validaci se cílový soubor nevytváří. Existující soubor se odmítne i při shodě vstupní a výstupní cesty.

## JavaScript

Soubor `library.js` poskytuje globál `RidenProfiles` a export CommonJS. Funkce `parse(text, limits?)` ověřuje vstupní text JSON, `validate(library, limits?)` ověřuje objekt a obě vracejí nový normalizovaný objekt. `stringify(library, limits?)` ověřuje objekt a vrací kanonický text. Při chybě všechny vyhodí výjimku s českým popisem. Volitelný objekt `limits` přijímá libovolnou kombinaci kladných celočíselných mezí `max_voltage_mv`, `max_current_ma`, `max_power_mw`. Bez předaných mezí se ověřují samotné zátěže knihovny. Při zpracování souboru je potřeba ověřit jeho velikost a dekódovat UTF-8 bez náhrady chybných bajtů.

## Testy

```sh
python -m unittest discover -s profiles -v
node --test profiles/test_library.cjs
```

Testy pokrývají přesné jednotky, obálky U/I/P včetně hranic a výpočtu bez zaokrouhlení, duplicitní klíče, názvy a ID, nepodporované verze, neznámá pole včetně údajů o paměti nebo zapnutí, Unicode, normalizaci, přenos mezi soubory a zákaz přepisu. Zahrnují také volitelné meze sestavy, shodnou kanonickou reprezentaci a omezení velikosti importu.
