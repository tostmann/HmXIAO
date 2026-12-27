# HmXIAO

**Das HomeMatic-Funkmodul HM-MOD-RPI-PCB auf einem Seeed XIAO: Hardware für einen Funkzugang über USB und WLAN, der nicht am Rechner stecken muss.**

![HmXIAO im Gehäuse](img/HmXIAO_case_closed_usb.png)

*Rendering.*

Ein USB-Funkstick sitzt dort, wo der Rechner steht. Meistens ist das der schlechteste Platz im Haus für 868 MHz: unterm Schreibtisch, im Schrank, hinter dem Fernseher. HmXIAO hängt das Funkmodul HM-MOD-RPI-PCB an einen XIAO mit WLAN. Dann steht der Funkteil dort, wo der Empfang gut ist — eine Etage höher, am anderen Hausende, im Keller — und die Zentrale erreicht ihn übers Netz.

Der Träger ist eine Platine ohne aktive Elektronik: vier Widerstände, zwei Kondensatoren, vier Leisten. XIAO und Funkmodul werden gesteckt und lassen sich wieder abziehen.

**Zum Stand:** Platine und Gehäuse sind entworfen, gefertigt ist beides noch nicht. Firmware (Abschnitt 8) und AddOn (Abschnitt 9) sind mit einem XIAO ESP32-C6 und einem HM-MOD-RPI-PCB an OpenCCU 3.89.14 und 3.89.16 getestet, über USB und über WLAN. XIAO und Funkmodul waren dabei ohne diese Platine miteinander verdrahtet, und OpenCCU lief in einer virtuellen Maschine.

## Das brauchst du

| | |
|---|---|
| **Seeed XIAO ESP32-C6** | der Mikrocontroller mit WLAN, Briefmarkenformat |
| **HM-MOD-RPI-PCB** | das 868-MHz-Funkmodul von eQ-3 — als ELV-Bausatz mit Trägerplatine oder nackt, beides passt (Abschnitt 5) |
| **Platine HmXIAO10** | `gerber/Gerber_HmXIAO10.zip` hochladen, siehe unten |
| **10 Bauteile** | Liste unten, mit LCSC-Bestellnummern |
| **Gehäuse** | optional: 3D-Druck, zweiteilig, 59,4 × 46,6 × 26,0 mm, dazu zwei Schrauben (Abschnitt 7) |
| **WLAN-Antenne** | optional: externe Antenne am U.FL-Anschluss des XIAO |

## 1. Platine bestellen

`gerber/Gerber_HmXIAO10.zip` unverändert bei JLCPCB (oder einem anderen Hersteller) hochladen. Die Einstellungen:

| | |
|---|---|
| Maße | 47,50 × 41,91 mm |
| Lagen | 2 |
| Dicke | 1,6 mm |
| Material | FR-4, Kupfer 35 µm (1 oz) |
| Stopplack | blau (jede Farbe geht) |
| Oberfläche | beliebig |
| Kleinste Bohrung | 0,2 mm (Via 0,45 mm) |
| Kleinste Bahn / Abstand | 0,2 mm / 0,127 mm |

Die Einzeldateien liegen daneben in `gerber/`, falls du sie ansehen willst — derselbe Satz.

## 2. Bauteile

Stückliste mit Bestellnummern: `eagle/HmXIAO10_BOM.csv`, Bestückungsdaten: `eagle/HmXIAO10_CPL.csv`.

| Bauteil | Wert | Bauform | LCSC |
|---|---|---|---|
| R1, R3, R4 | 1 kΩ | 0603 | C21190 |
| R2 | 4,7 kΩ | 0603 | C23162 |
| C1 | 100 µF 6,3 V X5R | 1206 | C15008 |
| C2 | 100 nF 50 V X7R | 0603 | C1591 |
| J1, J2 | Buchsenleiste 1×7, 2,54 mm, 8,5 mm hoch | THT | C2832270 |
| J3 | Stiftleiste 2×6, 2,54 mm | THT | C492423 |
| J4 | Buchsenleiste 1×6, 2,0 mm, 4,3 mm hoch | THT | C2925553 |

## 3. Schaltplan

![Schaltplan](img/HmXIAO10_sch.png)

Zum Drucken: [HmXIAO10_sch.pdf](eagle/HmXIAO10_sch.pdf), A4 quer. Die EAGLE-Datei liegt daneben in `eagle/`.

## 4. Bestücken

Erst die sechs SMD-Teile, dann die vier Leisten. Alles sitzt oben, die Unterseite bleibt leer.

