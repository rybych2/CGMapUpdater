# -*- coding: utf-8 -*-
"""Собирает комплект для установки с SD-карты: ../установка с карты/UPDATE/{Updater.exe, CGMapUpdater.exe}.
   python -X utf8 native/mksetup.py        Загрузчик берётся готовый из ../bin (сначала собрать его build.py)."""
import os, shutil, build
H = build.HERE; R = os.path.join(H, '..'); D = os.path.join(R, 'установка с карты', 'UPDATE')
S = [os.path.join(H, 'src', f) for f in ('setup.c', 'util.c', 'zl.c')]
os.makedirs(D, exist_ok=True)
build.OUT_CE = os.path.join(H, 'obj'); build.build_ce('CGSetup', S, False)
build.build_pc('CGSetup', S, False)
shutil.copyfile(os.path.join(H, 'obj', 'CGSetup.exe'), os.path.join(D, 'Updater.exe'))      # имя зашито в оболочке
shutil.copyfile(os.path.join(R, 'bin', 'CGMapUpdater.exe'), os.path.join(D, 'CGMapUpdater.exe'))
print('готово:', os.path.normpath(D), os.listdir(D))
