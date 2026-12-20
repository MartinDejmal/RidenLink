# Lokální knihovna profilů RidenLink · návrh 0.7.0

Tato složka připravuje uložené pojmenované setpointy pro další vývoj. Validátor, test a převod běží na PC v Pythonu 3.9+ ze standardní knihovny. Nemají přístup k zařízení ani k síťovému rozhraní. Nepřidávají se profily do pamětí zdroje, příkazy k zapnutí, automatické použití profilů ani tajné údaje.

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

Hodnoty i ID jsou přesná celá čísla JSON v rozsahu uint32. Limity zátěže a ID jsou kladné. Setpointy mohou být i nulové, protože představují pouze návrh nastavení. Každý profil se ověřuje proti menší mezi napětí zátěže a sestavy 28 000 mV, menší mezi proudu zátěže a sestavy 4000 mA a výslovné mezi výkonu zátěže. Používá se přesný součin mV × mA v mikrowattech a limit v mW se násobí 1000. Zaokrouhlování, implicitní převody a automatické odvozování výkonového limitu se nepoužívají.

Limit výkonu je nezávislá mez potvrzená pro konkrétní zátěž. Její zaznamenání ani úspěšná validace nedokládají skutečné zapojení, vhodnost zátěže, dostupný trvalý výkon nebo aktivní ochrany zdroje. Před případným řízením musí čerstvě ověřit OVP/OCP/OPP a další podmínky [model řízení](../docs/CONTROL.md).

Názvy zátěží jsou jedinečné mezi zátěžemi a názvy profilů mezi profily. Porovnávají se bez ohledu na velikost písmen po normalizaci Unicode. Z názvů se odstraňují krajní běžné mezery, povolená délka je 1 až 80 znaků. Řídicí znaky, neviditelné formátovací znaky a jiné druhy mezer v názvech se odmítají. Do názvů se neukládají přihlašovací údaje.

Neznámé položky, duplicitní klíče, chybějící údaje, logické hodnoty místo čísel, desetinný nebo exponentový zápis a nečíselné konstanty znamenají chybu. Schéma neobsahuje paměťové sloty, pole enabled, auto_on, pokyny k zapnutí, přihlašovací údaje ani volná metadata.

## Ověření a přenos

Z kořene repozitáře lze bez zápisu ověřit ukázku.

```sh
python profiles/profile_library.py check profiles/example.json
```

Import a export používají shodně přísnou validaci a zápis normalizovaného JSON. Import přebírá vstupní soubor do nové místní knihovny. Export vytvoří nový přenositelný soubor z místní knihovny. Ani jeden příkaz nezmění původní soubor nebo nesloučí knihovny.

```sh
python profiles/profile_library.py import profiles/example.json local/profiles-fiktivni.json
python profiles/profile_library.py export local/profiles-fiktivni.json local/profiles-fiktivni-export.json
```

Cílový soubor nesmí existovat. Nadřazená složka musí být vytvořena předem. Výstup má kódování UTF-8 bez BOM, dva odsazovací znaky a ukončovací nový řádek. Zátěže se seřadí podle load_id a profily podle normalizovaného názvu bez ohledu na velikost písmen. Opakované zpracování vede ke shodnému obsahu výstupu, který je nezávislý na původním pořadí klíčů a záznamů. Vstup může mít UTF-8 BOM.

Příkazy vracejí stav 0 při úspěchu, 1 při chybě čtení, zápisu nebo validace a 2 při chybě argumentů. Při neúspěšné validaci se cílový soubor nevytváří. Existující soubor se odmítne i při shodě vstupní a výstupní cesty.

## Testy

```sh
python -m unittest discover -s profiles -v
```

Osm testů pokrývá přesné jednotky, obálky U/I/P včetně hranic a výpočtu bez zaokrouhlení, duplicitní klíče, názvy a ID, nepodporované verze, neznámá pole včetně údajů o paměti nebo zapnutí, Unicode, normalizaci, přenos mezi soubory a zákaz přepisu. Všechny prošly při přípravě 0.7.0.
