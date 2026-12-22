# Laboratorní protokoly · RidenLink 0.9.0

Volitelné síťové služby pro RD6006 poskytují odečty ze stejné vyrovnávací paměti jako HTTP. SCPI používá TCP 5025, Modbus TCP port 502. Nemají přístup k UART ani k metodám ovládání zdroje.

Obě služby jsou při prvotní instalaci vypnuté. Správce je může samostatně povolit v nastavení při ověřeném vypnutém výstupu. Konfiguraci lze načíst přes `GET /api/v1/protocols`, k její změně slouží autorizovaný `PUT /api/v1/protocols` s potvrzením a předchozími hodnotami. Při síťové rekonfiguraci, aktualizaci a mimo dokončenou instalaci se listenery zastaví.

Protokoly poskytují nešifrované čtení každému síťovému klientovi, který může uvedené porty dosáhnout. Povolení obou služeb proto zpřístupňuje měřené hodnoty i identitu přístroje v připojené síti. V režimu vypnuto příslušný port neposlouchá.

Každý port na ESP připouští jedno spojení současně. Neaktivní relace skončí po 60 s a neúplný rámec po 3 s. Chybná odpověď, odmítnuté příkazy a počty klientů či požadavků jsou v diagnostice. Služby se obsluhují s omezeným rozpočtem práce mezi HTTP požadavky a odečty UART.

## SCPI (raw TCP SOCKET)

Jeden řádek ASCII zakončený LF, volitelně CRLF. Hlavičky lze psát malými i velkými písmeny. Maximální délka řádku je 128 bajtů před LF. Dlouhý řádek a neplatné řídicí bajty ukončí spojení. Spojené příkazy oddělené středníkem se odmítají. Po více příkazech v jednom TCP segmentu se každý řádek vyhodnotí samostatně.

| Dotaz | Odpověď |
|---|---|
| `*IDN?` | `RidenLink,RD6006,<sériové číslo desítkově>,<verze firmwaru>` |
| `MEAS:VOLT?` | Měřené výstupní napětí, V |
| `MEAS:CURR?` | Měřený výstupní proud, A |
| `MEAS:POW?` | Měřený výstupní výkon, W |
| `VOLT?` | Zadané napětí, V |
| `CURR?` | Zadaný proud, A |
| `OUTP?` | `0` vypnuto, `1` zapnuto |
| `OUTP:MODE?` | `OFF`, `CV`, `CC` nebo `PROT` (aktivovaná ochrana) |
| `SYST:ERR?` | Odebere nejstarší položku fronty chyb |

Měřené i nastavené veličiny se vrací v základních jednotkách s pevnou tečkou a třemi desetinnými místy. Odpovědi jsou zakončené LF. Také lze použít plné varianty `MEASURE:VOLTAGE?`, `MEASURE:CURRENT?`, `MEASURE:POWER?`, `VOLTAGE?`, `CURRENT?`, `OUTPUT?`, `OUTPUT:MODE?` a `SYSTEM:ERROR?`.

Fronta osmi chyb je samostatná pro každé TCP spojení. Při přeplnění nahradí poslední položku chyba `-350,"Queue overflow"`. Prázdná fronta vrací `0,"No error"`. Při odmítnutém příkazu bez dotazníku klient nedostane řádkovou odpověď, chybu zjistí přes `SYST:ERR?`. Neznámý dotaz nebo chybná syntaktická konstrukce obsahující dotazník vrátí `ERROR` a chybu `-113,"Undefined header"` nebo `-102,"Syntax error"`. Zakázaný příkaz zapíše `-203,"Read-only interface"`.