**J1 und J2** nehmen den XIAO auf. **J3** und **J4** sind zwei Nester für das Funkmodul — bestücke beide, gesteckt wird immer nur eines (siehe Abschnitt 5).

R1 und R2 gehören zum Reset: 1 kΩ in Reihe zu D0, 4,7 kΩ als Pull-up, der den Reset auf High hält, solange der XIAO den Pin nicht treibt.

![HmXIAO10 von oben](img/HmXIAO10_top.png)
![HmXIAO10 von schräg](img/HmXIAO10_iso_front.png)

*Renderings.*

## 5. Das Funkmodul: zwei Wege auf der Platine

Du kannst das Funkmodul auf zwei Arten aufstecken. Beide Leisten sind bestückt, **gesteckt wird immer nur eine** — sie teilen sich UART und Reset. Und wenn du es nur ausprobieren willst, geht es auch ganz ohne Platine: siehe unten.

### J3 — das komplette ELV-Board

![ELV-Trägerboard auf J3](img/HmXIAO10_j3_carrier.png)

Der ELV-Bausatz besteht aus einer Trägerplatine, dem Funkmodul mit Drahtantenne und zwei Leisten; die SMD-Teile sind vorbestückt, der Rest wird nach der ELV-Anleitung eingelötet. Fertig ergibt das ein Board mit 2×6-Buchsenleiste. Das steckst du auf **J3**, die 2×6-Stiftleiste, genau wie auf einem Raspberry Pi. Pin 1 ist im Silk mit „1 3V3" markiert.

- Gelötet wird nur, was die ELV-Anleitung ohnehin verlangt.
- Die Drahtantenne bleibt ungekürzt; das Gehäuse ist auf diesen Fall gerechnet.
- Der Aufbau wird hoch: Träger, Modul und Antenne stapeln sich.
- R3, R4, C1 und C2 auf dieser Platine werden dann nicht gebraucht — dieselben Bauteile sitzen schon auf dem ELV-Board.

### J4 — das nackte Modul

![nacktes Funkmodul auf J4](img/HmXIAO10_j4_bare.png)

Hast du das Funkmodul einzeln — oder einen ELV-Bausatz, den du nicht ganz zusammenbauen willst —, lötest du nur die 2-mm-Stiftleiste ins Modul, wie es die ELV-Anleitung in Bild 3 zeigt, und steckst es flach auf **J4**, die 1×6-Buchsenleiste im 2-mm-Raster. Die ELV-Trägerplatine bleibt dann übrig. R3, R4, C1 und C2 übernehmen deren Rolle — deshalb gehören sie auf die Platine, auch wenn du J3 benutzt.

> **Auf die Richtung achten:** Andersherum eingelötet dreht sich die Pinfolge um. Die ELV-Anleitung zeigt in Bild 3, wie herum die Leiste ins Modul gehört.

- Flacher Aufbau: Das Modul sitzt direkt auf der Buchse.
- **Das Etikett des Moduls zeigt nach oben** — im Silk steht „label up" neben der Buchse.
- Das Gehäuse ist auf diesen Fall nicht gerechnet: Der Antennendraht liegt tiefer und wird nicht wie vorgesehen geführt.

Die beiden Bilder sind schematisch: Die Körper von Modul und Träger sind nachgebaut, keine Herstellermodelle; der Antennendraht ist nicht gezeichnet, und die Höhen sind nicht gemessen.

### Ohne Platine: mit Kabeln

Die Platine ist nicht nötig, um die Schaltung aufzubauen. Es sind fünf Leitungen zwischen XIAO und Funkmodul, dazu zwei Widerstände für den Reset. Mit Steckbrücken auf einem Steckbrett ist das dieselbe Schaltung — unordentlicher, aber zum Ausprobieren reicht es. Die Firmware steht in Abschnitt 8.

| XIAO | | ELV-Träger (Pin wie am Raspberry Pi) | nacktes Modul (Stift) |
|---|---|---|---|
| 3V3 | → | 1 (3V3) | 1 (+UB) |
| GND | → | 6 und 9 (GND) | 2 (GND) |
| D6 | → | 8 (TXD) | 6 (RX) |
| D7 | ← | 10 (RXD) | 5 (TX) |
| D0 | → 1 kΩ → | 12 (GPIO18, Reset) | 4 (C2CK/RST) |

Dazu 4,7 kΩ von D0 nach 3V3 als Pull-up.

