# Vývoj a ověření RidenLinku

Původní plán z 19. 12. 2026. Aktuální výsledky uvádí [přejímka](ROADMAP.md). První použitelný výsledek je odečet skutečného RD6006 přes Wi-Fi bez Raspberry Pi. Pro bezpečné pořadí se vestavba E8 dělí na první čtení E8a a závěrečné ověření E8b.

## E0 · Ověření hardwaru a UniSoftu

Programovací cesta je ověřena, viz [hardware](HARDWARE.md). Před prací se zdrojem zjistit přesnou verzi UniSoftu, adresu, rychlost a režim UART. Ověřit napájení, logické úrovně, orientaci konektoru a možnost místního ovládání. Zbývající neznámé neblokují simulátor. Bez nich nelze uzavřít E8a.

## E1 · Volitelné srovnání přes přední USB

Při vypnutém výstupu a bez zátěže porovnat model, verzi, nastavené a měřené hodnoty a ochrany s panelem. Zjistit jednotky a odchylky konkrétního UniSoftu. Nepřepínat režim ani nezamykat panel. Pokud USB vynecháme, doložit stejné srovnání při E8a. Nepouštět dva řídicí klienty proti zdroji.

## E2 · Firmware a simulátor

Na PC sestavit minimální firmware pro ESP8266 se 4 MB flash a oddělit zpracování Modbus RTU od přenosu. Vytvořit simulátor RD6006 s předvídatelnými odpověďmi a sadou ověřitelných rámců. Předem specifikovat jednotky, znaménka, číslování registrů a pořadí slov. Povolit jen identifikaci a vybraná čtení. Ověřit chování TX při startu ROM mimo zdroj.

**Test** · Čisté sestavení, správná odpověď, chybná adresa, CRC, výjimka, zkrácený rámec, zpoždění a odpojení. Neúplný vzorek nesmí nahradit poslední platný. Ověřit, že firmware nevysílá zápisy. Před prvním nahráním ověřit dostupný režim obnovy a cílový port.

## E3 · Samostatné API na ESP

Po E2 navrhnout a verzovat kontrakt HTTP/JSON pro stav, poslední vzorek, historii a ochrany. Uvádět jednotky, pořadí, stáří a platnost vzorku. Jeden sběrač obslouží všechny klienty přes omezenou kruhovou paměť. Přístup zabezpečit, konfiguraci ukládat odděleně. Neotvírat obecný zápis registrů ani sériový tunel.

**Test** · Bez Pi a MCP porovnat odpovědi se simulátorem. Zamítnout neověřeného klienta. Odpojit UART, obnovit Wi-Fi, restartovat ESP a sledovat, že starý údaj není živý. Změřit využití flash, minimální volnou RAM, četnost dotazů a restarty při souběhu klientů.

## E4 · Web v ESP

Nad kontraktem E3 zobrazit nastavené a skutečné U/I, výkon, CV/CC, výstup, ochrany, teplotu a stav spojení. Statické soubory komprimovat, grafy a CSV zpracovat v prohlížeči. Začít periodickým čtením. WebSocket přidat podle výsledku měření.

**Test** · Mobil a PC současně, bez internetu a externích knihoven za běhu. Zkontrolovat shodu s API, načtení po výpadku a paměťovou rezervu. Při nedostatku místa nejdřív zjednodušit web. Případný samostatně hostovaný web musí používat stejné API. Podepsaná OTA má přednost od prvního sestavení. Ověřit přenos, odmítnutí nepodepsaného obrazu a obnovení služby po restartu.

## E5 · Čtecí MCP na samostatném serveru

Po ustálení E3 připravit nástroje riden_status, riden_measure, riden_history a riden_protection. Brána bude volat API ESP. Pro správce serveru připravit konfiguraci bez tajných údajů, kontrolu dostupnosti a postup odebrání služby.

**Test** · Lokálně porovnat odpovědi MCP s API včetně chyb a starých dat. Po nasazení ověřit z Codexu přístup přes nasazenou bránu, odmítnutí chybného oprávnění a funkčnost webu při zastavené bráně.

## E8a · První čtení na skutečném zdroji

Po E0, E2 a E3. Před zásahem vyfotit původní stav. Ověřit prostor, anténu, vedení signálů a chování při startu. Po montáži zkoušet se zavřenou skříní, vypnutým výstupem a bez zátěže. Ověřit model, hodnoty, stav ochran i funkci klávesnice proti panelu. E4 a E5 mohou do té doby používat simulátor. Při nesouladu zastavit integraci a vrátit sestavu podle [postupu návratu](HARDWARE.md).

## E6 · Řízení až po ověřeném čtení

Od rc2 platí [dvě úrovně přístupu](ACCESS.md). Rozsah modulu a čtené ochrany omezuje ESP. Meze konkrétní zátěže a napájení kontroluje obsluha. Každé zapnutí vyžaduje samostatný příkaz.

**Test** · Nejprve simulátor. Ověřit hraniční hodnoty, chybné jednotky, souběh klientů, opakovaný požadavek a ztracenou odpověď. Po změně číst stav zpět. Nejasný zápis neopakovat naslepo. Po restartu nepřehrávat povely. Výpadek sítě nezaručuje vypnutí. Fyzické testy teprve s potvrzeným zapojením, limity, vhodnou zátěží a souhlasem obsluhy.

## E7 · Desktop

Po E3 a E4 použít stejné API a vyzkoušet společné zobrazení s OWONem. Delší historii ukládat u klienta. Siglent zůstává budoucí možností. Desktop nesmí být podmínkou provozu.

**Test** · Porovnat export se zdrojovými vzorky, ověřit souběh s webem a MCP, odpojení desktopu a obnovení odběru bez duplicitních povelů.

## E8b · Přejímka a vydání

Pro každou vydávanou variantu zaznamenat přesný commit, konfiguraci sestavení, vlastnosti testovaného zdroje a rozsah testů. Zopakovat studený start, ztrátu Wi-Fi, odpojení klienta a provoz bez Pi či MCP. Ověřit stabilitu a dostupnost místního ovládání při delším běhu. Vydání pouze pro čtení může předcházet E6 a E7. Řízení uvolnit až po splnění E6. Ověřit návrat na předchozí funkční sestavení.
