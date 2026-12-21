# Čtecí Modbus pro RD6006 (UniSoft)

Knihovna používá čisté C++11 bez závislosti na Arduino, dynamické alokaci a sériovém portu. Přenos implementuje rozhraní `Transport`. Poller volá `send` pouze s osmibajtovým požadavkem FC03 a z `receive` odebírá dostupné bajty bez čekání. První dvě čtení jsou společná pro protokoly 7 a 8. Vyžadují model 60062 a identifikátor UniSoft 0x1234.

## Mapa 7

Po čtení 0–3 a 512–513 následují tři bloky ze [základní mapy RD6006](https://github.com/morgendagen/riden-dongle/blob/main/include/riden_modbus/riden_modbus_registers.h). Registry 4–5 nesou znaménko a velikost teploty, 8–14 nastavení, výstupní U/I/P a vstupní napětí, 16–18 základní kód ochrany, režim a výstup. Registr 15 se vynechává. Ochrany mají jen souhrnný kód z registru 16. Nepoužívat nulová pole rozšířených mezí v interní struktuře jako naměřené limity. Ověřeno na RD6006 1.41k s vypnutým výstupem.

## Mapa 8

Jeden cyklus obsahuje šest čtení v uvedeném pořadí.

| První registr (desítkově) | Počet | Význam |
| --- | ---: | --- |
| 0 | 4 | model, 32bitové sériové číslo, verze |
| 512 | 2 | signature 0x1234, verze protokolu |
| 515 | 8 | rozšíření verze, nastavené a měřené U/I, vstupní napětí, výkon |
| 525 | 1 | stav ochran a výstupu, CV/CC |
| 527 | 2 | vnitřní a externí teplota se znaménkem |
| 538 | 8 | nastavení ochran |

Zakódovat lze přesné bloky obou map, původní samostatné čtení 527/1 a dva pevné servisní bloky 920/60 (paměti) a 48/6 (hodiny panelu). Registry 523–524 a 563 jsou záměrně vynechány, jelikož jejich čtení ovlivňuje průměrovací statistiku, respektive příznaky událostí.

| Hodnota | Interpretace |
| --- | --- |
| U, OVP, UVP | 0,01 V za jednotku, v knihovně mV |
| I, OCP, UCP | 0,001 A za jednotku, v knihovně mA |
| P, OPP | 0,01 W za jednotku, v knihovně mW |
| Vnitřní a externí teplota | signed int16, °C |
| ORP, UCPT | surové registry do porovnání s panelem |
| Sériové číslo, výkon a OPP | dvě slova, nejdříve významnější |
| Jednotlivý registr | dva bajty, nejdřív významnější |
| CRC-16/MODBUS | dva bajty, nejdřív méně významný |

UniSoft používá stav v registru 525. Bity 0–3 označují 0 = normální stav, 1 = OVP, 2 = OCP, 3 = OTP, 4 = OPP, 5 = ORP, 6 = UVP, 7 = UCP, 8 = IUVP. Bit 8 udává zapnutí výstupu, bit 9 proudovou regulaci CC (0 je CV). Surová hodnota je dostupná pro diagnostiku.

Externí teplota v mapě 8 pochází z registru 528 (UniSoft reference, s. 79). Jde o jedinou externí sondu, kterou lze použít i k měření teploty baterie. Pole externalTemperatureRead potvrzuje přijetí registru. Příznak externalTemperatureInRange vyjadřuje soulad s rozsahem sondy -10 až 100 °C podle [parametrů RD6006](https://joy-it.net/files/files/Produkte/JT-RD6006-C-B/JT-RD6000-Manual_2023-12-20.pdf), s. 21. Jde o nezávislé příznaky. Výrobce ani příručka UniSoft nedefinují kód odpojeného čidla. Surová hodnota je dostupná i mimo rozsah. Hodnotu v rozsahu nelze použít jako důkaz připojení sondy. Bez fyzického porovnání neznáme přesnou hodnotu registru s odpojenou sondou. V mapě 7 oba příznaky zůstávají false.

Jiné protokoly než 7 a 8 se odmítají. Při výjimce o chybějícím registru se celý vzorek zamítne.

Mapa rozšířených registrů pochází z [RD60xx Custom Firmware Reference](https://github.com/wildekek/rdtech-firmware-unisoft/blob/main/RD60xx%20Custom%20Firmware%20Reference.pdf), oddíl 20, s. 75–80. Měřítka základních hodnot vycházejí z [RD60xx Modbus protocol](https://joy-it.net/files/files/Produkte/JT-PS1440-C-Pro/MODBUS_Protocol_RD60xx_PSxx.pdf), s. 4–5. Použití stejných měřítek v rozšířených registrech je předpoklad pro první porovnání se skutečným RD6006. ORP a UCPT zůstávají surové, dokud nebude ověřeno jejich měřítko. Mapa 8 je ověřena na RD6006 s UniSoftem 1.42.1p bez zátěže. Základní a rozšířené registry se shodly při vypnutém výstupu, nenulové hodnoty pod zátěží zbývá porovnat.

`tick(nowMs)` volejte pravidelně bez čekání. Výchozí klidová mezera rámce je 5 ms (pro 9600 Bd a výše), timeout 250 ms včetně mezery na rozpoznání konce rámce, interval 1000 ms od dokončení cyklu. Bajty poprvé dostupné při uplynutí timeoutu nebo později se vyřadí. Rozhraní poskytuje poslední chybu dokončeného pokusu, čas a pořadí posledního úplně přijatého vzorku. Při chybě zůstane tento vzorek zachován. Neúspěšný pokus vyžaduje před novým cyklem rovněž uplynutí nejméně jednoho timeoutu a ticha na lince. Opožděnou odpověď shodné adresy, funkce a délky nelze u RTU po libovolně dlouhém zpoždění jednoznačně přiřadit k požadavku (rámec nemá identifikátor transakce). Zařízení musí být výhradním klientem linky.

`diagnostics()` vrací počty dokončených cyklů, úspěchů, chyb podle typu Error a poslední/minimální/maximální délku cyklu v ms. Doba běží od prvního pokusu o vyslání do přijetí a ověření úplných odpovědí nebo chyby. Čekání na další cyklus se do ní nezapočítává. Error::None v počítadle značí úspěch. Poslední selhání, registr, výjimka a čas zůstávají k dispozici i po obnově spojení. Časové značky používají stejné 32bitové milisekundy jako tick a přetečení je řešeno modulárním odčítáním. Před prvním dokončeným cyklem jsou doby nulové a před první chybou je lastFailure rovno None.

`SimulatorTransport` poskytuje deterministickou odpověď na stejnou sadu požadavků, kterou zpracuje běžný poller. Výsledný vzorek API se při simulaci získává z RTU rámců s CRC. Simulátor nevyužívá žádný sériový port. Volitelný druhý parametr konstruktoru umožňuje simulaci mapy 7 a třetí parametr hodnotu registru 528 v mapě 8. Testy používají i hodnotu mimo rozsah bez předpokladu konkrétního kódu pro odpojenou sondu.

## Skupinový polling v 0.8.4

Volitelný šestý parametr `Poller(..., splitRates)` je ve výchozím stavu false. Pro fyzickou sestavu na 115200 Bd lze povolit následující rozdělení po prvním úspěšném úplném čtení mapy 8. Protokol 7 i exkluzivní čtení pro ověření zápisů používají původní úplný cyklus.

| Skupina | Perioda | FC03 bloky | Údaje |
|---|---:|---|---|
| Fast | 200 ms | 519/4, 525/1 | Výstupní U/I/P, výstup ON/OFF, CV/CC, stav ochrany |
| Settings | 500 ms | 516/3, 538/8 | Nastavené U/I, vstupní napětí, ochranné prahy |
| Slow | 1000 ms | 0/4, 512/2, 515/1, 527/2 | Identita, verze, interní a externí teplota |

Plánování je od začátku předchozího pokusu skupiny. Při souběhu se odbaví nejvíce opožděná skupina. Mezi skupinami se uvolní vlastnictví linky. Jmenovitá zátěž je 18 požadavků FC03 za sekundu; po chybě zůstává karanténa 250 ms, bez vynucení frekvence. Nové hodnoty se zveřejní po úplném ověření celé skupiny, chybná skupina si uchová poslední dobré údaje a označí je jako neplatné. Změna identity zneplatní všechny skupiny a vyvolá nový úplný cyklus.

`group(PollGroup::Fast/Settings/Slow)` poskytuje validitu, čas poslední dobré skupiny, pořadí, poslední chybu a čítače pokusů, úspěchů, chyb podle typu včetně timeoutu. Úplný cyklus aktualizuje diagnostiku všech tří skupin. `sequence()` a `snapshotTimeMs()` sledují rychlé měření pro telemetrii. `groupFresh()` při zapnutém skupinovém pollingu vyžaduje platný výsledek starý nejvýše 500/1200/2500 ms podle skupiny. `controlFresh()` vyžaduje čerstvost všech tří skupin a ucelenou ověřenou identitu. Data složeného snapshotu vznikají v různých časech, proto se před každým fyzickým příkazem zachovává samostatné úplné ověření.

## Diagnostika hodin panelu

`MemoryReader::readPanelClock` posílá jediné čtení FC03 48/6 podle příručky UniSoft, s. 77. Vyžaduje čerstvý stav RD6006 1.42.1p s protokolem 8 a potvrzeným OFF bez ochrany i nenulových U/I/P. Výsledkem je šest slov roku, měsíce, dne, hodiny, minuty a sekundy. Knihovna očekává úplný rok 2000–2099 a platný gregoriánský kalendář. Sdílí karanténu linky s čtením banky pamětí. Platný rámec ani platné datum samy nepotvrzují správnost času. Na RD6006 s UniSoft 1.42.1p byl v 0.8.2-rc2 potvrzen čtyřmístný rok i shoda data a času s displejem. Zápis hodin používá FC06 pro jednotlivá slova 48–53, v případě změny roku nebo měsíce nejprve nastavuje den na 1. Potvrzuje úplný čas s tolerancí +2 s. Při částečném zápisu nebo nejisté odpovědi hlásí neznámý výsledek; FC16 nebyl doložen.

## Zápisy nastavení v 0.8.3

Výhradně při kompilaci s `RIDEN_WRITE_SETTINGS` pro RD6006 60062, UniSoft 1.42.1p, protokol 8. Před každým FC06 se ověří čerstvý úplný snapshot s odpovídajícím sériovým číslem, OFF bez aktivní ochrany a nulové měřené U/I/P. Povolené adresy a hodnoty kontroluje také UART gate. Výsledek potvrzuje zpětné čtení.

| Registr | Nastavení | Povolená hodnota |
|---|---|---|
| 48–53 | RTC | platný kalendář 2000–2099 |
| 590 | Jazyk | 0–4 |
| 660 | Logo při startu | 0/1 |
| 661 | Jas | 0–5 |
| 720 | Mute | 0/1, 1 znamená ztlumení |
| 889 | Uložení skupiny nastavení | 0x5A11 (display), 0x5A22 (home), 0x5A44 (mute) |
| 922–925 | Aktuální OVP/OCP/OPP M0 | 10 mV, mA, 10 mW (OPP horní/dolní slovo) |
| 926–979 | Předvolby M1–M9, šest slov na slot | U, I, OVP, OCP, OPP HI/LO |

Zdroj mapy: příručka UniSoft, část 20, s. 77, 81, 84, 86–87. Panel dovoluje změnit jednu položku na volání a ukládá celou příslušnou skupinu nastavení; další dříve neuložené změny z panelu v téže skupině mohou být uloženy zároveň. Readback potvrzuje aktuální RAM, nikoli uchování po vypnutí napájení.

Paměťové zápisy vyžadují odpovídající předchozí hodnotu slotu či aktuálních ochran a kontrolují celou banku po operaci. Rozsah U/I je 0–60000 mV (krok 10 mV), 0–6100 mA. OVP/OCP musí být nenulové, nejvýše 62000 mV (krok 10 mV) a 6200 mA, a ne menší než setpoint. OPP lze nastavit na 0 (vypnuta) nebo do 360000 mW včetně (krok 10 mW), při nenulové hodnotě nesmí být nižší než U×I. Pokud původní hodnoty nelze obnovit v těchto mezích, zápis se odmítne. Pro zápis pamětí a ochran nepoužívá knihovna příkazy výběru předvolby; fyzické chování zápisu a přetrvání změn vyžaduje ověření. Při nejednoznačné odpovědi se další změny neposílají.

## Testy na PC

Z kořene repozitáře s CMake a C++11 překladačem:

```sh
cmake -S tests/modbus -B /tmp/riden-modbus-tests
cmake --build /tmp/riden-modbus-tests
ctest --test-dir /tmp/riden-modbus-tests --output-on-failure
```

Na Windows lze místo /tmp použít libovolnou složku pro dočasnou kompilaci mimo Git. Přímý příkaz pro GCC nebo Clang je:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -pedantic -I firmware/lib/RidenModbus/src tests/modbus/test_modbus.cpp firmware/lib/RidenModbus/src/RidenModbus.cpp firmware/lib/RidenModbus/src/RidenSimulator.cpp -o riden-modbus-tests
```