> **Den 5V-Pin des XIAO nicht anschließen.** Das Funkmodul verträgt 1,8 bis 3,6 V (ELV-Anleitung, Seite 2); am XIAO liegt 5V direkt neben GND und 3V3. Nur spannungslos verdrahten und stecken.

Die Namen in der Spalte ELV-Träger sind die des Raspberry Pi: Pin 8 ist TXD **des Rechners** und führt in das Modul hinein — in der ELV-Anleitung heißt derselbe Anschluss deshalb „RX". Wer beide Blätter nebeneinander hat, vertauscht hier leicht.

Beim **ELV-Träger** brauchst du sonst nichts: die 1 kΩ in den UART-Leitungen und die Kondensatoren sitzen dort schon. Beim **nackten Modul** kommen sie dazu: je 1 kΩ in die beiden UART-Leitungen und 100 µF plus 100 nF direkt an +UB und GND. Seine Stifte stehen im 2-mm-Raster — übliche Steckbrücken passen dort nicht, nur am ELV-Träger.

Die Stiftnummern sind die aus dem Schaltbild der ELV-Anleitung (Bild 1). Welcher Stift am Modul die 1 ist, ist hier nicht belegt; im Zweifel nimm den ELV-Träger — dessen Buchsenleiste sitzt auf den Pins 1 bis 12 des Expansion-Headers wie am Raspberry Pi (ELV-Anleitung, Bild 7).

Genau das macht die Platine, nur ohne Kabelsalat und mit Gehäuse. Die maßgebliche Quelle ist der Schaltplan in Abschnitt 3.

## 6. Zusammenstecken

XIAO auf J1/J2, **USB-Buchse zum Platinenrand**, wie der Silk „< USB" zeigt. Um 180° verdreht gesteckt liegen die 5 V des XIAO auf der UART-Leitung zum Funkmodul, und GND und 3,3 V landen auf Anschlüssen, die auf der Platine kein Netz haben. Vor dem ersten Einschalten die Steckrichtung prüfen.

Funkmodul auf J3 **oder** J4 — **nie beide**. Das Funkmodul nur spannungslos aufstecken.

Benutzt werden fünf Anschlüsse des XIAO: 3V3, GND, D0 als Reset zum Funkmodul, D6 und D7 als UART. Die übrigen bleiben frei.

## 7. Gehäuse

![Gehäuse offen](img/HmXIAO_case_open.png)

Zweiteilig, für den 3D-Druck, gerechnet auf das ELV-Trägerboard auf J3. Die Originaldrahtantenne bleibt ungekürzt: Klemmrippen in der Unterschale führen sie in definierter Höhe über der Platine, ein Sattel im Deckel hält sie. Im Deckel sitzt ein Klebefeld für eine externe WLAN-Antenne am U.FL-Anschluss des XIAO.

> **Gedruckt ist das Gehäuse noch nicht.** Geprüft ist es nur am Rechner: Die Platine, ein XIAO ESP32-C6, das ELV-Trägerboard mit seinem Draht, die Schrauben und ein USB-Stecker passen ohne Überschneidung hinein, und der Deckel lässt sich darüber schließen. Die Maße des ELV-Trägerboards sind dafür aus den Fotos der ELV-Anleitung abgelesen, geschätzt auf 0,3 mm genau. Reichweite und Empfang im Gehäuse sind nicht gemessen. Lass deshalb zuerst nur einen Satz drucken.

### Drucken

| | |
|---|---|
| Unterschale | [HmXIAO_case_base_v1.3.stl](case/HmXIAO_case_base_v1.3.stl), 59,4 × 46,6 × 19,7 mm |
| Deckel | [HmXIAO_case_lid_v1.3.stl](case/HmXIAO_case_lid_v1.3.stl), 59,4 × 46,6 × 20,0 mm |
| Einheit | mm |
| Material | Nylon (PA11 oder PA12) im MJF-Verfahren; für andere Verfahren ist das Gehäuse nicht ausgelegt |
| Wandstärke | 2 mm, an der Lippe des Deckels 0,8 mm |
| Schrauben | zwei Stück 2,5 × 8 mm, selbstformend für Kunststoff, Kopf bis 5 mm Durchmesser |

Innen steht in jedem Teil seine Kennung: `HB v1.3` in der Unterschale, `HL v1.3` im Deckel. Die Platine muss 1,6 mm dick sein wie in Abschnitt 1.

### Zusammenbauen

![Gehäuse, auseinandergezogen](img/HmXIAO_case_explode.png)

*Rendering. Gelb im Deckel: die WLAN-Antenne mit ihrem Kabel, sie ist optional.*

