# Сборка

[English version](building.en.md)

Нужны Windows x64 и Python 3. Положите инструменты в `native/tools`:

- `native/tools/llvm`: [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases), сборка `20261215-msvcrt-x86_64`;
- `native/tools/bearssl-0.6`: [BearSSL 0.6](https://bearssl.org/).

Для значка программы нужен Pillow: `pip install pillow`. Без него exe соберётся без значка.

```
cd native
python -X utf8 build.py ce CGMapUpdater src/app.c src/net.c src/util.c src/lite.c src/zl.c src/cams.c src/regions.c src/devinfo.c src/nav.c src/selfupd.c
python -X utf8 mksetup.py
```

Загрузчик появится в `bin`, а комплект для установки в `установка с карты/UPDATE`. С `pc` вместо `ce` получится версия для Windows, для проверки на компьютере. Папка проекта должна лежать по короткому пути, иначе командная строка не поместится.

Программа собирается обычным clang в ARM ELF, а `build.py` сам переводит его в PE для Windows CE.

| Файл | Что в нём |
|---|---|
| `src/app.c` | окно, список карт, скачивание, настройки |
| `src/setup.c` | установщик |
| `src/net.c` | HTTPS поверх BearSSL |
| `src/lite.c` | оптимизация карт |
| `src/cams.c` | перевод камер в формат СитиГида |
| `src/regions.c` | страны и названия карт |
| `src/zl.c` | сжатие zlib |
| `src/nav.c` | закрытие и запуск СитиГида |
| `src/selfupd.c` | обновление самого загрузчика |
| `src/devinfo.c` | сведения об устройстве |

`release.py` готовит файлы выпуска и подписывает их. Ключ подписи есть только у автора: для своей версии заведите свой (`release.py key`) и поменяйте адрес репозитория в `src/selfupd.c`.

Проверки лежат в `native/test`. Проверке установщика `setupsim.py` нужны файлы СитиГида, их в репозитории нет.
