# CGMapUpdater

**[Русский](#загрузчик-карт-для-ситигида)** · **[English](#map-downloader-for-cityguide)**

## Загрузчик карт для СитиГида

Скачивает и обновляет карты OpenStreetMap и базу камер для навигатора СитиГид 7.9 прямо на ММС с Windows CE, без компьютера, и устраняет тормоза СитиГида на картах OSM. Сделан для штатной ММС Lada Vesta (WinCE 6, ARM, 800×480).

**[Скачать](https://github.com/rybych2/CGMapUpdater/releases/latest)** · **[Установка](docs/installation.ru.md)** · **[Подробная инструкция](docs/manual.ru.md)**

### Возможности

- Карты России и ещё 32 стран, проверка обновлений.
- База камер с openspeedcam.net.
- Оптимизация карт без потери данных: СитиГиду нужно меньше памяти. То же на компьютере делает скрипт [cgnet-compact](cgnet-compact/README.md).
- Патч для СитиГида 7.9.7.240: большие карты больше не читаются с диска заново при каждом сдвиге. Исходную программу можно вернуть.
- Интерфейс на русском, английском и немецком.

### Коротко об установке

Скопируйте папку `UPDATE` из архива в корень SD-карты, вставьте карту в ММС и нажмите плитку «Навигация». Если карты нет или так не сработало, запустите `Updater.exe` с флешки через рабочий стол Windows. Оба способа по шагам: [установка](docs/installation.ru.md).

Программа меняет файлы СитиГида, оригиналы сохраняются. Вы используете её на свой риск.

### Откуда данные

Карты [OpenStreetMap](https://www.openstreetmap.org/copyright) для СитиГида берутся с [peirce.gis-lab.info](https://peirce.gis-lab.info/maps79.php), камеры с [openspeedcam.net](https://openspeedcam.net). В репозитории нет ни карт, ни самого СитиГида. Проект не связан с разработчиками СитиГида и производителями ММС.

### Для разработчиков

Сборка и устройство программы: [docs/building.ru.md](docs/building.ru.md). Лицензия [MIT](LICENSE), лицензия библиотеки BearSSL: [THIRD-PARTY.md](THIRD-PARTY.md).

---

## Map downloader for CityGuide

Downloads and updates OpenStreetMap maps and the speed camera database for the CityGuide 7.9 navigator right on a Windows CE head unit, without a computer, and fixes CityGuide lag on OSM maps. Made for the factory head unit of Lada Vesta (WinCE 6, ARM, 800×480).

**[Download](https://github.com/rybych2/CGMapUpdater/releases/latest)** · **[Installation](docs/installation.en.md)** · **[User manual](docs/manual.en.md)**

### Features

- Maps of Russia and 32 more countries, update checks.
- Speed camera database from openspeedcam.net.
- Lossless map optimization: CityGuide needs less memory. The [cgnet-compact](cgnet-compact/README.md) script does the same on a computer.
- A patch for CityGuide 7.9.7.240: large maps are no longer read from disk again each time you move the map. The original program can be restored.
- Interface in Russian, English and German.

### Installation in short

Copy the `UPDATE` folder from the archive to the root of an SD card, insert the card into the head unit and tap the navigation tile. If you have no card or this does not work, start `Updater.exe` from a USB stick on the Windows desktop. Both ways step by step: [installation](docs/installation.en.md).

The program changes CityGuide files; the originals are kept. Use it at your own risk.

### Where the data comes from

[OpenStreetMap](https://www.openstreetmap.org/copyright) maps for CityGuide come from [peirce.gis-lab.info](https://peirce.gis-lab.info/maps79.php), cameras from [openspeedcam.net](https://openspeedcam.net). The repository contains neither maps nor CityGuide itself. The project is not affiliated with the developers of CityGuide or the makers of head units.

### For developers

Building and program structure: [docs/building.en.md](docs/building.en.md). [MIT](LICENSE) license; license of the BearSSL library: [THIRD-PARTY.md](THIRD-PARTY.md).
