# Building

[Русская версия](building.ru.md)

You need Windows x64 and Python 3. Put the tools into `native/tools`:

- `native/tools/llvm`: [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases), build `20261215-msvcrt-x86_64`;
- `native/tools/bearssl-0.6`: [BearSSL 0.6](https://bearssl.org/).

The program icon needs Pillow: `pip install pillow`. Without it the exe is built without an icon.

```
cd native
python -X utf8 build.py ce CGMapUpdater src/app.c src/net.c src/util.c src/lite.c src/zl.c src/cams.c src/regions.c src/devinfo.c src/nav.c src/selfupd.c
python -X utf8 mksetup.py
```

The downloader appears in `bin` and the installation kit in `установка с карты/UPDATE`. Use `pc` instead of `ce` to get a Windows version for testing on a computer. Keep the project in a folder with a short path, otherwise the command line gets too long.

The program is compiled with regular clang into an ARM ELF, and `build.py` converts it into a PE for Windows CE.

| File | Contents |
|---|---|
| `src/app.c` | window, map list, downloading, settings |
| `src/setup.c` | installer |
| `src/net.c` | HTTPS on top of BearSSL |
| `src/lite.c` | map optimization |
| `src/cams.c` | conversion of cameras to the CityGuide format |
| `src/regions.c` | countries and map names |
| `src/zl.c` | zlib compression |
| `src/nav.c` | closing and starting CityGuide |
| `src/selfupd.c` | updating the downloader itself |
| `src/devinfo.c` | device information |

`release.py` prepares and signs the release files. Only the author has the signing key: for your own version create a key (`release.py key`) and change the repository address in `src/selfupd.c`.

Tests are in `native/test`. The installer test `setupsim.py` needs CityGuide files, which are not in the repository.
