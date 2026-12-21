# Verze RidenLinku a přejímka

Stabilní vydání [0.8.2](RELEASE-082.md) zahrnuje firmware, desktop a čtecí MCP. [Podrobný plán etap a podmínky přejímky](ETAPY.md) navazují na [původní plán E0–E8](PLAN.md). Další etapou je [nastavení přístroje a paměti](ETAPY.md#v083).

| Verze | Cíl a výsledek | Co ještě ověřit |
| --- | --- | --- |
| 0.4.0 | Čtení UART, web, statistiky a historie. Zkouška CV pod zátěží, dvě změny stavu, bez chyb při 635 cyklech. | Noční test 839/839 odečtů, 23879 dalších cyklů bez chyb. Zbývá ověřit externí sondu. |
| 0.5.0 | [Model řízení](CONTROL.md), [HTTP simulátor](../simulator/README.md), čtecí ESP, nový panel a první desktop. | Nasazeno přes OTA bez zátěže. Ověřen desktop, CSV a souběh klientů při OFF. Pod zátěží TR646 ověřeny CV, statistiky a CSV. Při startu jeden timeout registru 512. |
| 0.6.0 | [ESP a správa klíčů](ACCESS.md), nastavení U/I při OFF a samostatné ON/OFF. | Stabilní vydání. Přejímka rc5 a omezení níže. |
| 0.7.0 | [RC2](PLAN-070.md) prošla hodinovým souběhem, čtením M0–M9 a použitím profilů přes web včetně tří cyklů ON/OFF v CV a CC. | Stabilní vydání. Ověřeny předvolby na panelu, balíčky x64 a OTA při OFF. [Příručka](RidenLink-0.7.0-cs.pdf). |
| 0.8.0 | [Stabilní vydání](PLAN-080.md) · Webová aktualizace, správa sítě a oddělené instalační údaje. [Instalace a obnova](INSTALL-080.md). | První instalace a [ověření AP](https://github.com/MartinDejmal/RidenLink/issues/1) na samostatném ESP, změna sítě a návrat při neúspěchu. |
| [0.8.1](ETAPY.md#v081) | První instalace z desktopu | Alpha ve [vývojové větvi](https://github.com/MartinDejmal/RidenLink/blob/c33967a/desktop/README.md). Zbývá čisté ESP a AP. |
| [0.8.2](ETAPY.md#v082) | Stabilní vydání. mDNS, čas ESP, čtení hodin panelu, oprava startu UART. [Příručka](RidenLink-0.8.2-cs.pdf). | Fyzický test instalátoru a AP na prázdném modulu a studený start celé sestavy. |
| [0.8.3](ETAPY.md#v083) | Nastavení přístroje, paměti a ochrany | Paměti M1–M9, OVP/OCP a případně OPP. |
| [0.8.4](ETAPY.md#v084) | Rychlost měření a diagnostika | Frekvence platných vzorků, stabilita a souběh. |
| [0.9.0](ETAPY.md#v090) | Laboratorní protokoly | SCPI a Modbus TCP pro čtení, VXI-11 volitelně. |
| [0.9.1](ETAPY.md#v091) | Modelové profily RD60xx | Měřítka a ověření jednotlivých modelů. |
| [0.10.0](ETAPY.md#v0100) | Společné pracoviště RidenLink a OwonLink | [Podrobný plán pracoviště](PLAN-090.md), dříve 0.9.0. |
| [1.0.0](ETAPY.md#v100) | Stabilní vydání a přejímka | Nejméně 24 hodin souběhu, obnova, balíčky a dokumentace. |

## Stabilní 0.6.0 · 21. 12. 2026

Zdrojový kód ESP, webu a čtecího MCP je stejný jako v ověřené rc5. Na skutečném RD6006 proběhly zkoušky s označením rc5. Finální verze 0.6.0 prošla kontrolním překladem v šesti konfiguracích. Výpadek Wi-Fi sám o sobě nevypne výstup.

### Přejímka po OTA 0.6.0 dne 21. 12. 2026

Na RD6006 byl nahrán podepsaný obraz 0.6.0 (472 196 B). Ověřena shoda webu se zdroji, historie 60 vzorků, všech šest nástrojů MCP a zachování nastavení. První běh testu přístupů přerušila chyba přenosu u anonymního požadavku DELETE bez identifikátoru klíče. Kontrola metadat neukázala změnu. Oba následné běhy prošly, první se 100 ms mezi požadavky a druhý standardním tempem. Dočasné klíče byly odvolány.

Za deset minut při OFF prošlo 308 odpovědí webu bez chyb a 302 nulových vzorků v CSV bez mezer. MCP na Windows 305/305 na první pokus. Během stejného testu Raspberry Pi 144/144, dvakrát opakované čtení po timeoutu těla nebo hlaviček. Při simulovaném odpojení Chromu na 6,5 s se ovládání uzamklo a obnovilo bez PUT. Po 688 vzorcích žádná chyba UART, mezera, změna výstupu, obnova Wi-Fi ani restart HTTP.

### Čtení ze dvou počítačů

[Stejný test šesti nástrojů](../tests/rc2/README.md) běžel na Windows a Raspberry Pi s Ethernetem. První dva běhy se částečně překrývaly. Po obnovení Wi-Fi se měření na Pi opakovalo samostatně.

| Klient | Úspěšná volání | Druhý pokus | Medián / p95 / max (ms) |
|---|---:|---:|---:|
| Windows | 144/144 | 0 | 81 / 124 / 157 |
| Raspberry Pi | 144/144 | 5 | 30 / 247 / 1 435 |
| Raspberry Pi po obnově | 144/144 | 3 | 41 / 238 / 1 490 |

Na Pi při prvním běhu dvakrát vypršel čas při čekání na hlavičky, jednou se spojení předčasně uzavřelo a dvakrát vypršel čas při čtení těla. Při druhém běhu šlo vždy o příjem těla. Všechny druhé pokusy uspěly. Příčina jednotlivých výpadků není prokázána. Zápisy se automaticky neopakují.

### Obnova a omezení

Po jednorázové deasociaci na přístupovém bodě uběhlo mezi dvěma platnými odečty 14,1 s. Čítač připojení vzrostl o jeden. Výstup zůstal vypnutý při nastavení 5 V a 6 A, OTA byla připravena. Bez restartu, nové chyby UART a mezery měření. Jeden timeout registru 512 pocházel ze startu zdroje před testem. Delší výpadek sítě pokrývá simulace na PC. Změna hesla s restartem byla ověřena se simulovanou flash, nikoli na fyzickém ESP.

## Kandidát 0.6.0-rc5 · 20. 12. 2026

Při souběhu tří dalších čtecích klientů s webem, desktopem a lokálním MCP na rc4 přestalo odpovídat HTTP. Nejprve vypršel čas při čekání na hlavičky, potom také při navazování TCP. Ping nadále odpovídal. Po ukončení testů se služba do ručního restartu neobnovila. Po zapnutí jeden timeout registru 512, pak platná data. Příčina zablokování není prokázána.

Podepsaná OTA rc5 (472 212 B) při OFF bez zátěže, ověřen podpis obou obrazů a shoda vloženého HTML. Web nyní čte stav i relaci [jedním GET](API.md), diagnostika MCP rozlišuje fázi chyby. Ověřeno přihlášení správce, anonymní přístup, CSRF, obě oprávnění dočasných klíčů, odvolání a zachování metadat stávajícího klíče. Při simulovaném odpojení prohlížeče na 6,5 s se ovládání uzamklo a opět obnovilo bez PUT. Na ESP prošla historie 60 vzorků a šest místních nástrojů MCP.

| Zkouška při OFF | Výsledek |
|---|---|
| Hodina, přihlášený Chrome | 1 804 odpovědí API, žádná síťová chyba ani neúspěšná kontrola čerstvosti |
| Windows Electron | 1 801 nulových vzorků CSV bez mezer |
| Lokální MCP | 1 805/1 805, medián 78 ms, p95 125 ms, maximum 1 469 ms |
| Během stejné hodiny dalších pět minut se třemi HTTP klienty | 450/450, bez opětovného použití spojení, maximum 3 086 ms |

U tří volání MCP vypršel limit při navazování TCP. Druhý pokus uspěl, celková doba volání 1 454, 1 469 a 1 453 ms. Jen první z nich se krylo s přidanou zátěží. Bez chyb UART, mezer měření, změny výstupu, obnovy Wi-Fi nebo restartu ESP či HTTP. Minimum volné paměti 22 568 B. Obnova zablokované fronty HTTP ověřena na PC jen jako časovací logika, na zařízení se nespustila.

### Hodina s TR646 při 5 V na rc5

Stejné tři testovací aplikace jako při hodinových bězích rc4, bez dalších srovnávacích klientů. Výstup zůstal zapnutý v režimu CV. Nastavení se neměnilo.

| Klient | Výsledek |
|---|---|
| Přihlášený Chrome | 1 804 odpovědí API, žádná síťová chyba ani neúspěšná kontrola čerstvosti |
| Windows Electron | 1 801 vzorků CSV bez mezer a nul, 4,99–5,00 V, 105–106 mA, 0,52–0,53 W |
| Lokální MCP | 1 805/1 805, medián 78 ms, p95 125 ms, maximum 1 485 ms |

Při čtení statistik po 2 993 s vypršel čas při navazování TCP. Druhý pokus uspěl. Za 3 601,049 s mezi odečty statistik přibylo 3 414 vzorků ESP, 0,52017 Wh a 0,10566 Ah. Žádné mezery, chyby UART, změny režimu či výstupu, obnovy Wi-Fi ani restarty HTTP nebo ESP. Minimum volné paměti 21 640 B.

Chyba Chromu z obou hodinových zkoušek rc4 se nezopakovala. Web rc5 čte stav i relaci jedním požadavkem, proto má zhruba polovinu odpovědí. Jeden úspěšný běh nevylučuje další síťové výpadky. Následné zkoušky popisuje oddíl pro stabilní vydání.

## Kandidát 0.6.0-rc4 · nasazení a přejímka při OFF

Pětiminutové [srovnání HTTP](API.md) na rc3 použilo tři klienty a dvousekundový interval. Klient s keep-alive získal 76 odpovědí ze 150. Všech 74 pokusů o opětovné použití nečinného spojení skončilo RemoteDisconnected. Oba klienti s novým spojením uspěli ve všech 300 požadavcích. UART a Wi-Fi nehlásily výpadek. Jde o reprodukci jednoho scénáře, příčina všech dřívějších timeoutů není potvrzena.

V rc4 odpovědi včetně přihlášení a historie oznamují uzavření spojení. Hostitelské testy ověřily tuto volbu, přechod přes simulovaný výpadek sítě a [životní cyklus přihlášení](ACCESS.md). Prošly také nativní testy Modbus, telemetrie a řadiče, testy API, webu, desktopu, MCP a sestavení. Testy flash používají náhradní úložiště v paměti.

Podepsaná OTA z rc3 na rc4 proběhla při OFF bez zátěže. Ověřeno přihlášení správce před i po restartu, stejný seznam klíčů, práva dočasných klíčů a jejich odvolání. Přihlášení přes Chrome prošlo i se starou hlavičkou Basic a simulovaným výpadkem klienta. Po obnově žádný PUT. Při vypnutém výstupu prošla historie 60 vzorků i všech šest místních nástrojů MCP.

| Zkouška na rc4 | Výsledek |
|---|---|
| Tři HTTP klienti, souběžně s dalšími testy | 449/450, jeden timeout nového spojení po 4 s. Bez opětovného použití spojení. |
| Deset minut web, Electron a lokální MCP při OFF | 611 odpovědí webu, 302 nulových vzorků CSV bez mezer, 305 volání MCP bez opakování. |
| Samostatné opakování tří HTTP klientů po dobu pěti minut | 450/450, žádný pokus o opětovné použití spojení. Medián 78 ms, maximum 172 ms. |

Při kontrole po 982 vzorcích nebyla žádná chyba UART, mezera v měření, změna výstupu ani obnova Wi-Fi. Problém opětovného použití spojení z rc3 se nezopakoval. Příčina samostatného timeoutu při souběhu není doložena. Test nyní rozlišuje navázání spojení, odeslání, hlavičky, tělo a validaci.

### Souběh při zátěži na rc4 dne 20. 12. 2026

[Postup](../tests/rc2/README.md) s odporem 47 Ω, CV 5 V, bez příkazů zdroji. Čítače ESP se mezi běhy nenulovaly.

| Délka | Chrome se správcem | Windows Electron CSV | Lokální MCP přes HTTP |
|---|---|---|---|
| 60 min | 3 600 úspěšných odpovědí API, 2 síťové chyby a 2 neúspěšné kontroly čerstvosti | 1 802 vzorků bez mezer a nul | 1 805/1 805 na první pokus |
| 10 min | 612 úspěšných odpovědí, bez chyb | 301 vzorků bez mezer a nul | 305/305 na první pokus |
| 60 min s diagnostikou | 3 602 úspěšných odpovědí, 1 síťová chyba, žádná neúspěšná kontrola čerstvosti | 1 802 vzorků bez mezer a nul | 1 804/1 804, tři opakování |

První hodinový běh **neprošel**. Chrome kolem 6. a 35. minuty ohlásil `net::ERR_NO_BUFFER_SPACE` a poté dál zobrazoval aktuální data. Původní záznam neurčuje konkrétní požadavek ani dobu obnovy. V CSV bylo 4,99–5,00 V, 105–106 mA a 0,52–0,53 W. Za 3 601,905 s mezi odečty statistik přibylo 0,52033 Wh a 0,10600 Ah. Medián MCP 78 ms, p95 125 ms, maximum 437 ms. V obou bězích bez restartu, chyby UART, mezery měření, změny výstupu nebo opětovného připojení Wi-Fi. Minimum volné paměti 20 872 B.

Při desetiminutovém opakování s rozšířeným logem se chyba neprojevila. Samostatné simulované odpojení prohlížeče na 6,5 s zablokovalo tři čtení statusu. Ovládání se uzamklo, úspěšné čtení přišlo 6 054 ms po první chybě, žádný PUT.

Druhý hodinový běh **neprošel**. V čase 3 494 s selhal GET `/api/v1/auth/session` za 1 ms před přijetím hlaviček se stejnou chybou Chromu. Další čtení relace uspělo 2 079 ms po chybě. Tři diagnostická volání MCP potřebovala druhý pokus (celkem 3 047, 3 031 a 94 ms), časově se nekryla s chybou webu. Medián všech volání 78 ms, p95 125 ms. Bez restartu, chyby UART, mezery, přepnutí výstupu nebo obnovy Wi-Fi. Minimum volné paměti zůstalo 20 872 B. Příčina na straně klienta, sítě či ESP není prokázána.

Před vydáním porovnat klienty na druhém počítači, objasnit chyby Chromu a opakování MCP, ověřit skutečné obnovení Wi-Fi a zachování změněného hesla na samostatném modulu.

## Nasazení 0.6.0-rc3 dne 20. 12. 2026

Po aktualizaci rc1 mohl prohlížeč přidávat původní Basic k formuláři. Reprodukováno v Chrome na rc2 jako HTTP 403 ještě před kontrolou hesla. Po podepsané OTA při OFF ověřeno přihlášení i odhlášení se starou hlavičkou i bez ní. Basic nedává žádné oprávnění. Přetrvává kontrola Host, Origin, CSRF a odmítnutí kombinace Bearer s cookie. [Přístup](ACCESS.md) a [postup testu](../tests/rc2/README.md).

Čtyři hodinové běhy bez restartu ESP. Web v Chrome s přihlášením, anonymní Windows Electron s CSV a šest nástrojů lokálního MCP přes HTTP. Testy neodesílají příkazy zdroji.

| Běh | Web, úspěšné požadavky | Desktop | MCP |
|---|---:|---|---|
| 1 | 3 606 | 1 800 vzorků, prošel | 1 chyba z 1 804, po 3,016 s |
| 2 | 3 603 | jedna kontrola bez čerstvého vzorku | 1 804 úspěchů, jeden druhý pokus |
| 3 | 3 603 | 1 799 vzorků bez mezer, neprošel test trvalé zátěže | 1 805 úspěchů |
| 4 | 3 606 | 1 800 vzorků, bez mezer a nulových odečtů | 1 804 úspěchů, jeden druhý pokus |

Třetí běh přerušila potvrzená obsluha zdroje. OFF přes web, změna nastavení a ochran, poté ON z panelu. Nulový odběr po dobu 78,255 s byl skutečný stav. Test trvalé zátěže správně neprošel.

Od druhého běhu MCP a od třetího desktop opakují přerušené čtení nejvýše jednou. PUT se neopakuje. V posledním běhu medián MCP 78 ms, p95 110 ms a maximum 3 078 ms. Po čtyřech hodinách 13 877 vzorků ESP, bez chyby UART, mezer či opakovaného připojení Wi-Fi. Minimum volné paměti 20 640 B. Mimo souběh jedno další předčasné zavření HTTP spojení při kontrolním GET, následné čtení uspělo. V Chrome ověřeno 6,5 s bez připojení. Ovládání se uzamklo, po obnovení přišla čerstvá data, bez PUT. Simulace 40 s odpojení prošla bez mezer ve sběru. V testech desktopu a MCP po neúspěšném čtení včetně druhého pokusu následující dotaz získal nová data. Před stabilní verzí zbývá příčina HTTP výpadků, reálné odpojení ESP od Wi-Fi a změna hesla s následným restartem.

## Nasazení 0.6.0-rc2 dne 20. 12. 2026

- [Postup](RC2.md), [přístup](ACCESS.md) a [příkazy](API.md). Podepsaný obraz 470 420 B, funkční OTA po restartu. OFF, 60 vzorků historie, nulové čítače energie a všech šest čtecích nástrojů MCP lokálně.
- Na ESP prošly veřejné GET, login, správa klíčů, rozsahy, odmítnutí cizího Origin/Host a chybného CSRF, odvolání a logout. Testovací klíče odstraněny.
- TR646 47 Ω / 50 W. Správce při 5 V / 80 mA dosáhl CC 3,62 V / 76 mA / 0,27 W. OFF 0 V / 0 A. Zápisový klíč obnovil původních 5 V / 1,5 A a ON, CV 4,99 V / 106 mA / 0,52 W. Síťová vrstva desktopu zopakovala OFF, SET, ON. Čtení z přístroje bez nezávislé kalibrace. OVP 7 V, OCP 3 A a OPP 0 beze změny.
- Windows Electron s živými daty a CSV prošel. Obsah balíčků Windows a Linux x64 porovnán se zdroji. Linux spuštěný nebyl. macOS čeká na sestavení.
- Před stabilní verzí zbývá dlouhý souběžný test klientů, výpadky a ruční zásah z panelu. Během meziverzí ojedinělé uzavření HTTP spojení, bez potvrzené příčiny. Na zařízení se netestovala změna správcovského hesla, destruktivní chyby úložiště ani vybavení ochran. Návrat na rc1 vyžaduje OFF a původní přístup Basic.

## Nasazení 0.6.0-rc1 dne 20. 12. 2026

Po potvrzení OFF a odpojení zátěže prošla kontrola tří čerstvých odečtů i OTA z 0.5.0. RD60062 zůstal OFF, 5 V / 1,5 A, OVP 7 V, OCP 3 A, OPP 0 W. Po 98 s celkem 89 úspěšných cyklů, bez chyb UART, bez mezer a bez opětovného připojení Wi-Fi. Timeout 512 se při tomto startu neobjevil.

Při prvním čekání na historii bylo jedno HTTP spojení uzavřeno bez odpovědi při GET statistics. Příčina neurčena. Dva další běhy installed_idle prošly včetně autentizace, shody webu, historie 60 vzorků a šesti nástrojů MCP. Tři souběžní klienti dostali 30/30 platných odpovědí. Živý test desktopu používá připojovací formulář, ověřuje odstranění vzorků dema, skrytý editor a záznam CSV. Fyzický zápis zůstává uzamčený.

Čtecí test 0.6.0-rc1 pod zátěží v CV prošel. Ve 14 překrývajících se oknech 183 jedinečných vzorků (1890–2072), z toho 137 s odběrem po ručním zapnutí. Při nastavení 5 V a 1,5 A naměřil zdroj 4,99 V, 105–106 mA a 0,52 W. Za 143,664 s ON evidoval 0,02082752 Wh a 0,00424150 Ah. Integrace z historie ověřila statistiky v přesnosti API. Rozdíl mezi U × I a hlášeným výkonem byl nejvýše 8,94 mW. Bez nezávislé kalibrace. Od restartu 2072/2072 úspěšných cyklů, bez mezer a výpadků Wi-Fi. Prošlo 30/30 GET ze tří klientů, šest místních funkcí MCP, desktop s CSV a přehrání ve webovém panelu. Režim CC a fyzické zápisy nezkoušeny.

## Kontroly 0.6.0-rc1 před OTA

- Ověřený podpis obrazu ESP s UART 115200/001, 413 492 B včetně podpisu. Vložená stránka po dekompresi odpovídá zdroji. V tabulce symbolů produkčního ELF chybí WriteSession, ControlController a laboratorní scénář. Ověřen také podpis původní 0.5.0 pro návrat.
- Sestavení bez UART, sériová zkušební linka, simulátor, izolovaný řadič a cílový UART prošly překladem. Laboratorní scénář běžel na PC, pro ESP byl pouze přeložen. MSVC 3 testy řadiče a 2 Modbusu, obě verze hostitelského API, 5 HTTP, 4 sestavení a podpisu, 13 MCP a 8 profilů prošly.
- Web 13 testů, Chrome 320 až 1440 px, přehrání 154 a 183 vzorků ze zátěžových testů. Desktop 12 testů, v Electronu potvrzené nastavení, ON a OFF v demu. Se skutečným ESP 0.5.0 čtení UART a CSV pod zátěží. Archivy Windows a Linux x64 sestaveny na Windows, porovnány soubory v ASAR. Provoz na Linuxu a macOS zbývá.
- Před fyzickým řízením zůstává [ověření práv k příkazům přes HTTP](RC2.md), ověření limitů, význam OPP 0, fyzická zpětná kontrola a ověření chování při restartu. [Pořadí zkoušek](PLAN-060.md) odděluje OTA čtecí verze od souhlasu s fyzickými příkazy.

## Kontroly verze 0.5.0

- C++ model s frontou jednoho příkazu, rolemi a kontrolou stavu před změnou a po ní. Ověření souběhu a opakování přes lokální HTTP. Výkonový limit sestavy musí být znám nezávisle na mezích zátěže. OPP nula a proud nastavený nad OCP na provozním zařízení nevyhovují pravidlům modelu. Nastavení přístroje se neměnilo.
- Web sdílený s Electronem vychází z rozvržení [čelního panelu RD6006, s. 5](https://docs.safitech.cz/navody/riden-rd6006_manual_en.pdf#page=5). Měřené hodnoty řídí kreslený LCD a indikaci výstupu. Mechanické prvky jsou ilustrační. Chrome ověřen na šířkách 320, 390, 1180, 1366 a 1440 px. Ověřen výpadek, ochrana, simulace a přehrání 154 vzorků.
- Čtyři varianty ESP sestaveny pro test. Cílový podepsaný obraz UART 115200/001 má 407524 B. Statická RAM 32340 B, flash 403108 B. Kontrola podpisu a shody vloženého HTML s webem prošla. Ověřen také podpis návratové 0.4.0. Binárky a klíče zůstávají mimo Git.
- Windows x64 běh Electronu v dočasném profilu s demem a zvlášť se skutečným ESP 0.4.0 a 0.5.0 včetně záznamu CSV. Kontrola obsahu balíčků Windows a Linux x64. macOS má postup sestavení. Testy na běžícím Linuxu a macOS zbývají.

## Sledování stability

`python tools/soak.py <IPv4> --hours 7 --interval 30` čte pouze system a průběžně ukládá řádky samples.jsonl a souhrn summary.json do nové složky v local. Při zapnutí výstupu, nerozpoznaném zařízení nebo pěti chybách spojení v řadě se ukončí. Lze také vytvořit soubor STOP uvnitř této složky. Monitor neupravuje napájení ani uspávání PC. Při vyhodnocení zkontrolovat rozdíly časů a úplnost pokrytí včetně případného spánku počítače. Čítače restartů jsou odvozené z poklesu uptime nebo sekvence. Tento test na 0.4.0 nepokrývá přejímku 1.0.0.
