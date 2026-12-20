# Omezený zápisový transport RD6006 · zkušební sestavení 0.6.0

Od rc2 používá `WriteSession` podle sestavení simulovaný nebo fyzický transport. Na UART je jediným vlastníkem čtení i zápisu. V režimu full jsou povolené FC06 jen pro registry 8, 9 a 18. Po potvrzení ON/OFF čeká ESP 450 ms před kontrolním odečtem, protože stavový bit předbíhá měřené hodnoty. Nejasný výsledek se nikdy automaticky neopakuje. Viz [přejímka](RC2.md).

## Ověřené podklady

Základní dokumentace RD6006 popisuje FC06 a identickou osmibajtovou odpověď, měřítka U/I a hodnoty OFF/ON. UniSoft reference oddíl 20 označuje registry 8, 9 a 18 pro čtení i zápis. Rozšířené registry 516, 517 a 525 poskytují pouze čtení. Potvrzený servisní snímek `local/unisoft/final142-0.json` má model 60062, základní verzi 142, rozšíření 0x7001 a mapu 8. Odkazy na [RD60xx Modbus protocol, str. 2 a 4](https://joy-it.net/files/files/Produkte/JT-PS1440-C-Pro/MODBUS_Protocol_RD60xx_PSxx.pdf) a [RD60xx Custom Firmware Reference, str. 75–80](https://github.com/wildekek/rdtech-firmware-unisoft/blob/main/RD60xx%20Custom%20Firmware%20Reference.pdf).

| Akce | Zápis FC06, adresy desítkově | Hodnota | Zpětné čtení FC03 |
|---|---:|---|---|
| U-SET | 8 | mV / 10, přesný krok 10 mV | 516 |
| I-SET | 9 | mA, krok 1 mA | 517 |
| Výstup OFF | 18 | 0 | 525 bit 8 |
| Výstup ON | 18 | 1 | 525 bit 8 |

Pro řízení je podporován model 60062, nenulové sériové číslo, verze 142, mapa 8 a rozšíření 0x7001. Před změnou se musí shodovat identita, výstup, nastavení, stav a čtené ochrany. Pro SET při OFF platí meze 60 V a 6 A a aktivní omezení OVP, OCP a OPP. Nulové OPP znamená chybějící výkonovou ochranu. Maximální hodnoty modulu nezaručují výkon instalace.

FC16 základní dokumentace podporuje obecně. Atomické provedení obou změn na UniSoftu 1.42.1p ověřeno nebylo. Set proto používá samostatné FC06, případný pokles jedné veličiny provede před zvýšením druhé. Po prvním zápisu se vyžaduje nový úplný vzorek a shoda stavu. Při nejasném výsledku se další zápis neprovede. Po částečné změně se vrací `Unknown` i tehdy, byla-li druhá změna výslovně odmítnutá. Změny se samy nevracejí a nepotvrzený zápis se neopakuje.

Dokumentace UniSoft uvádí paměťovou buňku 0 jako aktuální nastavení, události ukládání a konfiguraci chování výstupu při startu. Neurčuje přesný okamžik a podmínky persistence FC06 pro 8, 9 a 18 na této konkrétní verzi. Trvalost změn přes restart je předmětem pozdější fyzické zkoušky. Zkušební relace nepracuje s paměťovými buňkami ani nastavením startu.

## Odpovědi a časování

- Kladné potvrzení FC06 vyžaduje přesnou shodu celého rámce včetně CRC. Následuje nový kompletní vzorek.
- Platná odpověď 0x86 s kódem výjimky 1–3 a nezměněný nový vzorek dovolí označit první změnu jako `Rejected`.
- Poškozený, neúplný, odlišný nebo opožděný rámec, ztracené potvrzení a nesouhlas čtení dávají `Unknown`. I při ztraceném potvrzení se relace pokusí o nové čtení, ale výsledek neoznačí za úspěšný.
- Odpověď v emulovaném čase má limit 250 ms, ukončení rámce vyžaduje mezery 5 ms. Při nejistotě se vyprázdní vstup ještě v dalším 250ms okně. Skutečné Modbus RTU nedává možnost jednoznačně spárovat libovolně opožděný rámec s transakcí. Čtecí bloky také netvoří atomický snímek.

## Timeout registru 512 při startu

V 0.5.0 byl při startu zaznamenán jeden timeout na čtení 512–513. Toto je blok identifikace UniSoftu v druhém kroku FC03, jeho výpadek znamená neúplnou identitu. Samotný timeout nedokládá příčinu (přechodový stav při startu, linka či časování). Nová relace v testu simuluje ztrátu právě této odpovědi a ověří `Error::Timeout`, registr 512, žádný zápis a úspěšné nové čtení. Skutečný záznam z 0.5.0 je v [ROADMAP](ROADMAP.md). Pro případnou fyzickou zkoušku je třeba zaznamenat čas od zapnutí do prvního dotazu, rozdíl mezi odpověďmi na 0–3 a 512–513, četnost a obnovu komunikace. Změna produkčního timeoutu nyní není doložena.

## Nativní ověření

```sh
cmake -S tests/modbus -B /tmp/ridenlink-modbus
cmake --build /tmp/ridenlink-modbus
ctest --test-dir /tmp/ridenlink-modbus --output-on-failure
```

MSVC 14.44, C++11 model, 2/2 CTest. Testy zahrnují původní FC03, výchozí OFF, chybnou granularitu, změnu z panelu mezi vzorkem a akcí, neplatnou mapu, samostatné ON/OFF, odmítnutí, částečnou změnu, ztrátu potvrzení, opožděný rámec, změněné echo, chybnou adresu/funkci/CRC, nadbytečné bajty, zkrácený rámec a nesoulad readback. Zkouška s fyzickým zdrojem zatím neproběhla.
