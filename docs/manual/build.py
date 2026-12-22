"""Python 3 + reportlab. DejaVu Sans in local/ or system fonts."""
from pathlib import Path
from reportlab.pdfgen.canvas import Canvas
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.lib.pagesizes import A4
from reportlab.lib.utils import simpleSplit, ImageReader

here = Path(__file__).resolve().parent
for face, suffix in [('R', ''), ('B', '-Bold')]:
    font = 'DejaVuSans' + suffix + '.ttf'
    file = next(p / font for p in (here.parents[1] / 'local', Path('/usr/share/fonts/truetype/dejavu'),
                                   Path('C:/Windows/Fonts')) if (p / font).exists())
    pdfmetrics.registerFont(TTFont(face, str(file)))
c = Canvas(str(here.parent / 'RidenLink-0.9.0-cs.pdf'), pagesize=A4, invariant=True)
c.setTitle('RidenLink 0.9.0 | Uživatelská příručka')
c.setAuthor('RidenLink')
W, H = A4
ink, blue, teal, grey = '#142B44', '#125DCA', '#006E68', '#455C72'
url = 'https://github.com/MartinDejmal/RidenLink/blob/bd2a7b77cd08a8fd151333893934486b77a50a76/'
width = W - 88


def text(x, y, s, size=11, face='R', color=ink):
    c.setFont(face, size)
    c.setFillColor(color)
    c.drawString(x, H-y, s)


def block(y, s, x=44, w=width, size=10.6, color=ink):
    for line in simpleSplit(s, 'R', size, w):
        text(x, y, line, size, 'R', color)
        y += size*1.43
    return y


def page(n, title, lead):
    if n > 1:
        c.showPage()
    c.bookmarkPage(str(n))
    c.addOutlineEntry(title, str(n))
    c.setFillColor(blue)
    c.roundRect(44, H-56, 25, 25, 6, fill=1, stroke=0)
    c.setStrokeColorRGB(1, 1, 1)
    c.setLineWidth(1.7)
    c.lines([(44+a, H-31-b, 44+d, H-31-e) for a,b,d,e in
             [(3,13,8,13),(8,13,11,5),(11,5,15,20),(15,20,18,11),(18,11,22,11)]])
    text(77, 49, 'RIDEN', 15, 'B')
    text(132, 49, 'Link', 15, 'R', blue)
    text(367, 48, 'UŽIVATELSKÁ PŘÍRUČKA   /   0.9.0', 9, 'B', grey)
    text(44, 105, title, 26, 'B')
    c.setStrokeColor('#CAD8E6')
    c.setLineWidth(.8)
    c.line(44, 51, W-44, 51)
    text(44, 810, 'RD6006     /     Web a desktop', 9, 'B', grey)
    text(503, 810, f'{n:02}  /  11', 9, 'B', blue)
    return block(133, lead, size=12, color=teal)+12


def section(y, title, body, x=44, w=width):
    text(x, y+10, title, 13, 'B', blue)
    end = block(y+31, body, x, w)+10
    assert end < 792, (title, end)
    return end


def shot(y, name, w=width, x=44):
    im = ImageReader(str(here / ('manual-'+name+'.png')))
    a,b = im.getSize()
    h = w*b/a
    c.drawImage(im, x, H-y-h, width=w, height=h)
    return y+h+21


def note(y, title, s):
    y = max(y, 681)
    c.setFillColor('#E6F5F3')
    c.roundRect(44, H-y-92, width, 92, 8, fill=1, stroke=0)
    text(59, y+22, title, 11, 'B', teal)
    end = block(y+43, s, 59, width-30, 10.4)
    print(title,y,end)
    if y>693 or end>=y+94: raise ValueError(title)


def link(x, y, label, file):
    text(x, y, label, 10, 'B', blue)
    c.linkURL(url+file, (x,H-y-4,x+pdfmetrics.stringWidth(label,'B',10),H-y+12))


