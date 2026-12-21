# RidenLink 0.7.0 · meze profilu při nastavení U/I

Klient může k `PUT /api/v1/setpoint` přidat objekt `load` s mezemi vybrané zátěže. Ostatní pole, potvrzení, identita write, epocha, revize a pořadí požadavku mají stejný význam jako v [API](API.md). Příklad pro zátěž s mezemi 12 V, 2 A a 10 W při nastavení 5 V a 1 A.

```json
{
  "action": "set",
  "epoch": "0123456789abcdef",
  "revision": 17,
  "request_id": 8,
  "confirm": true,
  "voltage_mv": 5000,
  "current_ma": 1000,
  "load": {
    "max_voltage_mv": 12000,
    "max_current_ma": 2000,
    "max_power_mw": 10000
  }
}
```

Pokud je `load` uvedeno, všechna tři pole jsou povinná, bez dalších polí. Každé musí být kladné celé číslo v rozsahu 1 až 4294967295. `null`, řetězce, booleovské hodnoty, nulové hodnoty a desetinný nebo exponenciální zápis jsou odmítnuty. Neplatný JSON nebo tvar těla má odpověď HTTP 400. Duplicitní klíče a obsah za koncem objektu jsou také odmítnuty, protože by jinak mohly změnit význam požadavku při zpracování.

ESP před předáním příkazu do řídicí vrstvy ověří všechny tři vztahy.

- `voltage_mv <= max_voltage_mv`
- `current_ma <= max_current_ma`
- `voltage_mv * current_ma <= max_power_mw * 1000`

Poslední porovnání pracuje s celými čísly v mikrowattech a 64bitovou aritmetikou, takže odmítne i překročení o zlomek miliwattu. Překročení kterékoli meze vrací HTTP 409 `{"error":"unsafe"}`. Příkaz se neodesílá zdroji. Při opravě vstupů klient načte aktualizovaný stav.

Původní klienti mohou poslat požadavek bez `load`. Před každým úspěšným zápisem dále platí stávající kontroly modelu, identity, čerstvosti, revize, výstupu OFF, OVP/OCP/OPP a diagnostického stavu. Nastavení stále vyžaduje ověření zápisu čtením. Zapnutí je samostatný výslovně potvrzený příkaz `/api/v1/output`, který pole `load` nepřijímá.

Meze uvedené klientem se nekonfigurují do zdroje, neukládají do ESP a neidentifikují fyzicky připojenou zátěž. Jejich důvěryhodnost závisí na klientovi a správném výběru zátěže. Oprávněný klient může `load` vynechat nebo poslat vyšší meze. Profil proto poskytuje dodatečnou kontrolu konkrétního požadavku. Ochrany původního zdroje a jeho fyzické zapojení nadále určují jeho skutečné chování. Samostatný příkaz zapnutí používá již ověřené U/I a stávající bezpečnostní kontroly.

## Ověření bez zařízení

`tests/control` zahrnuje test mezí, přesného výkonového porovnání včetně `UINT32_MAX` a tvaru JSON před zápisem. Je-li dostupná připnutá knihovna ArduinoJson 6.21.5 ve `firmware/.pio/libdeps/uart_full/ArduinoJson/src` (nebo předaná vlastním `-DARDUINOJSON_DIR` při konfiguraci CMake), test ověří také skutečnou deserializaci a typovou kontrolu objektu `load`. Test se neváže k fyzickému zdroji ani nespouští žádný zápis.
