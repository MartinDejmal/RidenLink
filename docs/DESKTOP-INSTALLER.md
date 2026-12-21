# První instalace firmwaru z RidenLink Desktop 0.8.1 alpha

Instalační průvodce je experimentální. Je určený k prvnímu naprogramování samostatného modulu ESP8266EX se 4 MB zcela vymazané flash s rozložením 4M/1M. Vývoj a ověření probíhají softwarově bez fyzického zápisu na modul. Instalace a následný start Wi-Fi AP z této verze tedy čekají na ověření na skutečném zařízení. Pro první pokus použijte samostatný náhradní modul.

## Příprava modulu

- Použijte samostatný ESP8266EX, odpojený od zdroje RD6006, a převodník USB–UART. Přední USB port RD6006 komunikuje se samotným zdrojem a pro instalaci firmware ESP neslouží.
- Dbejte na správné napájení a logické úrovně vašeho modulu. [Ověřené stolní zapojení ESP-12F](HARDWARE.md) se vztahuje ke konkrétní nosné desce. Před rozpojením zaznamenejte původní zapojení fotografií.
- Uvolněte sériový port v ostatních aplikacích. S modulem v klidu přidržte GPIO0 na GND, ručně resetujte modul (nebo jej zapněte) a GPIO0 uvolněte. Průvodce komunikuje rychlostí 115200 Bd. Automatický reset pomocí DTR/RTS zatím není podporovaný.

## Nahrání firmwaru

1. V Desktopu otevřete **RidenLink → Instalace firmwaru…**.
2. Klikněte na **Vybrat sériový port…** a v dialogu zvolte převodník připojený k ESP.
3. Průvodce načte identitu čipu, MAC a velikost flash. Obsah celé 4MB flash musí odpovídat vymazanému stavu. Při zjištění dat nebo jiné velikosti flash průvodce zápis zablokuje.
4. Zvolte **Nejnovější stabilní** nebo klikněte na **Další verze…** a vyberte konkrétní vydání. Nabídka zahrnuje kompatibilní veřejná vydání 0.8.x a 0.9.x z [GitHubu](https://github.com/MartinDejmal/RidenLink/releases), včetně označených testovacích verzí. Průvodce kontroluje manifest, velikost souborů, SHA-256, podpis OTA pomocí vestavěného veřejného klíče, shodu továrního obrazu s podepsanými daty a cílovou konfiguraci. Pokud již má ověřený obraz v mezipaměti, ověří ho znovu a může ho využít i bez přístupu k GitHubu.
5. Po úspěšném ověření stiskněte **Instalovat** s uvedenou verzí. Během zápisu neodpojujte převodník, napájení ani modul. Průvodce uloží individuální hesla, znovu ověří MAC a celou flash, zapíše a zpětně přečte instalační záznam na `0x3C0000` a potom tovární obraz na `0x000000`. Sledujte průběh a vyčkejte na výsledek **Zápis … ověřen**. Tato zpráva potvrzuje shodu zapsaných dat při jejich zpětném čtení.

## Připojení k domácí síti

1. Uvolněte GPIO0 a ručně restartujte ESP do běžného režimu.
2. V instalačním okně stiskněte **Zobrazit hesla a QR**. Připojte počítač nebo telefon k Wi-Fi síti `RidenLink-XXXXXX` pomocí hesla Wi-Fi AP nebo zobrazeného QR kódu.
3. V prohlížeči otevřete [http://192.168.4.1/](http://192.168.4.1/), zadejte název zařízení a domácí Wi-Fi síť 2,4 GHz. Po úspěšném připojení a restartu ESP vyhledejte jeho IP v DHCP routeru. Používejte důvěryhodnou lokální síť, komunikace HTTP je nešifrovaná.
4. Ověřte přihlášení správce, dostupnost webu i správnou verzi firmwaru. Desktop lze připojit k nové IP přes **RidenLink → Připojení…**. Před vestavbou ověřte další postup podle [dokumentace k hardwaru](HARDWARE.md).

## Přihlašovací údaje a zálohování

Průvodce generuje pro každý modul tři nezávislá hesla. Heslo **Wi-Fi AP** slouží pro prvotní připojení, heslo **Správce** pro správu ve webovém rozhraní ESP a **Servisní OTA** pro servisní ArduinoOTA. QR kód obsahuje jméno sítě a heslo Wi-Fi AP.

Desktop uloží hesla lokálně v aplikačních datech uživatele pomocí Electron safeStorage a sváže je s MAC adresou. Vyžaduje dostupné bezpečné systémové úložiště. Pokud zabezpečené uložení nebo načtení existujících údajů selže, zápis se nespustí. Pro stejnou MAC se při dalším pokusu použije stejná uložená sada hesel. Ke zpětnému zobrazení otevřete průvodce a rozbalte **Uložené přístupové údaje**.

Volba **Uložit hesla jako TXT…** vytvoří nový soukromý soubor s MAC adresou, SSID a všemi třemi hesly v čitelném formátu. Existující soubor se nepřepisuje. Zálohu uchovejte v soukromém zabezpečeném úložišti, zejména kvůli možné ztrátě počítače nebo přístupu k jeho systémovému úložišti. Chraňte také zobrazený QR kód a snímky instalačního okna.

## Omezení a zotavení po chybě

- Zápis je povolen pouze na zcela vymazanou 4MB flash čipu ESP8266EX. Průvodce nemá funkci vymazání celé flash, zálohování jejího dosavadního obsahu ani obnovu částečného zápisu. Aktualizaci již používaného RidenLinku proveďte pomocí [webové OTA nebo servisního postupu](INSTALL-080.md).
- Při selhání spojení před zápisem zkontrolujte převodník, port, napájení a ruční vstup do programovacího režimu.
- Selhání nebo přerušení zápisu může zanechat částečně naprogramovanou flash. Stav před dalším pokusem ověřte samostatným servisním postupem podle [dokumentace k hardwaru](HARDWARE.md). Průvodce tento modul odmítne při kontrole neprázdné flash. Přihlašovací údaje uložené na počítači zůstávají dostupné podle MAC.
- Podporovaný je distribuční profil řad 0.8 a 0.9 se shodnými podepsanými cílovými údaji, UART 115200 Bd, adresa RD6006 001 a DHCP. Vlastní podpisové klíče, vlastní firmware, výběr lokálního binárního souboru, jiné rozložení flash a automatická obnova nejsou součástí tohoto průvodce.
- Ověření zpětným čtením potvrzuje zápis obrazů. První normální start, AP, přechod do domácí sítě a fyzické připojení k RD6006 je nutné ověřit na modulu.