y = page(1, 'První měření s RidenLinkem', 'Sledujte RD6006 v prohlížeči nebo na počítači. Web i API běží přímo na modulu ESP8266 ve zdroji.')
y = shot(y, 'panel')
text(44, y-6, 'Ukázka z místního dema. Hodnoty na obrazovce jsou simulované.', 9, 'R', grey)
y = section(y+19, '01    Najděte zdroj v síti', 'V seznamu klientů routeru zjistěte IPv4 adresu modulu. Na počítači ve stejné síti otevřete http://<IP-ESP>/ a místo <IP-ESP> doplňte adresu. Pro samotné sledování se nemusíte přihlašovat.')
y = section(y, '02    Porovnejte údaje s panelem', 'Na kartě Přístroj ověřte spojení, stav výstupu a hodnoty U a I. Nastavené napětí a proudový limit mohou být nenulové i při vypnutém výstupu. V diagnostice ověřte živá data z UART.')
y = section(y, '03    Zvolte další krok', 'Přístup a řízení najdete na stranách 2–3, profily a paměti na 4–5, záznam na 6, aktualizaci na 7–8 a čas na 9. Strany 10–11 popisují úpravy pamětí, ochrany a síťové protokoly.')
note(y, 'Než začnete', 'Příručka předpokládá osazený modul s RidenLinkem. Ověřená sestava používá RD6006 s UniSoftem 1.42.1p, mapou 8 a nastavením TTL+EN, 115200 Bd, adresa 001.')

y = page(2, 'Přístup a instalace', 'Web se hodí k prvnímu připojení a správě přístupu. Desktop přidává samostatné okno a dlouhý záznam CSV.')
y = section(y, 'Přihlášení správce na webu', 'Zvolte Přihlásit a zadejte heslo správce. Při prvním přihlášení ho získáte ze souboru admin-password.txt v soukromé složce původní instalace. Po změně používejte nové heslo. Vytvoření klíče heslo nemění.')
y = section(y, 'Klíč pro jednu aplikaci', 'V části Správce → API klíče vyplňte název klienta. Zvolte Čtení nebo Čtení a zápis a stiskněte Vytvořit. Klíč se zobrazí jen jednou. Uložte ho do správce hesel. Při ztrátě klíč odvolejte a vytvořte nový. Pro anonymní sledování nechte pole klíče prázdné.')
y = section(y, 'Rozbalení balíčku pro x64', 'Z dostupného vydání stáhněte archiv pro svůj systém. Porovnejte jeho SHA-256 se souborem SHA256SUMS.txt. Ve Windows rozbalte celý ZIP a spusťte ridenlink.exe. V Linuxu rozbalte tar.gz pomocí tar -xzf podle názvu archivu a ve vzniklé složce spusťte ./ridenlink.')
y = section(y, 'Přepnutí dema na skutečný zdroj', 'Otevřete Připojení. Do pole Adresa ESP vložte samotnou privátní IPv4 adresu bez http:// a bez portu. Podle potřeby doplňte API klíč. Vypněte Offline demo a zvolte Uložit připojení. Zkontrolujte, že zmizelo označení MÍSTNÍ DEMO a údaje souhlasí s panelem.')
text(44,y+8,'Pokyny pro instalaci modulu na GitHubu',11,'B')
for x,label,file in [(44,'Hardware','HARDWARE'),(160,'Sestavení','BUILD'),(285,'Přístupy','ACCESS'),(398,'Aktualizace OTA','OTA')]:
    link(x,y+30,label,'docs/'+file+'.md')
note(y+46, 'Pouze důvěryhodná místní síť', 'HTTP přenáší údaje bez šifrování. Nevystavujte ESP na internet. Kdo má klíč pro zápis, může také zapnout výstup. Správu účtu a klíčů provádějte přímo ve webu ESP.')