1. Pulverreste entfernen, vor allem aus den Löchern der beiden Säulen im Deckel und aus den vier Schlitzen in der Unterschale.
2. XIAO und ELV-Trägerboard auf die Platine stecken (Abschnitte 5 und 6). Unter der Platine sind 2,2 mm frei; längere Lötstifte kürzen.
3. Den Antennendraht mit etwa 4 mm Radius biegen: von der Lötstelle knapp 16 mm geradeaus, dann 12 mm senkrecht nach unten. Von dort läuft er 4,5 mm über der Platine an der Wand gegenüber der USB-Öffnung entlang und um die Ecke. Die ELV-Anleitung (Seite 4) führt ihn anders. Beim Biegen den Draht dicht an der Lötstelle festhalten, damit sie keinen Zug bekommt.
4. Die Platine gerade von oben in die Unterschale senken, bis sie aufliegt, und den Draht in die vier Schlitze drücken. Hält er nicht, einen Tropfen Kleber in einen Schlitz geben.
5. Nur mit externer WLAN-Antenne: Die Folie in das ebene Feld im Deckel kleben, Platz ist für 40 × 20 mm, das Kabel zur USB-Seite hin. Den Stecker des Kabels auf den U.FL-Anschluss des XIAO drücken. Den Rest des Kabels flach über dem XIAO in eine Schleife legen, nicht unter die Säulen des Deckels. Die Firmware muss auf diese Antenne umgestellt werden (Abschnitt 8).
6. Den Deckel senkrecht aufsetzen. Der Sattel greift dabei über das obere Stück des Drahts.
7. Die beiden Schrauben von unten eindrehen. Sie formen ihr Gewinde selbst: nur mit den Fingerspitzen drehen und aufhören, sobald der Kopf aufliegt und die Fuge zu ist.

Die zwei Langlöcher im Deckel liegen über den Tastern und LEDs des XIAO ESP32-C6. Von oben gesehen, mit der USB-Öffnung links, gehört das obere zu BOOT und der Benutzer-LED, das untere zu RESET und der Ladeanzeige. Die Taster erreichst du mit einem dünnen Stift.

### Ändern

