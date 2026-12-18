# Руководство разработчика

## Сборка

Нужны CMake 3.21+, компилятор C++17 и Qt 6.3+ с модулями **Core, Gui, Widgets, Sql, Network** и плагином **QSQLITE**. Для запуска тестов нужен компонент **Qt Test** того же комплекта. `CMakeLists.txt` — основной путь сборки и упаковки. `ExpenseTracker.pro` оставлен для qmake.

### Linux

```sh
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build-linux --config Release --parallel
./build-linux/ExpenseTracker
```

Если системный Qt не найден, добавьте `-DCMAKE_PREFIX_PATH="/абсолютный/путь/к/Qt/6.x/gcc_64"` в конфигурацию. Если Qt ниже минимальной версии, подключите более новый комплект вместо изменения минимальных требований проекта. Для сборочной среды без дисплея применяйте `QT_QPA_PLATFORM=offscreen` к тестам интерфейса (плагин должен быть установлен), для проверки настоящего окна используйте графический сеанс.

### Windows (PowerShell)

В примере используется **Ninja** и комплект Qt, собранный для MinGW. До запуска команды в PATH должен быть `g++.exe` соответствующего комплекта. Для MSVC используйте Developer PowerShell и укажите комплект Qt для MSVC.

```powershell
$qt = 'C:/Qt/6.x/mingw_64'  # замените на путь к установленному комплекту
$env:PATH = "$qt/bin;$env:PATH"
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF "-DCMAKE_PREFIX_PATH=$qt"
cmake --build build-windows --config Release --parallel
.\build-windows\ExpenseTracker.exe
```

Не используйте один каталог сборки для разных компиляторов, генераторов или комплектов Qt. Для многоконфигурационных генераторов папка `Release` добавляется в путь к EXE; готовый дистрибутив всё равно создаётся через `cmake --install`.

### Упаковка

См. [deploy/README.md](../deploy/README.md). Linux: `deploy/linux.sh` создаёт переносимый каталог с верхним сценарием, бинарником, библиотеками и плагинами. Windows: `deploy/windows.ps1` вызывает `windeployqt` и проверяет наличие `qwindows.dll` и `qsqlite.dll`. Эти сценарии не являются отдельной установочной программой. Для публикации бинарных комплектов проверьте лицензионные обязанности Qt и его зависимостей.

## Путеводитель по коду

| Файлы | Ответственность |
| --- | --- |
| [main.cpp](../src/core/main.cpp), [console.cpp](../src/core/console.cpp) | Графическая точка входа; `--console` с командами `add`, `list`, `total`, `exit`. |
| [expensewindow.cpp](../src/windows/expensewindow.cpp), [expensewindow.h](../src/windows/expensewindow.h) | Форма, таблица истории (`QTableView`), диалоги и подтверждения. |
| [expensetracker.h](../src/models/expensetracker.h), [expensetracker.cpp](../src/storage/expensetracker.cpp), [expensemodel.cpp](../src/models/expensemodel.cpp) | Структура `Expense`, модель `QAbstractListModel`, проверка полей, SQLite, транзакции, миграция, JSON. |
| [expensehistoryproxy.cpp](../src/models/expensehistoryproxy.cpp) | Табличное представление, фильтр и сортировка без копирования расходов. Для сравнения используются исходные даты и суммы в копейках, для редактирования и удаления — индекс в исходной модели. |
| [expensechart.cpp](../src/widgets/expensechart.cpp), [expensexml.cpp](../src/storage/expensexml.cpp) | Агрегация копии истории в рабочем потоке, диаграмма `QPainter`; отдельный строгий парсер XML. |
| [ratesdialog.cpp](../src/api/ratesdialog.cpp), [peersdialog.cpp](../src/network/peersdialog.cpp) | Асинхронный запрос котировок и кэш; обнаружение копий по UDP без передачи истории. |
| [expenseaudit.h](../src/storage/expenseaudit.h), [expensediagnostics.cpp](../src/storage/expensediagnostics.cpp), [expenseplatform.cpp](../src/windows/expenseplatform.cpp) | Журнал операций без содержимого расходов, системное открытие папки, поддержка трея Windows. |
| [resources.qrc](../resources/resources.qrc), [icons/](../resources/icons/), [images/](../resources/images/), [styles/](../resources/styles/) | SVG-иконки, стрелка XPM и QSS для светлой и тёмной тем. В коде ресурсы доступны по адресам `:/assets/…`. |