y = page(3, 'Řízení výstupu', 'Napětí U zadáváte ve voltech a proudový limit I v ampérech. Například 100 mA odpovídá 0,100 A.')
y = section(y, '1    Ověřte výchozí stav', 'Zkontrolujte na panelu OFF, zapojení, polaritu a přípustné meze zátěže. Ověřte nastavení ochran na přístroji. K řízení potřebujete přihlášení správce nebo klíč pro zápis a firmware s povoleným řízením.')
y = section(y, '2    Nastavte U a I při OFF', 'Na kartě Přístroj vyplňte napětí a proudový limit. Zvolte Potvrdit U / I a zkontrolujte požadované hodnoty v potvrzení. Po provedení porovnejte nastavení na panelu se zadáním. Výstup má zůstat vypnutý.')
y = section(y, '3    Zapněte a sledujte měření', 'Teprve až je vše připravené, zvolte ON · zapnout a potvrďte. Sledujte skutečné napětí, proud, výkon a režim. Pokud některá hodnota neodpovídá očekávání, výstup vypněte a zkontrolujte zapojení.')
y = section(y, '4    Ukončete měření', 'Zvolte OFF · vypnout, potvrďte a ověřte OFF na panelu. Před změnou zapojení zkontrolujte také napětí na výstupu. Tlačítko Pozastavit zastaví aktualizaci zobrazení. Zdroj dál pracuje.')
a = section(y, 'CV   /   konstantní napětí', 'Zdroj udržuje nastavené napětí. Skutečný proud závisí na zátěži a může být pod limitem.', w=240)
b = section(y, 'CC   /   konstantní proud', 'Proud dosáhl nastavené meze. Zdroj sníží napětí, aby proud omezil.', 310, 238)
note(max(a,b), 'Když čekáte na odpověď', 'Při výpadku sítě může výstup zůstat zapnutý. Zkontrolujte fyzický panel a podle potřeby vypněte výstup přímo na něm. Před dalším příkazem použijte Ověřit stav.')

y = page(4, 'Profily a zátěže', 'Zátěž určuje přípustné meze. Profil ukládá konkrétní dvojici U a I pro vybranou zátěž. Jedné zátěži můžete přiřadit více profilů.')
a = shot(y,'edit',244)
b = section(y, '1    Vytvořte zátěž', 'V části Profily zvolte + Nová zátěž. Zadejte název, Max. U, Max. I a Max. P podle skutečné zátěže. Potvrďte volbou Uložit zátěž.', 305, 246)
b = section(b, '2    Přidejte profil', 'Zvolte + Nový profil, pojmenujte ho a vyberte zátěž. Zadejte U a I nebo zvolte Převzít aktuální U/I. Klikněte na Uložit profil. Hvězdičkou si označíte oblíbené položky.', 305, 246)
y = section(max(a,b)+5, '3    Zkontrolujte všechny tři meze', 'Například při mezích 5 V, 0,15 A a 0,75 W vyhoví profil 3,3 V a 0,10 A. Součin U × I je 0,33 W. Kontrola pracuje se zadanými mezemi. Aplikace sama nerozpozná připojenou zátěž ani její skutečnou zatížitelnost.')
y = section(y, '4    Použijte profil', 'Při OFF vyberte profil a zvolte Použít U/I. Po potvrzení ověřte nové nastavení. Zapnutí je samostatný krok podle strany 3. Samotné uložení nebo výběr profilu nemění nastavení zdroje.')
note(y, 'Přenos knihovny mezi webem a desktopem', 'Knihovna je místní pro daný prohlížeč a adresu nebo instalaci desktopu. Před importem ji exportujte do JSON. Import nahradí dosavadní knihovnu. Přihlašovací údaje se nepřenášejí.')

