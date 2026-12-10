# Переносимый дистрибутив ExpenseTracker

Из корня проекта соберите Release:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/absolute/path/to/Qt/6.x/gcc_64
cmake --build build-release --config Release --parallel
bash deploy/linux.sh build-release dist-linux /absolute/path/to/Qt/6.x/gcc_64
./dist-linux/ExpenseTracker
printf 'list\ntotal\nexit\n' | ./dist-linux/ExpenseTracker --console
```

Сценарий Linux создаёт новый каталог, добавляет используемые библиотеки из выбранного комплекта и плагины XCB, offscreen, SQLite и TLS. Запускать через верхний `ExpenseTracker`; загрузчик использует локальные `lib/` и `plugins/`. Это архивируемый каталог, не AppImage. На целевой Linux нужны совместимые glibc и libstdc++, OpenSSL для соответствующего TLS-бэкенда и системные графические библиотеки X11/XCB (например, libxcb-cursor) для запуска через XCB. Qt SDK на целевой машине не требуется. Для headless-проверки задайте `QT_QPA_PLATFORM=offscreen`. Для новой версии соберите новый каталог, а не переиспользуйте результаты от другого Qt kit.

Альтернативно для AppImage можно использовать официальный для выбранного процесса упаковки `linuxdeploy --appdir AppDir --plugin qt --output appimage` с установленным Qt-плагином, корректным desktop-файлом и сборочной средой совместимой с целевой системой. Приведённый выше сценарий не зависит от linuxdeploy и проверяется как каталог с зависимостями.

В консоли разработчика для выбранного Windows kit:

```powershell
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.x/mingw_64
cmake --build build-release --config Release --parallel
./deploy/windows.ps1 build-release dist-windows C:/Qt/6.x/mingw_64
./dist-windows/bin/ExpenseTracker.exe
```

Подставьте префикс своего комплекта (MinGW или MSVC) и его компилятор; не смешивайте ABI. Сценарий вызывает `windeployqt`, а также проверяет `qwindows.dll` и `qsqlite.dll`. Локально проверялся Linux, Windows-команда требует фактического прогона на Windows. Для MSVC на целевой машине может потребоваться соответствующий Visual C++ Redistributable. Закрытая установка и режим `--console` не требуют доступа к личным данным: тесты можно запускать с новым `EXPENSE_TRACKER_DATA_DIR`.

При распространении двоичного архива отдельно проверьте лицензионные обязанности выбранного Qt kit и его зависимостей: документация об упаковке не заменяет сопроводительные лицензии.
