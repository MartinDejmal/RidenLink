# Místní paměti RD6006 (M0 až M9)

RidenLink 0.7.0 čte paměti rozšířené mapy UniSoft 8 pro model 60062, ověřenou verzi 1.42.1p (registr 3 = 142, rozšíření 515 = 0x7001). M0 podle protokolu představuje aktuální nastavení. M1 až M9 obsahují paměťové předvolby.

## Registry

[RD60xx Custom Firmware Reference](https://github.com/wildekek/rdtech-firmware-unisoft/blob/main/RD60xx%20Custom%20Firmware%20Reference.pdf), oddíl 20, str. 78 a 87. Převody vycházejí z rozlišení RD6006 v [RD60xx Modbus protocol](https://joy-it.net/files/files/Produkte/JT-PS1440-C-Pro/MODBUS_Protocol_RD60xx_PSxx.pdf) a z rozšířené mapy v [CONTROL.md](CONTROL.md).

| Registr pro M[n] | Hodnota | Převod |
| --- | --- | --- |
| 920 + 6*n | U set | × 10 mV |
| 921 + 6*n | I set | mA |
| 922 + 6*n | OVP | × 10 mV |
| 923 + 6*n | OCP | mA |
| 924 + 6*n | OPP horní slovo | společně s dolním |
| 925 + 6*n | OPP dolní slovo | spojená hodnota × 10 mW |

Rozšířený blok 920–979 obsahuje všech deset pamětí včetně OPP. Nulová hodnota některé ochrany se při čtení zachovává.

Při předchozí kontrole skutečného RD6006 s verzí 1.42.1p byly všechny registry 920–979 přečteny v menších blocích po nejvýše osmi slovech. Nové čtení používá FC03, první registr 920, počet 60. Očekávaná odpověď má 125 bajtů a je v mezích Modbus RTU (125 registrů na požadavek). Čtení celého bloku prošlo na fyzickém RD6006 v obou kandidátech i ve stabilní 0.7.0.

## Transport

MemoryReader vyžaduje čerstvý ověřený Snapshot s odpovídající identitou zařízení a výhradní vlastnictví transportu. Úspěšnou odpověď ověřuje podle adresy, funkce, délky, CRC a převoditelnosti výkonu do uint32_t. Výsledek poskytuje všech deset pamětí najednou. Chybný nebo neúplný rámec zachová dříve předanou strukturu MemoryBank.

Před požadavkem musí být linka klidná alespoň 5 ms, odpověď má časový limit 250 ms. Po chybě se zpracují přebytečná a opožděná data a před vrácením vlastnictví UART uplyne další celé okno 250 ms. Pokud linka zůstane aktivní, readyForHandoff() vrátí false. recover() může zkusit znovu čekat na ticho, aniž vysílá požadavek. Volá se při výhradním vlastnictví UART.

Povolen je pouze určený čtecí blok FC03. Paměť neslouží jako příkaz ani jako oprávnění k nastavení, výběru předvolby či povolení výstupu.

## Ověření

    cmake -S tests/modbus -B /tmp/ridenlink-modbus
    cmake --build /tmp/ridenlink-modbus
    ctest --test-dir /tmp/ridenlink-modbus --output-on-failure

Nativní test ověřuje simulovaných deset pamětí včetně M0 a nenulového horního slova OPP, zamítnutí mapy 7, přesnou FC03 adresu a počet, CRC, výjimku Modbus, ztracenou, pozdní, zkrácenou i příliš dlouhou odpověď, přetečení převodu a časovače a karanténu při trvalém šumu. Firmware používá stejný SimulatorTransport. Dne 21. 12. 2026 obsluha potvrdila shodu s tabulkou předvoleb na panelu UniSoft 1.42.1p. Při OFF na hlavní obrazovce krátce stiskněte MEM a poté SHIFT. Pro pouhé zobrazení nevybírejte číslo ani ENTER.