y = page(5, 'Paměti přístroje M0 až M9', 'M0 představuje aktuální nastavení. M1 až M9 jsou předvolby uložené v RD6006. Úpravy předvoleb a ochran najdete na straně 10.')
y = shot(y,'slots')
y = section(y, 'Načtení a porovnání', 'V části Profily zvolte Načíst paměti. Po změně na panelu načtěte tabulku znovu. Kromě U a I uvidíte ochrany proti přepětí (OVP), nadproudu (OCP) a překročení výkonu (OPP). Nulové OPP neurčuje přípustný výkon zátěže.')
y = section(y, 'Návrh profilu nebo přímé použití', 'Vyberte paměť a zátěž. Volba Převzít U/I do návrhu vyplní editor profilu. Pro přímé nastavení zkontrolujte pole Zátěž pro vybranou paměť, výstup OFF a zvolte Použít U/I. Potvrďte až po kontrole obou hodnot.')
y = section(y, 'Kontrola na fyzickém panelu', 'U ověřeného UniSoftu 1.42.1p při OFF na hlavní obrazovce krátce stiskněte MEM a potom SHIFT. Opačné pořadí otevře OPP. Pro pouhé porovnání tabulky nemačkejte číslice ani ENTER.')
note(y, 'Co se přenese do zdroje', 'Použití nastaví jen U a I. Hodnoty OVP, OCP a OPP z předvolby se nekopírují. Před zapnutím zkontrolujte aktuální ochrany. Po nastavení se změní také zobrazená hodnota M0.')

