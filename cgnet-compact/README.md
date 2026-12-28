# cgnet-compact

**[Русский](#облегчение-карт-на-компьютере)** · **[English](#making-maps-lighter-on-a-computer)**

## Облегчение карт на компьютере

Скрипт на Python убирает повторы внутри карт СитиГида (`.cgnet`). Одинаковые описания объектов хранятся один раз, полные копии зданий убираются. Форма объектов, маршруты, названия и поиск не меняются.

После этого карта занимает меньше памяти, когда СитиГид её открывает: областные карты на 20-25 %, обзорные (OVRV) примерно на 10 %. Сам файл уменьшается на 2-3 %.

Загрузчик делает то же самое на ММС, когда включена «Оптимизация». Скрипт нужен, если вы готовите карты на компьютере.

### Что нужно

Python 3.8 или новее: [python.org](https://www.python.org/downloads/). Другие библиотеки не нужны.

### Как пользоваться

1. Скачайте `cgnet_compact.py` и `compact.bat` в одну папку.
2. Перетащите карту, несколько карт или папку с картами на `compact.bat`.
3. Дождитесь строки «сохранено». Готовая карта лежит в папке «без повторов» рядом с исходной, имя файла то же. Исходный файл не меняется.

Из командной строки:

```
python cgnet_compact.py карта.cgnet
python cgnet_compact.py папка_с_картами -o куда_сохранить
python cgnet_compact.py карта.cgnet --force
```

`-o` задаёт папку для готовых карт, `--force` заменяет готовый файл, если он уже есть.

---

## Making maps lighter on a computer

A Python script that removes duplicates inside CityGuide maps (`.cgnet`). Identical object descriptions are stored once, exact copies of buildings are removed. Object shapes, routing, names and search do not change.

The map then takes less memory when CityGuide opens it: regional maps 20-25 % less, overview maps (OVRV) about 10 % less. The file itself shrinks by 2-3 %.

The downloader does the same on the head unit when "Optimize" is on. Use the script if you prepare maps on a computer. Its messages are in Russian.

### Requirements

Python 3.8 or newer: [python.org](https://www.python.org/downloads/). No other libraries are needed.

### How to use

1. Save `cgnet_compact.py` and `compact.bat` to one folder.
2. Drag a map, several maps or a folder with maps onto `compact.bat`.
3. Wait for the line «сохранено» (saved). The result is in the folder «без повторов» next to the original map, under the same file name. The original file is not changed.

From the command line:

```
python cgnet_compact.py map.cgnet
python cgnet_compact.py folder_with_maps -o output_folder
python cgnet_compact.py map.cgnet --force
```

`-o` sets the output folder, `--force` replaces an existing result.