Die Quelle liegt daneben, für [OpenSCAD](https://openscad.org/): `case/hmxiao_case.scad` ist das Gehäuse, `case/hmxiao_layout.scad` alles, was darin sitzt, `case/board_data.scad` enthält die Maße der Platine. So entstehen die beiden Teile:

    openscad -D 'cpart="base"' -o base.stl case/hmxiao_case.scad
    openscad -D 'cpart="lid"' -o lid.stl case/hmxiao_case.scad

Die Kennung braucht die Schrift Liberation Sans, unter Debian im Paket `fonts-liberation`.

## 8. Firmware

Der Ordner `firmware/` enthält den Quelltext einer offenen Firmware für den XIAO ESP32-C6, Version 0.1.9; das fertige Abbild liegt in `docs/firmware/`. **Getestet** ist diese Version auf einem XIAO ESP32-C6 mit einem HM-MOD-RPI-PCB an OpenCCU 3.89.14 und 3.89.16, über USB mit dem AddOn und über WLAN. OpenCCU erkennt das Funkmodul und betreibt damit HomeMatic und Homematic IP. Mit 3.89.14 wurden eine Steckdose HmIP-PS-2 und ein nachgebildeter HomeMatic-Schaltaktor geschaltet; im laufenden Betrieb kamen alle Befehle und alle Rückmeldungen an. Mit 3.89.16 wurde der nachgebildete Schaltaktor geschaltet, über USB und über WLAN: Im laufenden Betrieb kamen alle Befehle und alle Rückmeldungen an. Von 455 Meldungen, die er von sich aus schickte, bekam er 431 quittiert. 18 der 24 fehlenden Quittungen fielen in die letzten Sekunden, bevor der `HMIPServer` der CCU fertig gestartet war: bei allen vier beobachteten Starts über WLAN jeweils 2 bis 6 nacheinander, bei dem einen über USB keine. Die anderen sechs fehlten einzeln. Ob das mit 3.89.14 oder ohne den XIAO genauso ist, ist nicht geprüft. Von Homematic IP ist dort nur der Empfang geprüft, über WLAN: Eine Kontakt-Schnittstelle HmIP-SCI meldete Öffnen und Schließen. Den Datenweg hat zusätzlich die Prüffassung (unten, UART intern zurückgeschleift) in beide Richtungen geprüft.

**Nicht geprüft** sind Reichweite und Empfang und das Anlernen neuer Homematic-IP-Geräte, mit OpenCCU 3.89.16 außerdem das Schalten von Homematic-IP-Geräten. Zum Update der Funkmodul-Firmware siehe Abschnitt 10.

Die Firmware reicht die UART-Verbindung zum Funkmodul weiter, mehr nicht. Was das Modul sendet, geht unverändert hinaus, und was hereinkommt, geht unverändert an das Modul. Ausnahme: Solange Improv bereit ist (unten), fängt sie Improv-Nachrichten am USB-Port ab und antwortet selbst. Beim Start setzt sie das Funkmodul zurück, über WLAN außerdem immer dann, wenn auf der CCU das erste Programm das Funkmodul öffnet. Zwei Wege sind gleichzeitig offen:

- **USB:** Am USB-Port des XIAO liegen die Bytes des Moduls roh an. Nach einem Reset des XIAO kann davor die Startmeldung des ESP32-C6-ROM stehen; ein Client muss sie überlesen. In der Messung mit Version 0.1.5 (ohne Funkmodul, UART intern zurückgeschleift) kamen 4096, 6000, 8000 und 9000 Byte, je ohne Pause vom Rechner gesendet, in drei Läufen jedes Mal vollständig zurück. Von Stößen zu 16000 Byte kamen in 60 Läufen jeweils die ersten 9792 bis 10304 Byte unverändert zurück, dahinter fehlten Bytes. Solange Improv bereit ist (unten), kamen Stöße zu 9000 Byte in 15 Läufen ebenfalls vollständig zurück; von Stößen zu 16000 Byte kamen in 30 Läufen jeweils die ersten 10688 bis 11520 Byte unverändert zurück. Der USB-Port bremst den Rechner nicht. Mit der CCU verbindet ihn das AddOn (Abschnitt 9). Die Baudrate spielt keine Rolle, mit einer Ausnahme: Stellt der Rechner sie auf 134 oder 150, setzt die Firmware das Funkmodul zurück. Für den nächsten Reset ist der jeweils andere Wert zu nehmen, weil Linux nur Änderungen überträgt.
- **WLAN:** Die Firmware antwortet wie eine HB-RF-ETH-Platine, über UDP auf Port 3008. Das Protokoll ist aus dem Kernelmodul `hb_rf_eth` abgeleitet. Die CCU braucht dafür die IP-Adresse des XIAO: im AddOn (Abschnitt 9) oder, ohne AddOn, in ihren erweiterten Einstellungen unter „IP-Adresse (HB-RF-ETH)“. Im Router heißt der XIAO `hmxiao-` mit den letzten vier Stellen seiner MAC-Adresse. Eine Anmeldung kennt das Protokoll nicht: Jeder Rechner im selben Netz kann das Modul darüber benutzen. Pakete, die unterwegs fragmentiert wurden, weil der Weg eine kleinere MTU als 1500 hat, setzt die Firmware wieder zusammen. Startet der XIAO im Betrieb neu, vergibt die Firmware eine neue Sitzungsnummer; daran erkennt OpenCCU den Neustart und startet ihren Funkdienst `multimacd` neu (geprüft mit 3.89.14 und 3.89.16).

Senden darf immer nur einer der beiden Wege; der andere kommt erst nach 5 s ohne Senden zum Zug. Was das Modul sendet, geht an beide.

HB-RF-ETH stammt von Alexander Reinert; die Kernelmodule dazu (`generic_raw_uart`, `hb_rf_eth`) liegen in seinem [piVCCU-Projekt](https://github.com/alexreinert/piVCCU).

**WLAN einrichten:** über [Improv](https://www.improv-wifi.com/) am USB-Port, ohne Zugangsdaten in der Firmware. Improv ist nach dem Einschalten bereit. Es schließt nach 120 s ohne Improv-Nachricht, mit gespeicherten Zugangsdaten nach 30 s, spätestens nach einer Stunde. Das geht mit dem Web-Flasher (unten) oder mit dem AddOn (Abschnitt 9).

**Flashen** im Browser: Der [Web-Flasher](https://tostmann.github.io/HmXIAO/) läuft in Chrome und Edge am Rechner und richtet auch das WLAN ein. Danach öffnet „Visit Device“ die Seite noch einmal und zeigt oben die IP-Adresse des XIAO. Mit dem AddOn geht es ohne Rechner, direkt an der CCU. Oder mit esptool:

    esptool.py --chip esp32c6 write_flash 0x0 docs/firmware/HmXIAO-0.1.9-esp32c6.bin

Das Abbild enthält Bootloader, Partitionstabelle und Firmware. Web-Flasher und esptool löschen damit die gespeicherten WLAN-Zugangsdaten; danach also Improv erneut. Das AddOn behält sie.

**Bauen** mit PlatformIO im Ordner `firmware/`: `pio run -e hmxiao`. PlatformIO holt dafür ESP-IDF 5.5.3. Zu einem Abbild wie dem in `docs/firmware/` fügt esptool die Teile im Ordner `firmware/.pio/build/hmxiao/` zusammen: `esptool.py --chip esp32c6 merge_bin -o HmXIAO.bin 0x0 bootloader.bin 0x8000 partitions.bin 0xd000 ota_data_initial.bin 0x10000 firmware.bin`. `pio run -e hmxiao_loopback` baut eine Prüffassung, die den UART intern zurückschleift; sie ist nicht für den Betrieb. Beim ersten Bau legt PlatformIO `firmware/sdkconfig.hmxiao` an, für die Prüffassung `sdkconfig.hmxiao_loopback`. Danach gelten deren Werte: Ein späteres `sdkconfig.defaults` ändert nichts mehr an dem, was dort schon steht, auch nicht an einem Eintrag „is not set“. Nach einem Update der Quellen diese Dateien deshalb löschen und neu bauen.

**Antenne:** Die Firmware nimmt die Antenne auf dem XIAO. Für eine Antenne am U.FL-Anschluss, etwa im Klebefeld des Deckels (Abschnitt 7), in `firmware/sdkconfig.defaults` die Zeile `CONFIG_HMXIAO_WIFI_EXT_ANTENNA=y` einkommentieren, eine vorhandene `firmware/sdkconfig.hmxiao` löschen und neu bauen.

Die GPIO-Nummern hinter D0, D6 und D7 sind je XIAO-Typ verschieden; die Platine ist für den XIAO ESP32-C6 ausgelegt.

> **Nicht verwechseln:** Gemeint ist das HM-MOD-RPI-PCB. Das neuere RPI-RF-MOD ist ein anderes Modul; dafür ist diese Platine nicht ausgelegt.

## 9. AddOn für OpenCCU

Das AddOn verbindet den XIAO mit der CCU, über USB oder über WLAN. Es installiert auch die Firmware und richtet das WLAN ein. Die Bilder zeigen OpenCCU 3.89.16; MAC-Adresse, IP-Adresse und Netzname darin sind Beispielwerte.

### Installieren

1. In der WebUI unter Einstellungen → Systemsteuerung → Zusatzsoftware die Datei [hmxiao-addon-0.1.3.tar.gz](https://tostmann.github.io/HmXIAO/addon/hmxiao-addon-0.1.3.tar.gz) auswählen und installieren (sie liegt auch hier in `docs/addon/`). Nach dem Hochladen fragt die CCU mit „Installation starten“ noch einmal nach.

   <img src="img/addon_1_upload.png" width="600" alt="Zusatzsoftware: Datei ausgewählt, Knopf Installieren">

2. Den XIAO an einen USB-Port der CCU stecken, auch wenn er später über WLAN laufen soll.
3. In der Liste der Zusatzsoftware bei HmXIAO auf „Einstellen“ klicken.

   <img src="img/addon_2_list.png" width="600" alt="Zusatzsoftware: HmXIAO mit dem Knopf Einstellen">

4. Den XIAO auswählen und die Firmware installieren. Das dauert knapp eine Minute.

   <img src="img/addon_3_firmware.png" width="600" alt="XIAO ausgewählt, Meldung: Firmware 0.1.9 ist installiert">

> **Vor dem Neustart:** Hat das Funkmodul eine andere Firmware als die, die OpenCCU mitbringt, spielt OpenCCU beim Hochfahren ihre eigene auf. Abschnitt 10 beschreibt, was dabei zu beachten ist und wie man es verhindert. Nicht getestet ist der Umstieg einer CCU, die schon ein Funkmodul und angelernte Geräte hat: vorher eine Systemsicherung anlegen.

### Über USB

1. „Per USB“ wählen, speichern und die CCU neu starten.

   <img src="img/addon_4_usb.png" width="600" alt="Per USB ausgewählt">

2. Nach dem Neustart steht oben auf der Seite, dass der Stick verbunden ist und welches Funkmodul die CCU gefunden hat.

   <img src="img/addon_5_usb_running.png" width="600" alt="Per USB verbunden, Funkmodul HM-MOD-RPI-PCB 2.8.6">

### Über WLAN

1. Netzwerk und Passwort eintragen und „Stick verbinden“ wählen.

   <img src="img/addon_6_wifi.png" width="600" alt="Netzwerk und Passwort eingetragen">

2. Das AddOn trägt die IP-Adresse ein und stellt auf „Über WLAN“ um. Speichern, den XIAO an seinen Platz bringen und die CCU neu starten. Den Router so einstellen, dass der XIAO immer dieselbe Adresse bekommt.

   <img src="img/addon_7_wifi_connected.png" width="600" alt="Über WLAN ausgewählt, IP-Adresse eingetragen">

3. Nach dem Neustart steht oben auf der Seite:

   <img src="img/addon_8_wifi_running.png" width="600" alt="Über WLAN verbunden, Funkmodul HM-MOD-RPI-PCB 2.8.6">

### Gut zu wissen

Ein eigenes Kernelmodul bringt das AddOn nicht mit. Über USB antwortet ein kleiner Dienst auf der CCU wie eine HB-RF-ETH-Platine, und das Kernelmodul `hb_rf_eth` von OpenCCU verbindet sich mit ihm. Auch der Dienst setzt das Funkmodul zurück, wenn das erste Programm es öffnet.

- Das AddOn braucht OpenCCU mit diesem Kernelmodul, für aarch64 oder x86_64. Getestet ist es in virtuellen Maschinen: für x86_64 mit OpenCCU 3.89.14 und 3.89.16 und echtem Funkmodul, für aarch64 mit OpenCCU 3.89.14, nur über USB und mit einem nachgebildeten Funkmodul. Auf einem Raspberry Pi ist es noch nicht gelaufen.
- Läuft die CCU in einem Container (Docker, LXC), bietet das AddOn nur den Weg über WLAN an: Das Kernelmodul arbeitet im Netz des Wirts und erreicht einen Dienst in einem Container mit eigenem Netz nicht. Getestet ist der Betrieb im Container nicht.
- Wird der XIAO im Betrieb abgezogen und wieder angesteckt, geht es von selbst weiter. Im Test mit OpenCCU 3.89.14 schalteten HomeMatic und Homematic IP nach rund zwei Minuten wieder, nach einem Neustart des XIAO im WLAN nach zwei bis drei. Mit OpenCCU 3.89.16 schaltete HomeMatic in beiden Fällen nach gut einer Minute wieder (je ein Versuch). Fehlt er beim Start der CCU, wartet sie 10 s auf ihn und läuft dann ohne Funkmodul weiter; sobald er steckt, die CCU neu starten.
- Fällt im Betrieb über USB der Strom aus, dauert der nächste Start der CCU einmalig länger, im Test rund 35 s.
- Im Betrieb über USB steht in den erweiterten Einstellungen der CCU unter „IP-Adresse (HB-RF-ETH)“ 127.0.0.1. Das trägt das AddOn ein, dort nichts ändern.
- Nach dem Deinstallieren die CCU neu starten.
- Eine CCU kann nur eine HB-RF-ETH benutzen. Ist schon eine andere eingetragen, fragt das AddOn nach, bevor es ihre Adresse ersetzt.

**Bauen:** `addon/build.sh AUSGABEORDNER docs/firmware`. Das Skript braucht zig als C-Compiler (`pip install ziglang==0.13.0`).

## 10. Update der Funkmodul-Firmware

Hat das Funkmodul eine andere Firmware als die, die OpenCCU mitbringt (Version 2.8.6 bei OpenCCU 3.89.14 und 3.89.16), spielt OpenCCU ihre beim Hochfahren von selbst auf. Im Test mit OpenCCU 3.89.14 gelang das dreimal von dreimal, einmal über USB und zweimal über WLAN. Nach den beiden Updates auf 2.8.6 wurde auch geschaltet, HomeMatic und Homematic IP; alle Befehle und alle Rückmeldungen kamen an.

- Auf x86_64 brauchte OpenCCU dafür jedes Mal zwei Anläufe, weil ihr Update-Programm dort die laufende Firmware des Funkmoduls nicht erkennt. Damit der zweite gelingt, setzen AddOn und Firmware das Funkmodul zurück, wenn das erste Programm es öffnet.
- Aus demselben Grund steht danach auf der Hilfeseite der WebUI als Firmware-Version „not“, und über WLAN meldet OpenCCU beim Hochfahren „ERROR“. Beides heißt nicht, dass das Update gescheitert ist. Nach dem nächsten Start stimmte die Anzeige wieder.
- Geprüft ist das Update auf x86_64 zwischen den Versionen 2.2.1 und 2.8.6, nicht von einer 1.x aus und nicht auf einem Raspberry Pi.
- Wer es nicht möchte, legt vorher auf der CCU die leere Datei `/etc/config/force-no-coprocessor-update` an. Solange es sie gibt, unterbleibt jedes Update des Funkmoduls.
- Bricht ein Update ab, hat das Funkmodul keine lauffähige Firmware mehr, und OpenCCU erkennt es nicht. Dann die CCU neu starten und auf ihr per SSH den folgenden Befehl ausführen. Hat er geklappt, erscheint nach rund 30 s „OK“; danach die CCU noch einmal neu starten. Geprüft sind diese Schritte einzeln, nicht am Stück an einem Funkmodul ohne Firmware.

      eq3configcmd update-coprocessor -p /dev/raw-uart -t HM-MOD-UART -u -f -d /firmware/HM-MOD-UART && echo OK

## Inhalt dieses Repos

| | |
|---|---|
| `eagle/` | Schaltplan und Board (EAGLE 6.5), Schaltplan als PDF, Stückliste mit LCSC-Nummern, Bestückungsdaten |
| `gerber/` | Fertigungsdaten, einzeln und als Zip zum Hochladen |
| `case/` | Gehäuse: Unterschale und Deckel als STL, dazu die Quelle für OpenSCAD |
| `img/` | Schaltplan als PNG, Ansichten von Platine und Gehäuse, Bilder der Einrichtung |
| `firmware/` | Quelltext der Firmware (ESP-IDF, PlatformIO) |
| `addon/` | Quelltext des AddOns für OpenCCU |
| `docs/` | [Web-Flasher](https://tostmann.github.io/HmXIAO/); in `docs/firmware/` das fertige Abbild und die Lizenztexte dazu, in `docs/addon/` das fertige AddOn |

## Lizenz

Copyright (C) 2026 Dirk Tostmann

Die Hardware und alle Dateien, für die unten nichts anderes steht, stehen unter der GNU General Public License, **Version 2 — nur diese Version**. Der Lizenztext steht in [LICENSE](LICENSE). Ohne jede Gewährleistung; siehe Abschnitte 11 und 12 der Lizenz.

Für Firmware und AddOn gilt:

- Der Quelltext in `firmware/` und `addon/` steht unter der GPL, **Version 2 oder (nach deiner Wahl) jede spätere Version**.
- `firmware/components/improv_wifi/` steht unter der MIT-Lizenz; siehe die `LICENSE` dort.
- Das fertige Abbild in `docs/firmware/` enthält außerdem ESP-IDF von Espressif (Apache-Lizenz 2.0) und weitere Fremdbestandteile, darunter FreeRTOS, lwIP, wpa_supplicant, Mbed TLS, newlib und die Laufzeitbibliotheken von GCC. Rechteinhaber und Lizenztexte stehen in [THIRD-PARTY.txt](docs/firmware/THIRD-PARTY.txt). Die Apache-Lizenz 2.0 hält die FSF für vereinbar mit der GPL Version 3, nicht mit Version 2 ([apache.org](https://www.apache.org/licenses/GPL-compatibility.html)). Das Abbild steht deshalb unter der GPL Version 3. Die Texte von GPL 3 und Apache 2.0 liegen in `docs/firmware/`.
- WLAN, Funk-PHY und Koexistenz liefert Espressif nur als Objektcode. Für die Verbindung damit gilt eine Zusatzerlaubnis nach Abschnitt 7 der GPL Version 3, siehe [LICENSE-EXCEPTION.txt](firmware/LICENSE-EXCEPTION.txt).
- Das fertige AddOn in `docs/addon/` enthält dieses Abbild samt Lizenztexten und das Programm aus `addon/src/`, statisch gebunden mit der C-Bibliothek [musl](https://musl.libc.org/) und Laufzeitcode von [Zig](https://ziglang.org/) (beide MIT-Lizenz, Texte in `addon/package/THIRD-PARTY.txt`).

Im Bestückungsdruck der Platine steht das Open-Source-Hardware-Zahnrad. Es stammt von Macklin Chaffee (2011) und steht laut [oshwa.org](https://oshwa.org/resources/open-source-hardware-logo/) unter CC-SA — das gilt für das Zahnrad weiter, die GPL für alles andere. Verwenden darf es, wessen Hardware der Open Source Hardware Definition entspricht.