y = page(6, 'Záznam a řešení potíží', 'Na pracovní ploše sledujte grafy a statistiky. Pro krátký výřez použijte export, pro delší měření spusťte záznam v desktopu.')
y = section(y, 'Jednorázový Export CSV', 'Export uloží dostupnou místní historii panelu až za poslední hodinu. Proveďte ho před zavřením nebo obnovením stránky. ESP drží samostatnou historii 60 vzorků. Po restartu začínají statistiky ESP znovu.')
y = section(y, 'Průběžný záznam v desktopu', 'V menu Záznam → Zahájit záznam CSV… vyberte nový soubor. V titulku ověřte Záznam CSV. Okno můžete minimalizovat. Pro dokončení zvolte Ukončit záznam CSV. Změna připojení nebo zavření okna záznam ukončí. Řádky sample, gap a end označují vzorek, výpadek a konec.')
y = section(y, 'Chybí data nebo ovládání', 'V Diagnostice zkontrolujte spojení a stáří vzorků. Ověřte IP adresu, vypnuté demo a nastavení UART na straně 1. Pokud lze jen číst, zkontrolujte oprávnění, režim firmwaru a stav výstupu.')
y = section(y, '401 nebo 403 při přihlášení', 'U 401 zkontrolujte uložené heslo. Staré údaje z access.json ani heslo OTA k přihlášení neslouží. U 403 otevřete web přímo přes IPv4 adresu ESP, povolte cookies a použijte odpovídající způsob přihlášení ze strany 2.')
y = section(y, '409 nebo zastaralé hodnoty', 'Mezitím mohl někdo změnit nastavení na panelu nebo v jiném klientu. Zvolte Ověřit stav. Porovnejte údaje s panelem a znovu posuďte, zda je původní příkaz ještě vhodný.')
note(y, 'Aktualizace a integrace', 'Před OTA ukončete záznam a ověřte OFF. Webovou aktualizaci popisuje strana 7. Volitelný server MCP umožňuje pouze čtení a běží mimo ESP.')
y = page(7, 'Správa zařízení a aktualizace', 'Pro správu se přihlaste v prohlížeči a otevřete ozubené kolo. API klíč nestačí.')
y = section(y, 'První připojení modulu · experimentální AP', 'Tento postup zatím prošel jen simulací. Nejprve připravte modul podle strany 8. Připojte se k síti RidenLink-XXXXXX s heslem ze setup-password.txt. Na http://192.168.4.1/ vyberte Wi-Fi 2,4 GHz, doplňte heslo sítě a název zařízení. Po připojení najděte novou IP v routeru.')
y = section(y, 'Změna Wi-Fi', 'Při vypnutém výstupu zvolte Vyhledat Wi-Fi, vyberte síť a zadejte heslo. Volbou Uložit síť zahájíte zkoušku připojení. Po úspěchu se ESP restartuje. Při neúspěchu se do 35 sekund začne vracet k původní konfiguraci. Připojení může mít jinou IP.')
y = section(y, 'Příprava aktualizace', 'Zastavte záznam CSV. Vypněte výstup na panelu a ověřte nulové hodnoty. Zkontrolovat aktualizace se dotáže GitHubu na stabilní vydání. Pro aktualizaci použijte soubor končící na -esp8266-ota.bin určený pro vaši instalaci. Ponechte původní název.')
y = section(y, 'Nahrání a ověření', 'Vyberte soubor a zvolte Nahrát a restartovat. Potvrďte verzi. Během přenosu neměňte nastavení na panelu a nevypínejte napájení. Počkejte na ověření restartu, nové verze a živého měření. Po restartu obnovte stránku a přihlaste se znovu.')
link(44,y+8,'Instalace, přechod z 0.7.0 a možnosti obnovy','docs/INSTALL-080.md')
note(y+24, 'Při ztrátě spojení', 'Počkejte alespoň 90 sekund. Ověřte adresu, stav panelu a verzi v diagnostice. Nahrání automaticky neopakujte. Pokud modul nenaběhne, může být nutná sériová obnova.')
y = page(8, 'Který soubor potřebuji?', 'Vydání 0.9.0 obsahuje dva obrazy pro ESP8266 se 4 MB flash. Před instalací porovnejte SHA-256 souboru s hodnotou v SHA256SUMS.txt.')
y = section(y, 'Funkční web s volbou aktualizace', 'Použijte ridenlink-0.9.0-esp8266-ota.bin. Modul musí důvěřovat podpisovému klíči tohoto vydání a mít shodnou konfiguraci. Vlastní sestavení může vyžadovat jiný klíč. Při odmítnutí souboru nejprve ověřte jeho původ a cílové zařízení.')
y = section(y, 'Přechod ze soukromé verze 0.7.0', 'Nejdřív potřebujete soukromý přechodový obraz sestavený v původním prostředí. Přenese konfiguraci do trvalého úložiště. Ověřte přihlášení a stav zařízení a teprve poté použijte webovou aktualizaci. Podrobný postup najdete v odkazu níže.')
y = section(y, 'Prázdný modul na stole', 'Použijte ridenlink-0.9.0-esp8266-factory.bin a vlastní device.bin. Na počítači se zdroji projektu spusťte python tools/device_config.py local/new-device. Příkaz vytvoří soukromou složku pro jediný modul. Zálohujte ji včetně hesel. Sériový postup je určen pro izolovaný modul mimo zdroj.')
y = section(y, 'Aplikace pro počítač', 'Pro Windows x64 stáhněte ZIP, pro Linux x64 archiv tar.gz. Aplikaci rozbalte podle strany 2. Z nabídky RidenLink můžete otevřít web připojeného ESP. Přihlášení správce probíhá přímo v prohlížeči.')
link(44,y+8,'Podrobný postup instalace a migrace', 'docs/INSTALL-080.md')
link(308,y+8,'Zapojení a sériová obnova', 'docs/HARDWARE.md')
note(y+24,'Co si ponechat v soukromí', 'Nesdílejte device.bin, soubory s hesly, soukromý klíč ani přechodový obraz. Při aktualizaci funkčního modulu zachovejte jeho instalační záznam.')
y = page(9, 'Vyhledání přístroje a čas', 'Po změně adresy v routeru můžete zdroj znovu najít v desktopu. Hodiny modulu ESP a hodiny na panelu RD6006 jsou nezávislé.')
y = section(y, 'Najděte správný modul', 'V nabídce RidenLink otevřete Připojení a zvolte Vyhledat přístroje v síti. Porovnejte nalezený model a adresu s údaji v routeru. Vyberte modul a uložte připojení. Pokud síť nepřenáší multicast, zadejte IPv4 ručně.')
y = section(y, 'První instalace z desktopu', 'Pouze pro samostatný ESP8266EX se 4 MB prázdné flash mimo zdroj. V nabídce RidenLink zvolte Instalace firmwaru, vyberte sériový port a ověřte identitu modulu. Zálohujte individuální hesla. Fyzické ověření instalátoru a prvního připojení přes AP ještě čeká na náhradní modul.')
y = section(y, 'Hodiny ESP', 'Při vypnutém výstupu se přihlaste jako správce na webu a otevřete nastavení. Čas lze jednorázově převzít z počítače nebo zadat server NTP a pásmo UTC či Praha. Uložte nastavení času. Prázdné pole serveru vypne NTP. Po restartu se načte nastavení, nikoli poslední čas.')
y = section(y, 'Když čas není dostupný', 'Do první synchronizace není známé datum ani čas. Při ztrátě spojení ESP pokračuje od poslední známé hodnoty. Po dvou hodinách bez obnovení se může stav synchronizace změnit na zastaralý. Délka měření vychází z doby běhu modulu.')
link(44,y+10,'Průvodce instalací','docs/DESKTOP-INSTALLER.md')
link(263,y+10,'Rozhraní API a čtení hodin panelu','docs/API.md')
note(y+24, 'Při startu zdroje', 'Počkejte na první platné měření. Před zapnutím výstupu porovnejte nastavení s panelem. Synchronizace ESP nemění čas RD6006.')
y = page(10, 'Úpravy pamětí a ochran', 'Před úpravou vypněte výstup a načtěte aktuální hodnoty. Použijte účet správce nebo klíč s právem zápisu.')
y = section(y, '1    Uložte zálohu', 'V části Profily načtěte paměti ze zdroje a uložte zálohu JSON. Zkontrolujte model a obsah předvoleb. Během úprav neměňte nastavení na fyzickém panelu.')
y = section(y, '2    Vyberte jedinou předvolbu M1 až M9', 'Zkontrolujte původní a navržené hodnoty U, I, OVP, OCP a OPP. Při kopírování nebo obnově ze zálohy ověřte číslo cílové paměti. Potvrďte změnu a načtěte výsledek znovu. Uložení předvolby výstup nezapne.')
y = section(y, '3    Zkontrolujte aktivní ochrany', 'M0 odpovídá aktuálnímu nastavení. Prahy ochran upravujte samostatně při OFF. Porovnejte je s mezemi napájení a zátěže. Zpětný odečet potvrzuje nastavení prahu. Skutečné vybavení ochrany vyžaduje samostatnou zkoušku.')
y = section(y, 'Když se stav změnil nebo chybí potvrzení', 'Přerušte úpravy. Některé registry již mohou být změněné. Načtěte skutečné hodnoty, porovnejte je se zálohou a opravte pouze dotčenou položku. Příkaz automaticky neopakujte.')
note(y, 'Jas a hodiny přístroje', 'RidenLink 0.9.0 umožňuje pouze čtení nastavení panelu a hodin RD6006. Zápisy jsou zablokované kvůli výpadku komunikace při zkoušce změny jasu.')

