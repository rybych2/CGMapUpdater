# Installing the map downloader

[Русская версия](installation.ru.md)

Download `CGMapUpdater-….zip` from [Releases](https://github.com/rybych2/CGMapUpdater/releases) and unpack it on a computer. You need the `UPDATE` folder with two files:

- `UPDATE\Updater.exe`: the installer;
- `UPDATE\CGMapUpdater.exe`: the map downloader itself.

Do not rename the folder or the files.

There are two ways to install: from an SD card with the navigation tile, or by hand from the Windows desktop.

## Method 1. From an SD card

Use this if the shell of your head unit supports the standard CityGuide map update from an SD card. It can be the factory shell or any custom one that has this feature.

1. Format the SD card as FAT32 and copy the whole `UPDATE` folder to its root.
2. Insert the card into the head unit. CityGuide must not be running: if you have already opened it, close it with "Menu" → "Exit" or restart the unit.
3. Tap the navigation tile on the screen.
4. Instead of CityGuide you will see "Install the map downloader?". Press "Install downloader".
5. When it says "Done", press "Open CityGuide" and only then take the card out.

While the card is inserted, the installer opens every time you start navigation with the tile. If everything is already installed, CityGuide opens by itself after 20 seconds.

## Method 2. By hand, from the Windows desktop

Use this if you have no SD card, the shell does not support it, or the first method did not work.

1. Copy the same `UPDATE` folder to a USB stick (an SD card will do too) and plug it into the head unit.
2. **Close CityGuide with "Exit" in its menu.** Minimizing is not enough: while CityGuide is running, its files are in use and the installation will not start.
3. Go to the Windows desktop through the engineering menu.
4. Open the file explorer, find the `UPDATE` folder on the stick and start `Updater.exe`.
5. Press "Install downloader", and when it says "Done", press "Close".
6. Start CityGuide as usual.

The installer finds the CityGuide folder itself: it is `CityGuide` or `Navi\CityGuide` on any storage of the head unit.

## After installing

The downloader opens from CityGuide: Settings → Maps → "Update maps". If your CityGuide build has a modified menu, the path may differ: the installer shows it on its last screen.

Starting the downloader from CityGuide has been tested with the stock shell of the head unit and with VestaHome. With other custom shells it is not guaranteed: close CityGuide and start `CGMapUpdater.exe` from the CityGuide folder separately, through a launcher or the engineering menu.

Downloading needs internet over Wi-Fi, for example a hotspot on your phone. **Speed cameras need an account at [openspeedcam.net](https://openspeedcam.net):** register there and enter the login and password in the downloader settings (gear icon).

For everything else see the [user manual](manual.en.md).

## The CityGuide patch

The CityGuide patch has its own "Install patch" button in the installer window. It is applied and rolled back separately from the downloader. The patch enlarges the map object cache in the CityGuide program itself, so that large maps are not loaded again each time you move the map. The downloader works without the patch too.

- It needs CityGuide 7.9.7.240 with an unmodified `CityGuideCE.exe` and at least 300 MB of RAM on the device. Lada Vesta qualifies, Kalina and Granta do not: they have 128 MB. If the patch does not fit, there is no button and the reason is shown instead.
- With the patch the CityGuide loading screen shows version 7.9.7.241, without it 7.9.7.240.
- The original program is kept.
- To remove the patch, start the installer again and press "Roll back patch".
- If CityGuide closes by itself or does not start with the patch, remove the patch.

## Stock CityGuide maps

Stock maps get in the way of OSM maps: CityGuide keeps switching back to them. They cannot be deleted in CityGuide itself, so the installer does it:

1. Use the downloader to get the maps of your regions and the overview map of the country (code with `OVRV`).
2. Close CityGuide and start the installer again, the same way as for the installation.
3. Press "Stock maps" and choose:
   - "Set aside": the maps are moved to the `CGMaps_stock` folder next to CityGuide. CityGuide does not see them, no space is freed, and you can bring them back with "Restore";
   - "Delete for good": the space is freed, but only an official CityGuide update can bring the maps back.

If there is not enough space for the new maps, you can remove the stock ones before downloading. CityGuide will have no maps until the new ones are downloaded.

A map counts as stock if it is a `*.cgnet` file without `-OSM` at the end of its name and without the word OpenStreetMap inside. Speed cameras (`SpeedCam.bkm`) and bookmarks (`Poi.bkm`) are not touched.

## Updating and removing

- The downloader offers its new versions itself, over the internet. You can also install them with the installer on top of the old one. It never replaces a newer downloader with an older one.
- To remove the downloader, start the installer and press "Remove downloader". The patch stays, it has its own "Roll back patch" button. Downloaded maps and settings stay.

## What changes in the CityGuide folder

| File | What happens to it |
|---|---|
| `CGMapUpdater.exe` | added |
| `default.ini` | the `UpdaterPath=` line changes |
| `LangPack800x480.rsr` | menu items are opened |
| `CityGuideCE.exe` | changes only if the patch is applied |

The originals of the changed files are kept next to them, in the `CGMapUpdater.bak` folder.

## If something went wrong

- **CityGuide opened right away.** Check the folder and file names, restart the unit and tap the navigation tile again. If that does not help, install by hand with the second method.
- **"Close CityGuide first", or nothing appears on start.** CityGuide is still running. Close it with "Exit" and start `Updater.exe` again.
- **"CityGuide not found".** There is no `CityGuide` folder with `CityGuideCE.exe` on the storage of the head unit.
- **"The downloader must be started by hand".** The "Update maps" item cannot be added to your version of CityGuide. Press "Install downloader": the downloader is copied to the CityGuide folder. The patch, if it fits, is applied with its own button. You will have to start the downloader by hand: close CityGuide, go to the Windows desktop through the engineering menu and open `CGMapUpdater.exe` in the file explorer. The installer shows the full path on the screen.
- **"Not everything was installed".** The downloader and the menu item are installed independently of each other. The screen says what worked, what did not and why. Fix the cause and press the install button again.
- **Another error.** Open an [issue](https://github.com/rybych2/CGMapUpdater/issues) and attach `CGSetup.log` from the `UPDATE` folder.
