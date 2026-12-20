# RidenLink 0.6.0 · plán řízení RD6006

Navazuje na [model příkazů](CONTROL.md) a [lokální simulátor](../simulator/README.md). Cílem je ověřit nastavování U/I a samostatné řízení výstupu. Verze 0.5.0 zůstává čtecí a slouží k návratu. Žádné automatické zapnutí po startu, obnovení spojení, výběru profilu nebo po potvrzení nastavení.

## Aktuální zadání rc2

[HTTP, dvě úrovně přístupu, plán agentů a postup nasazení](RC2.md). Níže je původní rozdělení práce pro rc1. Pro rc2 platí aktualizovaný plán.

## Ověření kandidáta 0.6.0-rc1

- [Omezený transport](TRANSPORT.md) a [řadič](CONTROL.md) sdílejí scénář v `firmware/src/ControlLab.h`. Spouští ho hostitelský test i testovací sestavení ESP při startu. Vynutí výpadek čtení 512, ztracené potvrzení druhého zápisu, kontrolní čtení, blokaci ON, vyřešení nejistoty, nové U/I, ON, OFF a zrušení čekajícího příkazu při OTA.
- `python tools/build.py 0.6.0-rc1 --simulator --control-lab --check` jen přeloží a ověří laboratorní sestavení. Nevytvoří nasaditelný balíček v local. S UART nelze tuto variantu sestavit. Hostitelská zkouška `python tests/api/test_api.py` provede oba režimy včetně ověření výsledku přes capabilities a odmítnutí obou PUT.
- Firmware pro RD6006 používá `--baud 115200 --address 1`. Zápisový transport v této variantě chybí, UART kontroluje FC03 a API inzeruje `control_lock=read_only_build`. Příkazy v [desktopu](../desktop/README.md) obsluhuje lokální demo oddělené od sítě. Přenos příkazů přes zabezpečený kanál ani fyzický zápis nejsou součástí rc1.

## Rozdělení práce pro tři agenty Sol 6.2 Medium

| Odpovědnost | První vlna bez zařízení | Druhá vlna po kontrole rozhraní |
|---|---|---|
| A · Modbus a UniSoft | Ověřit pro 60062, mapu 8 a 1.42.1p funkce, adresy, škálování, pořadí a trvalost zápisů. Vyhodnotit timeout 512 při startu. Připravit rámce a simulátor s chybami. | Napojit jediného správce UART, rozlišit odmítnutí a ztracené potvrzení. Ověřit výsledek novým čtením. Žádný veřejný přístup k registrům. |
| B · ESP a pravidla řízení | Přenést ControlPolicy do testovacího sestavení se simulovaným transportem. Oddělit identity čtení, nastavení a výstupu. Definovat autorizaci pro LAN, ochranu proti opakování a audit bez tajných údajů. | Fronta jednoho požadavku, epochy a revize, omezení výkonu, meze ochran, samostatné potvrzení ON. Při nejistotě číst stav, neopakovat zápis. |
| C · Web a desktop | Společný editor U/I, numerické klávesy, enkodér a náhled změny. OFF a ON odděleně. Simulace, mobil, klávesnice a přístupnost. | Odemknout jen funkce inzerované a povolené pro danou relaci. Při chybě nebo starých datech zablokovat změny. Zobrazit skutečně potvrzený stav i konflikt s panelem. |
| Integrace · hlavní agent | Zmrazit kontrakt capabilities, status, setpoint a output, přidělit jednotlivé soubory, provést vzájemnou kontrolu agentů. | Regresní testy, souběh klientů, readback, výpadky a návrat. Kontrola velikosti a podpisu obrazu, samostatné commity a ověření origin. |

## Pořadí a podmínky přijetí

1. **0.6.0-dev · bez zdroje.** Tři větve práce souběžně nad jedním kontraktem. Nepovolit skutečný transport v běžném sestavení. Testovat dva klienty se stejnou revizí, duplicitní ID, opožděnou odpověď, restart, změnu z panelu mezi validací a odesláním, neplatná data a výpadek uprostřed transakce. Když není potvrzena atomická změna U/I, nepředstírat ji a po částečném zápisu zastavit postup.
2. **0.6.0-rc1 · izolovaný stůl.** Ověřit zápisový transport proti emulátoru, bezpečný výchozí režim, chování při souběhu OTA a příkazů, nemožnost použít čtecí údaje k zápisu. Vyloučit nechtěné vysílání po restartu. Obecný zápis, paměti a zápisové MCP jsou mimo rozsah.
3. **0.6.0-rc2 · RD6006 bez zátěže.** Teprve po schválení fyzické zkoušky a limitů. Výstup OFF, zaznamenat původní hodnoty. Ověřit nejprve U a I při OFF a porovnat s panelem. Skutečné ON vyžaduje samostatný výslovný pokyn. Ověřit také ruční vypnutí a návrat. Automaticky neobnovovat nepřípustné nastavení.
4. **0.6.0 · známá vhodná zátěž.** Po potvrzení mezí a zapojení ověřit CV, CC, přechody, ruční zásah, ztrátu komunikace a stav po obnovení. Ztráta Wi-Fi sama výstup nevypíná. Po zkoušce potvrdit stav z panelu i API.

## Historické podmínky před rc2 (nahrazeno aktuálním zadáním)

- Před fyzickou zkouškou ověřit možnosti konkrétní instalace a zátěže.
- Ochrany automaticky nepřenastavovat. Při vypnuté výkonové ochraně nelze spoléhat na její zásah.
- Pro rc2 ověřit relaci nebo API klíč a právo write na ESP včetně rizik nešifrované LAN. Desktop ani web nesmí být jediným místem kontroly.
