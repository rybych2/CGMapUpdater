# Map downloader manual

[Русская версия](manual.ru.md) · [Installation](installation.en.md)

- [Quick start](#quick-start)
- [Speed cameras and the OpenSpeedcam account](#speed-cameras-and-the-openspeedcam-account)
- [The map list](#the-map-list)
- [Buttons](#buttons)
- [Downloading](#downloading)
- [Map optimization](#map-optimization)
- [The CityGuide patch](#the-cityguide-patch)
- [Settings](#settings)
- [Updating the downloader](#updating-the-downloader)
- [No internet](#no-internet)
- [How to restore the previous map](#how-to-restore-the-previous-map)
- [Hidden CityGuide menu items](#hidden-cityguide-menu-items)
- [Program files](#program-files)
- [Settings file](#settings-file)
- [Questions](#questions)

## Quick start

1. Connect the head unit to Wi-Fi, for example to your phone's hotspot.
2. In CityGuide open Settings → Maps and tap "Update maps". CityGuide closes and the downloader opens in a few seconds.
3. Tap the gear icon, then "Countries", select the countries you need and press "Done".
4. For speed cameras, enter your openspeedcam.net login and password in the settings, [see below](#speed-cameras-and-the-openspeedcam-account).
5. In the list select "Speed cameras", your regions and the overview map of the country (code with `OVRV`). Small countries have a single map (code with `FULL`) and no overview map.
6. Press "Download" and wait for the result at the bottom of the window.
7. Close the downloader with the red cross. CityGuide starts by itself, already with the new maps.

Starting the downloader from CityGuide has been tested with the stock shell of the head unit and with VestaHome. With other custom shells it is not guaranteed: close CityGuide and start `CGMapUpdater.exe` from the CityGuide folder separately, through a launcher or the engineering menu.

## Speed cameras and the OpenSpeedcam account

The camera database comes from [openspeedcam.net](https://openspeedcam.net). To download it you need your own account:

1. Register at [openspeedcam.net](https://openspeedcam.net) on a phone or a computer.
2. In the downloader tap the gear icon.
3. Tap "OpenSpeedcam login", type the login on the on-screen keyboard and press "Done". Enter the password the same way: it is hidden by asterisks, press "Show" to see it. The "абв" key switches to Russian letters, "#+=" to symbols.
4. Go back to the list, select the first row, "Speed cameras", and press "Download".

If the camera row says "OSC" after downloading, the sign-in worked. If it says "wrong login or password", check them in the settings.

The password is stored in the settings file as plain text. For openspeedcam.net, use a password you do not use anywhere else.

**Without an account** the downloader takes cameras from a fallback link: Russia only, updated less often.

**Which countries.** Cameras are requested for the countries of the selected maps, five at most at a time. If no maps are selected, the countries of the installed maps are used.

**"Cameras: my maps" and "Cameras: country".** The first mode keeps only cameras within the selected maps that are already downloaded, plus about 5 km. The file is smaller. The second mode keeps the cameras of the whole country, or of all countries whose maps are selected.

**What is included:** fixed cameras, red light and lane control, average speed cameras and mobile speed traps. Mobile traps are included only if confirmed within the last two years. Police posts, dummy cameras, speed bumps and other warnings are left out.

## The map list

Tap a row to select or clear it. The selection is saved at once. On the first start, the maps already present in the navigator are selected. Scroll with a finger or with "Up" and "Down".

| Status | Meaning |
|---|---|
| "not installed" | the map is not on the head unit |
| "new version available" | the map on the server is newer or different |
| "up to date" | the map is the same as on the server |
| "will be optimized" | the map is up to date; "Download" will remove duplicates from it |
| "not checked" | the version has not been compared yet |
| "old slimming, full map needed" | an old downloader version simplified the map; "Download" will replace it with the full one |

The downloader compares the contents of the files, not their dates. Checking a large map may take a minute or two.

Map names are shown in Russian in every interface language; use the country and the map code.

## Buttons

| Button | What it does |
|---|---|
| "Download" / "Stop" | downloads the selected items or stops the download |
| "Selected only" / "Show all" | shows only the selected maps or the whole list |
| "Refresh list" | loads the map list from the server again |
| "Optimize: yes / no" | turns [map optimization](#map-optimization) on or off |
| "Cameras: my maps / country" | which [cameras](#speed-cameras-and-the-openspeedcam-account) to keep |
| Gear | [settings](#settings) |
| Grey with a line | minimizes the window, the download goes on; return with the navigation button |
| Blue "i" | program version and head unit information; tap "i" again to close |
| Red cross | closes the downloader and starts CityGuide |

## Downloading

- If the connection is lost, the downloader reconnects and continues from the same place. After "Stop" or switching the unit off, press "Download" to continue.
- A downloaded map is verified by its checksum and only then replaces the old one.
- The previous version of the map stays in the backup folder, one copy per map.
- If the file is in use, close CityGuide and press "Download" again. What was downloaded is not lost.

**If the download is slow or breaks off,** put the phone as close to the head unit as possible. If the phone plays sound over Bluetooth, turn that off during the download. There are two reasons:

- The head unit has very poor Wi-Fi reception: in the Lada Vesta it does not see an access point even just outside the car. Its Wi-Fi antenna seems to be tiny or missing altogether. So even inside the car it matters where the phone lies.
- Bluetooth and 2.4 GHz Wi-Fi use the same frequency band and interfere with each other. Music over Bluetooth is sent all the time, which leaves less airtime for the download.

You can also download maps on a computer from [the same site](https://peirce.gis-lab.info/maps79.php) and put them into the map folder yourself. Do not rename the files. The downloader recognizes them and does not download them again.

## Map optimization

Maps store the same names and properties many times. Optimization keeps one copy of each and removes exact duplicates of buildings. The look of the map, roads, routes, addresses and points of interest stay the same, and CityGuide needs less memory.

- With "Optimize: yes" every downloaded map is processed. Selected maps that are already installed are processed at the next "Download".
- On the head unit a large map may take several minutes. Free space of the size of the map is needed.
- "Optimize: no" applies to new maps. Already optimized ones stay as they are.

## The CityGuide patch

CityGuide keeps loaded map objects in a cache, but the cache is small. Large OSM maps do not fit, so the program reads them from disk again each time you move the map. This is what causes the lag.

The patch enlarges this cache from 9 to 60 MB. Maps, routes and settings stay the same.

- **Requirements:** CityGuide 7.9.7.240 with an unmodified `CityGuideCE.exe` and at least 300 MB of RAM on the device. Lada Vesta qualifies, Kalina and Granta do not.
- **How to tell that the patch is applied:** the CityGuide loading screen shows version 7.9.7.241 at the bottom right. Without the patch it is 7.9.7.240.
- **If the patch was applied by installer 2.9.4 or older,** the number stays 7.9.7.240. Start the new installer and press "Update patch".
- **How to turn it on:** the patch is applied by the installer, `Updater.exe`, not by the downloader itself: the "Install patch" button.
- **How to remove it:** start the installer again and press "Roll back patch". The downloader stays. This restores the original program; its copy is kept in the `CGMapUpdater.bak` folder.
- **If CityGuide starts closing by itself** or does not start, remove the patch.

The patch and [map optimization](#map-optimization) complement each other: an optimized map needs less space in the cache.

## Settings

Open them with the gear icon, return with "Done". They are locked during a download.

- **OpenSpeedcam login and password**: sign-in for downloading cameras.
- **Map folder**: appears only if there are several folders with maps. Choose the one CityGuide uses.
- **Countries**: whose maps to show and update. Maps of a removed country stay in the navigator but are not updated.
- **Delete previous map versions**: shows how much space the [backup copies of maps](#how-to-restore-the-previous-map) take and deletes them.
- **Program version**: shows the downloader version and checks for updates.

The language is the same as in CityGuide: Russian, English or German. Map names are not translated.

**Available countries:** all that are on the [site the maps are downloaded from](https://peirce.gis-lab.info/maps79.php). At the moment these are Abkhazia, Albania, Armenia, Austria, Azerbaijan, Belarus, Bosnia and Herzegovina, Bulgaria, Croatia, Czechia, Estonia, Finland, Georgia, Greece, Hungary, Kazakhstan, Kyrgyzstan, Latvia, Lithuania, Moldova, Montenegro, North Macedonia, Poland, Romania, Russia, Serbia, Slovakia, Slovenia, Tajikistan, Thailand, Turkmenistan, Ukraine, Uzbekistan. If a new country appears on the site, it is added to the list by itself.

## Updating the downloader

When a new version is out, a blue bar appears above the map list. Press "Update": the downloader shows what is new. On that screen "Update" installs the new version and "Later" returns to the list. Maps and settings are kept.

To check by hand: gear icon → "Program version".

Only files signed by the author are installed. If the download fails, the old version keeps working.

## No internet

- **Red bar "No internet connection".** The head unit is not connected to Wi-Fi. The list loads by itself once connected.
- **Orange bar "The internet does not respond".** Wi-Fi is there, but the map server cannot be reached. Check the phone's mobile data. The downloader retries every half a minute.

## How to restore the previous map

Previous versions are next to the map folder, in a folder ending with `_backup`, for example `CGMaps_backup`. Close CityGuide and move the file back to the map folder.

If you do not need the previous versions, free the space: gear icon → "Delete previous map versions". The downloader shows the list and asks for confirmation. Installed maps, cameras and unfinished downloads stay.

## Hidden CityGuide menu items

Besides "Update maps", the installer opens three more items in the CityGuide menu:

- Settings → Maps → View → "Detalisation level": the lower it is, the faster the map is drawn;
- Functions → "Screenshot": pictures are saved to the `Screenshots` folder next to CityGuide;
- Functions → "Tracks": track recording and the list of recorded tracks.

They stay after the downloader is removed.

## Program files

They are next to `CGMapUpdater.exe`:

| File | Contents |
|---|---|
| `CGMapUpdater.ini` | settings, login and password |
| `CGMapUpdater.log` | log of the current day, in Russian |
| `CGMapUpdater.old.log` | log of the previous day of use |
| `CGDeviceInfo.txt` | head unit information, created by the "i" button |

Do not publish `CGMapUpdater.ini`: it contains your password.

## Settings file

Almost everything can be changed in the program itself. The file is useful if you prefer to enter the data on a computer. Sample: [CGMapUpdater-example.ini](CGMapUpdater-example.ini).

- Edit the file while the downloader is closed.
- **Save it as UTF-16 LE**: in Notepad use "Save as" and the "Encoding" field. The sample on GitHub is in UTF-8, and the downloader cannot read it in that form.
- If the head unit already has `CGMapUpdater.ini`, edit that file instead of replacing it with the sample: it stores your map selection.

| Key | Value |
|---|---|
| `osclogin`, `oscpassword` | sign-in at openspeedcam.net |
| `osccountries` | countries for cameras: `auto` or up to five comma separated codes, for example `RU,BY,KZ` |
| `camurl` | fallback link to cameras; empty: built-in, `-`: do not use |
| `cams_area` | `1`: cameras within the selected maps, `0`: all |
| `countries` | countries in the map list, for example `CZ,SK,AT` |
| `mapsdir` | map folder; empty: find automatically |
| `lite` | `1`: optimize maps, `0`: do not |
| `only_selected` | `1`: show only selected maps, `0`: the whole list |
| `selected` | selected rows: `CAM` (cameras) and map codes |
| `winheight` | window height in pixels if the bottom line is hidden, for example `450` |
| `navigator` | which `CityGuideCE.exe` to start on exit; empty: find automatically, `-`: do not start |
| `version`, `md5` | internal lines, do not change |

## Questions

**CityGuide does not see the new map.** Restart CityGuide. If there are several map folders, check in the downloader settings that the right one is chosen.

**Cameras were not updated.** Check that the "Speed cameras" row is selected and that the login and password are entered in the settings. The reason is shown in the row itself and at the bottom of the window.

**The map is drawn slowly.** Check that the map is optimized: the list should say "up to date, optimized". If it does, make sure the [CityGuide patch](#the-cityguide-patch) is applied. Start the installer `Updater.exe` again, [the same way as for the installation](installation.en.md), and if there is an "Install patch" button, press it.

**Need help?** Open an [issue](https://github.com/rybych2/CGMapUpdater/issues), describe what you did and attach both logs: `CGMapUpdater.log` and the one for the previous day, `CGMapUpdater.old.log`.
