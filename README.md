# QuickText – alias buttons for EuroScope

A small panel on the EuroScope radar screen with your vACC aliases, grouped by position.
Click an alias and it is typed into the command line – EuroScope fills in the data of the
selected aircraft (`$arr`, `$sid`, `$asquawk`, …). Nothing is sent until you press **Enter**.

![QuickText panel](screenshot.png)

- **Groups built from your alias file** – the sections of `alias.txt` become DEL, GND, TWR,
  RAD, VFR, GEN, HELP and AUTO, plus an **A-CDM** group (TOBT, TSAT, EOBT, …) and **FAV**
  with your own buttons. New aliases in an AIRAC update show up automatically.
- **EN / PL** switch – types `.ifr` or the Polish variant `..ifr`. Aliases without a Polish
  version are dimmed and fall back to English.
- **Favourites** – right-click any alias to add it to **FAV** (or remove it). Favourite aliases
  get a ★ in their own group too. The list is saved in `QuickText.txt`.
- **CLR** – clears the command line.
- Hover an alias to see its full text. Drag the header to move the panel, right-click it to
  collapse. Position and language are saved in your ASR.

Made for the EPWW (Poland) sector package, works with any alias file that uses
`;*** SECTION ***` headers.

## Download and install

1. Download `QuickText.dll` from the [latest release](../../releases/latest).
2. Put it in your sector's plugin folder, e.g. `C:\EPWW\EPWW\Plugins\QuickText\`.
3. EuroScope: **OTHER SET → Plug-ins… → Load** → `QuickText.dll`.
4. Select QuickText in the list and move **Standard ES radar screen** (and **Ground Radar
   display**, if you use it) to **Allowed to draw on types**.

On first start a `QuickText.txt` is created next to the DLL.

### Instalacja (PL)

Pobierz `QuickText.dll` z [ostatniego wydania](../../releases/latest), wrzuć do
`<sektor>\EPWW\Plugins\QuickText\`, w EuroScope **OTHER SET → Plug-ins… → Load**, potem zaznacz
QuickText i przenieś *Standard ES radar screen* do *Allowed to draw on types*.

## Configuration – `QuickText.txt`

```
# path to the vACC alias file, relative to the DLL or absolute
alias_file = ..\..\Alias\alias.txt

# custom group made of aliases (they are moved out of their sections)
group CDM = cdminfo, eobt, tobt, tsat, vdgs, flscdm, flsnra

# favourite aliases - QuickText updates this line when you right-click an alias
fav = ifr, rdclr, rbc, nofp

# your own FAV buttons:  Label = text
HELLO = Good day, radar contact.
```

After editing type `.qt reload` in EuroScope. `.qt` shows where the files are.

## Building

Requires Visual Studio 2022 (or Build Tools) with the C++ x86 tools.

```powershell
.\build.ps1
```

The output is `out\QuickText.dll` (32-bit, like EuroScope). The EuroScope SDK header and
import library are downloaded into `sdk\` from a pinned commit of
[kusterjs/CCAMS](https://github.com/kusterjs/CCAMS) and checked by SHA-256.
`preview.ps1` renders the panel to a bitmap without EuroScope.

## How it types

QuickText simulates key presses (`SendInput`), exactly as if you typed the alias yourself
followed by a space – so EuroScope's own alias expansion does the rest. CLR sends
End, Shift+Home, Delete.
