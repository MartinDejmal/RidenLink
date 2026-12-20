# E6 · Model a simulované řízení RD6006

Stav 20. 12. 2026. Původní knihovna [ControlPolicy](../firmware/lib/ControlPolicy/src/) je model rozhodování pro simulaci na PC. Výsledek E6a ověřuje hranice, oprávnění a životní cyklus příkazů. Model E6a byl rozšířen o řadič 0.6.0-dev s emulovaným zápisovým transportem. Historický popis simulace. Pro skutečný přístroj platí [rc2](RC2.md).

## Podklady a hranice

Na RD6006 s UniSoftem 1.42.1p je při vypnutém výstupu ověřena mapa 8. Základní dokumentace RD6006 udává krok napětí 0,01 V a proudu 0,001 A. Dokumentace UniSoft popisuje stav ochran i aktuální hodnoty OVP, OCP a OPP v rozšířené mapě. Zdrojové podklady jsou [RD60xx Modbus protocol, str. 4–5](https://joy-it.net/files/files/Produkte/JT-PS1440-C-Pro/MODBUS_Protocol_RD60xx_PSxx.pdf) a [RD60xx Custom Firmware Reference, oddíl 20, str. 78–80](https://github.com/wildekek/rdtech-firmware-unisoft/blob/main/RD60xx%20Custom%20Firmware%20Reference.pdf).

Meze simulátoru platí pouze pro fiktivní zátěž. Napájení a připojenou zátěž musí obsluha posoudit samostatně.

Následující omezení jsou návrhová pravidla E6a, zatím ověřená pomocí nativních testů.

| Položka | Pravidlo |
| --- | --- |
| Identita | RD6006 60062, protokol 8, konkrétní nenulové sériové číslo. |
| Jednotky | U v celých mV (násobek 10), I v celých mA, P a OPP v celých mW. |
| Limity zátěže | Konfigurace obsahuje konkrétní nenulové loadId, tři nezávislé kladné meze U, I, P zátěže a kladný nezávislý výkonový limit sestavy `assemblyPowerMw`. Bez úplné konfigurace model nepřipustí Set ani Enable. |
| Limit napětí | Menší z 28000 mV a maximálního napětí konkrétní zátěže. |
| Limit proudu | Menší z 4000 mA a maximálního proudu konkrétní zátěže. |
| Limit výkonu | Menší z výslovných maximálních výkonů zátěže a celé sestavy. Součin požadovaného U×I v mikrowattech nesmí překročit tento limit v mW vynásobený 1000. |
| Ochrany | Kód ochran 0, nenulové OVP/OCP/OPP v mezích zátěže a sestavy. Požadované U/I/U×I nesmějí přesahovat OVP/OCP/OPP. |
| Set | Pouze při vypnutém výstupu. Nulové setpointy lze nastavit. |
| Enable | Samostatný výslovně potvrzený příkaz, nenulové U a I, předchozí ověřený Set a stejný aktuální setpoint, napěťová a proudová mez, výkonová mez a stav. |
| Disable | Samostatný výslovně potvrzený příkaz. Čerstvá identita a stav jsou povinné. Funkce je dostupná při aktivní ochraně, nejasném výsledku i bez limitů zátěže. Při už vypnutém výstupu se provede jen kontrola bez požadavku na změnu. |
| Paměti | Funkce Memory se bezpodmínečně odmítá. |
| Čerstvost | Vzorek je validní a mladší než 3000 ms. Pořadí revizí monotónně roste, čas novějšího vzorku nesmí být starší. Stejná revize označuje shodný stav a shodný čas. |

Mapu 7 model řízení zamítne, protože neposkytuje doložené čtení všech aktivních mezí. Nulové ochrany se neschvalují a model je sám nepřenastavuje. Ostatní ochrany UniSoftu mohou zasáhnout a jejich stav musí být při čtení potvrzen.

## Oprávnění a příkazy simulátoru rc1

Pro rc2 platí [nové zadání přístupu](RC2.md). Tabulka níže popisuje stávající model rc1.

Role předává důvěryhodná obslužná vrstva na základě už ověřené identity klienta.

| Role | Set | Enable / Disable | Reconcile |
| --- | --- | --- | --- |
| ReadOnly | ne | ne | ne |
| Set | ano | ne | ne |
| Enable | ne | ano | ne |
| SetAndEnable | ano | ano | ano |

Každý nový příkaz má nenulové ID, epocha startu jej váže na aktuální instanci modelu. Pořadí ID je globálně rostoucí v rámci instance. Toto globální ID je interní. ControlController jej přiděluje z vlastního čítače a v auditu se vrací k původnímu ID klienta. Již použité ID, včetně odmítnutého souběžného příkazu Busy, se znovu nepoužije. Restart musí vytvořit odlišnou nenulovou epochu. Fronta ani potvrzení Set se mezi starty nepřenášejí.

Request obsahuje také action, expectedRevision a konkrétní loadId. Set a Enable nesou požadované U a I v přesných celých jednotkách. Pro Enable, Disable a Reconcile je nutné explicitní potvrzení akce v poli explicitEnable. Disable a Reconcile používají nulová požadovaná U/I. Disable přijme loadId 0 nebo ID známé zátěže, Reconcile vyžaduje shodu s konfigurací.

## Životní cyklus v simulaci

Jeden vlastník volá metody modelu postupně na základě aktuálních pozorování.

1. submit(request, observed, nowMs) ověří oprávnění, epochu, nové ID, aktuální revizi, limity, ochrany a stav. Accepted vytvoří právě jeden čekající příkaz. Další příkaz v té době končí Busy.
2. dispatch(immediatelyBefore, nowMs) použije opět čerstvý vzorek. Připouští stejnou nebo novější revizi, pokud se shodují identita, setpointy, meze ochran, ochranný stav a výstup. Změna místním ovládáním příkaz ukončí, aniž by vůbec dospěl k provedení. Accepted v tomto kroku znamená jediné povolení k provedení simulované akce.
3. Simulátor provede pouze povolenou akci ve vlastním paměťovém modelu.
4. complete(acknowledgement, observed, nowMs) vyžaduje čerstvý vzorek z novější revize než při dispatch, čas vzorku musí být nejméně čas skutečného dispatch. Při shodné milisekundě musí pořadí doložit novější revize. Zpětný či nejednoznačný čas nedokládá potvrzení. Při kladné odpovědi a odpovídajícím potvrzeném stavu vrátí Applied. Jednoznačně odmítnutý příkaz se shodným nezměněným stavem vrátí Rejected.
5. Ztracené potvrzení, opožděné potvrzení, neplatný vzorek nebo nesoulad čteného výsledku vedou k Uncertain. Stejné ID příkaz znovu nepovolí. Fronta ani provedení nepokračují automaticky.
6. Reconcile je nový výslovně potvrzený příkaz role SetAndEnable, ověřený čerstvým vzorkem novějším než při nejasném výsledku. Vyžaduje normální stav ochran a vypnutý výstup. Uzavře nejistotu a vyžádá si nový ověřený Set před dalším Enable.

Čekání ve frontě a potvrzení po dispatch mají hranici 3000 ms. Volání expire(nowMs) ukončí prošlou frontu bez provedení se Stale. Prošlé čekání na potvrzení uzavře jako Uncertain. Přetečení milisekund je ošetřeno modulárním odčítáním. Rozdíl časů větší nebo roven polovině rozsahu 32bitového časovače je pro chronologické porovnání nejednoznačný a odmítá se. Nové submit také kontroluje uplynutí případné předchozí operace.

lastAudit zahrnuje i odmítnuté pokusy, lastCompletionAudit uchovává poslední ukončený přijatý příkaz. Oba záznamy obsahují epochu, ID, akci, roli, setpointy a loadId, výsledek, čas a revizi pozorování. Jedná se o dostupný poslední záznam v RAM. Dlouhodobý audit vyžaduje, aby obslužná vrstva při každém výsledku odpovídající záznam převzala a uložila.

## Řadič 0.6.0-dev / rc1 nad omezeným transportem

[ControlController](../firmware/lib/ControlPolicy/src/ControlController.h) spojuje model s abstraktním synchronním transportem `ControlTransport`. V testovacím sestavení ESP jej lze adaptovat na lokální emulátor. Transport smí provést jen Set, Enable a Disable. Řadič nepřistupuje k UART ani síti a běžné sestavení firmware nemá povolený zápisový transport.

- Jedna instance obsluhuje jednu epochu a jedno konkrétní nastavení mezí. Server při startu vytvoří odlišnou nenulovou epochu. Pro fyzické nasazení je nutný zdroj epochy odolný proti opakování i výpadku napájení. Fronta ani předchozí doklad Set se neobnovují.
- `registerClient(id, role)` registruje nejvýše osm stabilních nenulových identit. Registrace se provádí z důvěryhodné konfigurace serveru, nikoli z dat požadavku. Při změně oprávnění je nutné vytvořit novou instanci řadiče s novou epochou. `submit` přijímá `ClientIdentity`, kterou server vytvoří až po ověření klienta a chráněného kanálu. Role v `Request` je ignorována.
- Každá identita drží vlastní monotonní čítač požadavků v aktuální epoše. Po přijetí autentizované identity se platné ID spotřebuje také při odmítnutí, Busy či OTA. Invalidní epocha ani neověřená identita nespotřebují ID. Interně řadič čísluje operace samostatně a původním ID tedy klient neblokuje čítač jiného klienta.
- `refresh()` provede kompletní nové čtení a při úspěchu přidělí vyšší revizi a čas dokončení. Při chybě nebo čtení trvajícím alespoň 3000 ms zneplatní stav. `submit()` ověří očekávanou revizi posledního vzorku a čas. Server má publikovat čerstvost stavu a po vypršení platnosti ji znovu spočítat z hodin a `sampledAtMs`.
- `process()` před provedením znovu čte zařízení, ověří pozorování i případný konflikt zjištěný mezitím, a pouze pak předá jednu povolenou akci transportu. Následuje další nezávislé čtení při libovolném výsledku transportu. Unknown, nejasná změna, timeout či neplatný nový vzorek vede do Uncertain. Částečný zápis transport značí Unknown a nesmí pokračovat ani opakovat operaci. Řadič v tomto stavu nepovolí nový Set nebo Enable. Opožděné odpovědi nesmí být transportem přiřazeny k novému požadavku.
- `setOtaActive(true)` zruší čekající příkaz jako Busy, zneplatní doklad ověřeného Set i stav a odmítne další ověřené požadavky. Po skončení OTA je nutný nový refresh. Vlastní ESP obsluha zajišťuje jediného vlastníka řadiče, včetně OTA signálu. Pokud již běží synchronní volání transportu, skutečný začátek OTA musí počkat na jeho návrat a readback. Vstupy z jiných úloh musí být serializovány a žádné callbacky nesmí současně měnit řadič.
- Audit obsahuje ID ověřené identity, původní ID požadavku, epochu, revizi, akci, skutečnou roli, zadání, výsledek a čas. `lastAudit` a `lastCompletionAudit` jsou v RAM. Volitelný `AuditSink` dostane každý výsledek a umožní jeho uložení bez přihlašovacích údajů. Neověřený klient má v auditu ID 0.

### Původní návrh ověření identity na LAN do rc1, nahrazený pro rc2

Server musí oddělit čtecí, nastavovací a výstupové údaje do samostatně spravovaných identit a respektovat tabulku rolí. `secureChannel` je výsledek serverového ověření zabezpečení kanálu. Má být pravdivý až při ověřeném a šifrovaném spojení mezi klientem a důvěryhodnou obsluhou, například HTTPS se správně ověřeným certifikátem. Samotné HTTP Basic na nešifrované LAN ani požadovaná role v JSON tuto podmínku nesplní. Při chybě ověření se příkaz odmítne, aniž by se dostal k transportu. Přístup k čtení nesmí odvodit oprávnění k Set či Enable. Před nasazením je třeba ověřit bezpečné uložení a obnovu údajů a u webové relace vazbu na původ požadavku a ochranu proti CSRF. Dokud tyto podmínky nejsou splněny v reálném sestavení, zápisové funkce musí zůstat vypnuté. V emulátoru lze identity dodat přímo z testovací obsluhy.

## Ověření

Z čistého klonu na PC s CMake a C++11 překladačem. Sestavovací složku umístit mimo pracovní strom Gitu.

```sh
cmake -S tests/control -B /tmp/ridenlink-control
cmake --build /tmp/ridenlink-control
ctest --test-dir /tmp/ridenlink-control --output-on-failure
```

Na Windows použít libovolnou dočasnou cestu. Testy ověřují role, potvrzení, zakázané paměti, minima obou mezí U/I, přesný krok a výkon bez zaokrouhlování, samostatný výkonový limit sestavy, ochrany, platnost, chronologii pozorování i potvrzení po dispatch, frontu, opakování, konflikt revize i místního ovládání, potvrzení nové revize, ztracené potvrzení, vypnutí při ochraně, znovupovolení po Reconcile, timeout, restart a přetečení časovače. Původní nativní CMake/Ninja test s GCC 5.1.0, C++11 a kontrolami -Wall -Wextra -Werror -pedantic prošel 1/1. Rozšířený nativní test včetně výkonové meze sestavy a chronologie vzorků prošel s MSVC 14.44, /W4 /WX a aktivními asercemi.

Samostatný test `control-controller` ověřuje dva klienty se stejnou revizí a nezávislými ID, odmítnutí čtecí identity i podvržené role, blokaci při OTA, nové čtení před a po provedení, ztracené potvrzení, pozdní potvrzení, chybný vzorek, konflikt s panelem, mezilehlou zaznamenanou změnu, restart a audit. Integrační test `control-simulator` ověřuje i kompletní spojení s WriteSession nad Modbus emulátorem, timeout 512 při startu, ztracené potvrzení druhého zápisu a samostatné ON/OFF po Reconcile a novém Set. Nativní CMake s MSVC 14.44, C++11 a aktivními asercemi ověřil všechny tři testy (3/3). Nové testy běží s `/W4 /WX`.

## Před skutečným řízením

Je třeba fyzicky potvrdit vhodnou zátěž a její výkonový limit, nezávislý výkonový limit celé sestavy, aktualizaci a přesnost aktivních ochran na konkrétní verzi UniSoftu, zpětné čtení a chování při souběhu místního ovládání. Shoda dvou pozorovaných stavů nemůže odhalit mezilehlou změnu, kterou zařízení nebo obsluha vrátili před dalším čtením. Z modelu proto nelze odvodit atomickou transakci na skutečném RD6006. Rovněž výpadek sítě, restart ESP či Uncertain nepředstavují potvrzené vypnutí výstupu. Fyzické zkoušky a skutečný mechanismus příkazů mají samostatnou etapu E6.