Chybějící či zastaralé hodnoty vrátí `NAN` a zařadí `-230,"Data corrupt or stale"`. ESP vyžaduje čerstvý ověřený snímek všech tří skupin odečtů dle [dokumentace polleru](../firmware/lib/RidenModbus/README.md#skupinový-polling-v-084). Protokol nikdy čekáním nevyvolá nový fyzický odečet. Fronta chyb zůstává čitelná i při nedostupném přístroji.

Příklad PyVISA přes backend pyvisa-py:

```python
import pyvisa

rm = pyvisa.ResourceManager("@py")
with rm.open_resource("TCPIP0::192.168.1.50::5025::SOCKET") as psu:
    psu.timeout = 2000
    psu.read_termination = "\n"
    psu.write_termination = "\n"
    print(psu.query("*IDN?"))
    print(psu.query("MEAS:VOLT?"))
    print(psu.query("SYST:ERR?"))
```

Nahraď adresu IP zdroje. VXI-11 v této etapě není implementován.

## Modbus TCP

Jedinou podporovanou funkcí je FC03 Read Holding Registers. TCP MBAP má protokol ID 0, délku 2 až 254 bajtů (včetně Unit ID). RidenLink používá jednotku 1. Identifikátor transakce a jednotky zachovává v odpovědi. FC03 dovoluje 1 až 125 registrů, jejich rozsah musí být celý zahrnut v této mapě. Adresy v tabulce jsou nulově založená čísla registrů přenášená v PDU, bez posunu 40001. Pořadí slov u 32bitové hodnoty je horní, dolní. Následující tabulka je pevný seznam hodnot dostupných z cache.

| Registr | Skupina | Význam | Měřítko slova |
|---:|---|---|---|
| 0 | slow | Model RD6006 | 60062 |
| 1–2 | slow | Sériové číslo | HI/LO uint32 |
| 3 | slow | Verze firmware UniSoft | 142 = 1.42 |
| 4–5 | slow | Znaménko a velikost interní teploty | 0 kladná/1 záporná, °C |
| 8 | settings | Zadané napětí | 0,01 V |
| 9 | settings | Zadaný proud | 0,001 A |
| 10 | fast | Měřené napětí | 0,01 V |
| 11 | fast | Měřený proud | 0,001 A |
| 12–13 | fast | Měřený výkon | HI/LO uint32, 0,01 W |
| 14 | settings | Vstupní napětí | 0,01 V |
| 16 | fast | Kód základního stavu ochran | 0 normální, 1 OVP/UVP, 2 OCP/OPP/ORP, 3 OTP |
| 17 | fast | Režim | 0 CV, 1 CC |
| 18 | fast | Stav výstupu | 0 OFF, 1 ON |
| 512 | slow | Značka UniSoft | 0x1234 |
| 513 | slow | Verze protokolu | 7 či 8 |
| 515 | slow | Rozšíření verze firmware | 0x7001 = .1p |
| 516 | settings | Zadané napětí | 0,01 V |
| 517 | settings | Zadaný proud | 0,001 A |
| 518 | settings | Vstupní napětí | 0,01 V |
| 519 | fast | Měřené napětí | 0,01 V |
| 520 | fast | Měřený proud | 0,001 A |
| 521–522 | fast | Měřený výkon | HI/LO uint32, 0,01 W |
| 525 | fast | Úplný stav UniSoft | spodní 4 bity ochrana, bit 8 ON, bit 9 CC |
| 527 | slow | Interní teplota | int16 °C |
| 528 | slow | Externí teplota | int16 °C |
| 538 | settings | OVP | 0,01 V |
| 539 | settings | OCP | 0,001 A |
| 540–541 | settings | OPP | HI/LO uint32, 0,01 W |
| 542 | settings | ORP | surová hodnota mapy UniSoft |
| 543 | settings | UVP | 0,01 V |
| 544 | settings | UCP | 0,001 A |
| 545 | settings | UCPT | surová hodnota mapy UniSoft |

Registry od 515 výše vyžadují protokol 8. Hodnota externí teploty 528 musí mít příznak úspěšného odečtu a být v rozsahu -10 až 100 °C. Samotná hodnota nepotvrzuje přítomnost sondy. Základní kód ochrany 16 zachovává kompatibilní zobrazení, plný stav je v 525.

Podklady k mapě a převodům jsou v [dokumentaci RidenModbus](../firmware/lib/RidenModbus/README.md). Adresy s vedlejším účinkem, kalibrace, paměti, RTC a nastavovací příkazy se síťovým protokolům nezpřístupňují.

| Kód výjimky | Význam |
|---:|---|
| 0x01 | Nepovolená funkce, včetně všech zápisů FC06/FC16 |
| 0x02 | Registr mimo mapu nebo neplatný rozsah adres |
| 0x03 | Neplatná délka požadavku FC03 či počet registrů |
| 0x04 | Nedostupná, neplatná nebo zastaralá cache |
| 0x0B | Nepodporovaná Unit ID |

FC03 přes více skupin vyžaduje dostupnost všech dotazovaných hodnot. Pokud jsou data zastaralá, selže celý požadavek bez částečných slov. Špatná hlavička MBAP (protokol nebo délka mimo rozsah) spojení ukončí. Rozdělené a navazující TCP rámce se zpracují podle délky MBAP, bez RTU CRC.

Příklad pymodbus (API současné řady 3.x s parametrem `device_id`):

```python
from pymodbus.client import ModbusTcpClient

with ModbusTcpClient("192.168.1.50", port=502, timeout=2) as client:
    result = client.read_holding_registers(519, count=4, device_id=1)
    if result.isError():
        raise RuntimeError(result)
    u, i, hi, lo = result.registers
    print(u / 100, i / 1000, ((hi << 16) | lo) / 100)
```

## Nativní test a simulovaný socket server

Na počítači s CMake a C++11:

```sh
cmake -S tests/protocols -B /tmp/riden-protocols
cmake --build /tmp/riden-protocols
ctest --test-dir /tmp/riden-protocols --output-on-failure
```

Pod Linuxem vznikne rovněž `/tmp/riden-protocols/riden-protocol-server`. Jeho spuštěním se otevřou **pouze loopback** porty 15025 (SCPI) a 1502 (Modbus TCP). Server poskytuje statický vzorek a používá stejné čisté C++ parsery jako firmware. Parametr `--stale` nastaví nedostupnost všech skupin. Server nemá žádný přístup k hardwaru. Příklady výše lze zkusit s IP 127.0.0.1 a těmito porty. Server ukončíte Ctrl+C.

Testy zahrnují rozdělené TCP rámce, velikosti, identifikátory transakcí, odmítnuté zápisy, neplatné registry, stale data, izolaci a přeplnění fronty chyb a skupinovou platnost. Nativní testy kontrolují parser a převody dat. Síťovou přejímku na skutečné sestavě je třeba ověřit při souběhu s HTTP, Desktopem a MCP dle [etapy 0.9.0](ETAPY.md#v090).

## Přejímka 0.9.0-rc1

Simulace v Linuxu prošla s PyVISA 1.16.2, pyvisa-py 0.8.1 a pymodbus 3.16.3. Následující příkaz spouští vlastní server pouze na loopbacku. Test obsahuje záměrné pokusy o zápis výhradně proti této simulaci.

```sh
python3 tests/protocols/clients.py /tmp/riden-protocols/riden-protocol-server
```

Oba klienti dokončili souběžně po 250 čteních, odmítli zápisy a rozpoznali zastaralá data. Další dvě spojení s neúplným rámcem server ukončil po vypršení limitu, původní relace zůstaly funkční. Samostatný běh nad místními sockety dokončil 700 + 700 čtení za 70 s a ukončil neaktivní relaci. Test adaptérů ESP se simulovanými sockety ověřil limit jednoho klienta na službu, nedostatek místa pro odpověď, přetečení časovače, zastavení služeb před restartem a výchozí stav OFF.

Podepsané obrazy prošly kontrolou instalačního profilu a veřejného klíče. Desktop byl sestaven pro Windows a Linux x64. V prostředí Windows prošly testy skrytého okna, restartu profilů a instalačního průvodce se simulovaným ESP. Následné fyzické zkoušky a výsledky RC2 jsou v [protokolu přejímky](QA-090.md).

## Diagnostika od 0.9.0-rc3

Správce načte údaje přes GET /api/v1/protocols. Čítače jsou kumulativní od startu ESP a pokračují i po vypnutí a zapnutí služby. Pro samostatný test odečti hodnoty před začátkem a po konci. Pole mají předponu scpi_ nebo modbus_. Hodnota accepted udává počet přijatých spojení a queries počet připravených odpovědí včetně odpovědí s chybou.

Souhrnný údaj errors sčítá následující události. Jeden dotaz může způsobit více událostí, například zastaralý vzorek a následně chybu odesílání.

|Přípona|Událost|
|---|---|
|bind|Port se nepodařilo otevřít.|
|vanished|Nový klient už nebyl připojený při převzetí spojení.|
|busy_same|Obsazený port odmítl další spojení ze stejné IP adresy.|
|busy_other|Obsazený port odmítl spojení z jiné IP adresy.|
|incomplete|Spojení zaniklo během přenosu neúplného rámce před limitem.|
|timeout|Neúplný rámec dosáhl limitu tří sekund.|
|invalid|Chybný nebo odmítnutý příkaz, rámec či požadavek.|
|stale|Čtení selhalo kvůli nedostupným nebo starým datům.|
|send|Odpověď se nepodařilo odeslat celou.|

Porovnání IP probíhá v okamžiku odmítnutí. V diagnostice se žádné adresy klientů neukládají. Odmítnutí druhého klienta nevloží chybu do fronty SYST:ERR? primárního spojení. Běžné uzavření prázdné neaktivní relace po minutě se do errors nezahrnuje.