y = page(11, 'Měření přes síť', 'Pro propojení s měřicím softwarem lze použít SCPI nebo Modbus TCP. Obě služby poskytují pouze čtení a při první instalaci jsou vypnuté.')
y = section(y, '1    Povolte potřebnou službu', 'Při vypnutém výstupu otevřete v prohlížeči nastavení jako správce. Povolte vybraný protokol a ověřte, že naslouchá. Každý port obslouží jednoho klienta. Před změnou aplikace ukončete předchozí spojení.')
y = section(y, '2    Ověřte první odečet', 'Pro SCPI použijte TCP port 5025. Odešlete *IDN? a poté MEAS:VOLT? na samostatných řádcích s koncem LF. Pro Modbus TCP použijte port 502, jednotku 1 a funkci 03. Na adrese 519 je napětí v setinách voltu, na 520 proud v miliampérech.')
y = section(y, '3    Sledujte čerstvost dat', 'Při 115200 Bd se měřené U, I a P obnovují přibližně pětkrát za sekundu. Nastavení se čte dvakrát za sekundu a teploty jednou. Častější síťové dotazy mohou vrátit tentýž vzorek. Při chybě zkontrolujte stáří vzorku a čítače v diagnostice.')
link(44, y+12, 'Přehled příkazů SCPI a mapa registrů Modbus TCP', 'docs/PROTOCOLS.md')
note(y+24, 'Pouze v důvěryhodné síti', 'Protokoly přenášejí identitu a měření bez hesla a šifrování. Nepřesměrovávejte porty na internet. Po skončení měření nepotřebnou službu vypněte.')
c.save()