См. [диаграммы компонентов, хранения и импорта XML](ARCHITECTURE.md).

## Автоматические тесты

Включите `BUILD_TESTING`, когда доступен Qt Test. Для CMake, который не находит Qt автоматически, передайте тот же `CMAKE_PREFIX_PATH`, что и для приложения.

```sh
cmake -S . -B build-tests -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests --config Release --parallel
ctest --test-dir build-tests --build-config Release --output-on-failure
```

В Windows для тестов из дерева сборки оставьте `bin` выбранного Qt в PATH. Если Qt не находит плагины своего комплекта, задайте в этой тестовой консоли `$env:QT_PLUGIN_PATH = "$qt/plugins"` (путь должен относиться к тому же комплекту, что и DLL). При проверке готового дистрибутива, наоборот, не подмешивайте пути SDK: тестируйте упакованные DLL и плагины.

Наборы CTest:

- `expense_tracker_core`: создание, редактирование и удаление, SQLite, миграция, транзакции и откат. Проверяет, что некорректный JSON или XML не заменяет историю, а допустимые значения на границах длины сохраняются при переносе из JSON через XML в SQLite.
- `expense_history_sort`: сортировка четырёх столбцов, поиск и отбор по категории, редактирование и удаление выбранной записи после перестановки строк.
- `expense_rate_cache`: чтение и проверки кэша котировок через окно в режиме offscreen, без запроса к внешнему API. Для сценария с символической ссылкой в основном наборе используется POSIX; на Windows он пропускается.

В [workflow GitHub Actions](../.github/workflows/qt-build.yml) настроены сборка и CTest на Windows и Ubuntu. Успешный прогон CI не проверяет визуально нативный трей; для этого нужна ручная проверка.

## Ручная приёмка

Не используйте свою рабочую базу. [Руководство пользователя](USER_GUIDE.md#6-демонстрация-без-личных-расходов) описывает отдельный каталог данных и ожидаемые суммы. Для проверки консольного входа на Linux из распакованного `dist-linux`:

```sh
app="$PWD/ExpenseTracker"
test_dir="$(mktemp -d)"
(cd "$test_dir" &&
  printf 'add 120.50 Test\nlist\ntotal\nexit\n' |
  EXPENSE_TRACKER_DATA_DIR="$test_dir" "$app" --console)
```

Ожидается одна запись `Test` и итог `120,50 ₽`. Повторный запуск в том же каталоге с командами `list` и `total` показывает сохранённую запись.

| Проверка | Ожидается |
| --- | --- |
| Добавление, редактирование, удаление и повторный запуск | Журнал/сводка отражают действие; SQLite сохраняет изменения. |
| Суммы `0`, `-1`, `12,345` | Новая строка не появляется, прежний итог сохраняется. |
| Поиск и фильтр на пяти демозаписях | Фильтр «Еда» даёт 2 из 5 и 530,50 ₽; диаграмма всей истории прежняя. |
| JSON и XML из экспорта | Импорт в новый профиль восстанавливает данные. Отмена подтверждения ничего не меняет. Повреждённый XML не меняет базу. |
| Оформление и окно | Тема и геометрия восстанавливаются после закрытия и запуска. |
| Путь с пробелами и кириллицей | SQLite сохраняет данные; `Ctrl+O` открывает нужный каталог в графическом сеансе с файловым менеджером. |
| Котировки | При наличии кэша сохраняются последние котировки и виден их возраст; без сети история не затрагивается. |
| Локальное обнаружение | С двумя устройствами и временной видимостью выполняется поиск; закрытие окна отключает видимость. Отдельно проверяйте на реальной доверенной сети. |
| Дистрибутив после переноса | Запускается целая перенесённая папка, включая плагины платформы и SQLite. На Windows отдельно проверить трей, возврат окна и выход. |

Это план воспроизводимой приёмки, а не утверждение, что каждый сценарий уже пройден. [Фактические скриншоты и происхождение](screenshots/README.md) хранятся отдельно.
