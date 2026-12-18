# История версий

Теги ниже соответствуют сохранённым точкам Git. Нумерация следует лабораторным работам, а не датам создания коммитов: например, снимок `lab-6` уже включает выполненные на тот момент изменения `lab-7`.

| Тег | Что появилось или изменилось |
| --- | --- |
| [`lab-1`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-1) | Консольный трекер: ввод расходов, список и сумма через сигналы и слоты. |
| [`lab-2`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-2) | Главное окно и иерархия виджетов; консольный режим вынесен отдельно. |
| [`lab-3`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-3) | Таймер просмотра расходов и динамические соединения сигналов. |
| [`lab-4`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-4) | Адаптивная форма и диагностика размеров. |
| [`lab-5`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-5) | Model-View: модель расходов и делегат редактирования списка. |
| [`lab-6`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-6) | Диаграмма на `QPainter`, ресурсы интерфейса и темы. |
| [`lab-7`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-7) | Диалоги добавления и редактирования, горячие клавиши и демоданные. |
| [`lab-8`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-8) | Плавные уведомления об изменениях истории. |
| [`lab-9`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-9) | Расчёт диаграммы в рабочем потоке. |
| [`lab-10`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-10) | Экспорт и импорт истории в JSON; работа с каталогом данных. |
| [`lab-11`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-11) | SQLite как основное хранилище, миграция старой истории, сохранение настроек. |
| [`lab-12`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-12) | Поиск и фильтр истории; обнаружение другого трекера по UDP без передачи расходов. |
| [`lab-13`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-13) | Справочник валют: HTTPS, разбор JSON и локальный кэш. |
| [`lab-14`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-14) | Импорт и экспорт XML; проверка и разбор входного XML в фоне. |
| [`lab-15`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-15) | Валидация полей и локальный журнал без содержимого записей. |
| [`lab-16`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-16) | Сборка CMake и сценарии упаковки под Linux и Windows. |
| [`lab-17`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/lab-17) | Платформенное меню, открытие папки данных, обработка уведомлений и трей Windows. |

Отдельный исторический тег [`1`](https://github.com/BloodyDoc21/Krossplatforma_Project/tree/1) отмечает первый этап сквозного проекта: главное окно, команды и адаптивное расположение панелей. Это не `lab-1`.

## ЛР 18 / v1.0

Финальный этап: добавлены руководства, схемы, автотесты и проверка дистрибутивов Windows и Linux. Защищены импорт устаревшей истории и экспорт поверх рабочего файла SQLite, уточнена изоляция тестовых профилей, сохранена совместимость с Qt 6.3.

`lab-18` — ветка финального этапа, `v1.0` — тег исходников. Последующие правки находятся в `main`: сортировка истории по четырём столбцам, одинаковая проверка текстовых полей JSON и XML, структура `src/` и `resources/`. Готовые дистрибутивы не входят в репозиторий; их можно [собрать самостоятельно](../deploy/README.md).

Чтобы открыть отдельную версию, не меняя основной checkout:

```sh
git worktree add --detach ../ExpenseTracker-lab-17 lab-17
```

Описание ЛР 18 и проверка текущей версии находятся в [README](../README.md) и [руководстве разработчика](DEVELOPER_GUIDE.md).
