# Podepsané aktualizace OTA

Od 0.8.0 je pro běžnou aktualizaci dostupný [webový formulář správce](INSTALL-080.md). Níže je servisní postup pro ArduinoOTA. U individuálního záznamu device.bin je servisní heslo v ota-password.txt. Před použitím tools/deploy.py musí odpovídat položce ota v lokálním access.json a prostředí musí mít správný klíč.

RidenLink používá ArduinoOTA z ESP8266 Arduino core a ověřování podpisu SHA-256/RSA knihovnou BearSSL. Po prvotním sériovém nahrání firmware vystaví službu na UDP 8266 v místní síti a požaduje vlastní heslo. Aktualizaci zapíše do volného prostoru flash a připraví restart až po úspěšném ověření podpisu veřejným klíčem. Aktualizace souborového systému je zakázána. Web je součástí firmwaru.

## Konfigurace a provoz

Přepínač `--isolated-bench` je určen pouze pro fyzicky oddělené ESP s aktivním režimem simulator nebo disabled. U UART nelze tímto přepínačem obejít kontrolu výstupu. Pro osazený modul s platným odečtem slouží `--output-off`.

Pro vestavěný modul použít `tools/deploy.py`. Před OTA na RD60062 potvrdit odpojenou zátěž a vypnutý výstup na panelu. Pro UART nástroj vyžaduje také platný odečet mladší 3 s, vypnutý výstup a nulové U, I a P. Při nesouladu zjistit stav přístroje. Následující nízkoúrovňový příklad ručního přenosu tuto kontrolu neprovádí a patří pouze na izolovaný stůl.

- Místní `firmware/include/riden_config.h` poskytuje `RIDEN_OTA_PASSWORD` a `RIDEN_PUBLIC_KEY_PEM`. Prázdné heslo, nečitelný veřejný klíč či RSA klíč kratší než 2048 bitů zabrání spuštění služby.
- Soukromý klíč a heslo uchovávat mimo Git. Záloha soukromého klíče je nutná pro budoucí OTA. Klíč zařízení lze změnit aktualizací podepsanou dosavadním klíčem, případně místním sériovým nahráním.
- `otaBegin()` připraví ověření v `setup()`. `otaHandle()` v každém průchodu `loop()` spouští a obsluhuje listener po připojení k Wi-Fi, při výpadku jej zastaví a po opětovném připojení obnoví. `otaReady()` vyjadřuje připravenost podle stavu připojení a inicializace služby. Rozhraní ArduinoOTA neposkytuje potvrzení úspěšného otevření socketu.
- Na začátku přenosu je `otaBusy()` pravda až do dokončení `otaHandle()`. Sériový sběr i HTTP obsluha v hlavní smyčce mohou být po tuto dobu pozastaveny. Tato služba nemá sériové výpisy ani nepoužívá UART.
- Používat lokální síť a vypnutý výstup zdroje, první přejímku provést s modulem mimo RD6006. ArduinoOTA používá MD5 challenge-response pro ověření hesla, přenos TCP nešifruje. Podpis chrání integritu a původ firmware, nikoli jeho důvěrnost či ochranu před návratem na dřívější podepsanou verzi. Službu nevystavovat do internetu.

## Formát a ruční přenos

Standardní nástroj `tools/signing.py` z ESP8266 Arduino core 3.1.2 vytváří podepsaný soubor ve formátu firmware + RSA podpis SHA-256 (PKCS#1 v1.5) + délka podpisu jako čtyřbajtové unsigned little-endian číslo. Nástroj `tools/espota.py` stejného core posílá celý tento soubor; nepřevádí formát ani podpis.

Příklad ručního přenosu v PowerShellu, pokud jsou `$deviceIp`, `$otaPassword` a `$signedImage` již nastavené v lokálním prostředí. Na PC musí být povolen příchozí TCP port pro přenos, který zahájí ESP. Ukázka volí port 8267.

```powershell
$core = "$env:USERPROFILE\.platformio\packages\framework-arduinoespressif8266"
python "$core\tools\espota.py" -i $deviceIp -p 8266 -P 8267 -a $otaPassword -f $signedImage
```

Při chybném přenosu zkontrolovat dostupnost zařízení, verzi a stav webu. Pokud síťová obnova nefunguje, sériové nahrání na izolovaném modulu popisuje [postup obnovy](HARDWARE.md). Před výpadkem napájení počkat na dokončení OTA i restartu.

## Přejímka na skutečném ESP

Před zkouškami uchovat referenční funkční sestavení. Kontrolovat verzi a přístup k webu před každým pokusem a po jeho skončení.

1. Ověřit, že čisté sestavení startuje, sériový terminál neukazuje aplikační logy a OTA je dostupná na UDP 8266. Boot ROM ESP8266 může při restartu vyslat vlastní krátký výpis.
2. S chybným heslem odeslat správně podepsaný obraz. Požadavek musí být odmítnut a verze zachována.
3. Se správným heslem odeslat nepodepsaný obraz a samostatně obraz podepsaný cizím RSA klíčem. Ani jeden nesmí být přijat. Ověřit, že původní firmware nadále běží.
4. Změnit jeden bajt podepsaného obrazu a zkusit přenos se správným heslem. Ověřit odmítnutí a dostupnost původní verze.
5. Odeslat platně podepsané nové sestavení se správným heslem. Ověřit restart, očekávanou novou verzi, přístup k API a případně opakovat podepsanou aktualizaci.
6. Odpojit Wi-Fi mimo přenos, znovu připojit a zopakovat OTA. Přerušit další zkušební přenos při běžícím ESP a ověřit, že po návratu sítě lze použít původní firmware a opakovat platnou OTA.
7. Ověřit odmítnutí požadavku `espota.py -s` a dostupnost firmware po jeho odmítnutí.

Testy s reálným ESP vyžadují přístup k zařízení. Kontrola implementace a sestavení přenosu sama jejich úspěch nepotvrzuje.
