# ticker-plant

Учебный C++20 проект для обработки потока рыночных сообщений в формате LOBSTER, поддержания книги заявок (L2 Order Book с учётом заявок по ID) и расчёта базовых индикаторов микроструктуры рынка.

## Возможности

- **Парсер LOBSTER (`parse_lobster_stream`):** чтение потока сообщений из файла или `stdin` со строгой проверкой формата, защитой от переполнений и подсчётом валидных и пропущенных строк.
- **Книга заявок (`OrderBook`):** обработка событий добавления (`Submission`), частичной отмены (`Cancellation`), полного удаления (`Deletion`) и исполнения (`Execution`) с ведением статистики `BookStats` (`rejected_input`, `dup_id`, `unknown_id`, `over_cancel`, `hidden_ignored`, `invariant_violations`).
- **Индикаторы микроструктуры (Top of Book):**
  - `best_bid` / `best_ask` — лучшие цены и агрегированные объёмы;
  - `spread` — разность `best_ask - best_bid` (в масштабированных единицах цены);
  - `mid_price` — средняя цена `(best_bid + best_ask) / 2`;
  - `imbalance` — дисбаланс объёмов `(V_bid - V_ask) / (V_bid + V_ask)`;
  - `microprice` — взвешенная по объёмам цена `(P_ask * V_bid + P_bid * V_ask) / (V_bid + V_ask)`.

## Архитектура и хранение данных

- **Изоляция реализации (`Pimpl`):** публичный интерфейс `OrderBook` скрывает внутренние структуры (`Level`, контейнеры сторон стакана и счётчики статистики) в `OrderBook::Impl`, уменьшая связность и время пересборки зависящих модулей.
- **Учёт заявок и уровней:** активные заявки хранятся в `std::unordered_map<uint64_t, ActiveOrder>` для быстрого поиска по `order_id`, а агрегированные ценовые уровни — в отсортированных `std::vector<Level>` (`bids` по возрастанию цены, `asks` по убыванию цены), благодаря чему лучший bid и лучший ask доступны в `back()` за $O(1)$.
- **Разделение аномалий данных и нарушений инвариантов:** ошибки входных данных и пограничные ситуации потока (невалидные поля, дубликаты ID, неизвестные ID, отмена сверх остатка, скрытые исполнения) учитываются в `BookStats` без падения процесса, тогда как нарушение внутреннего инварианта уровня фиксируется в `invariant_violations` (и проверяется `assert` в debug-сборке).

## Структура проекта

- `include/ticker_plant/` — публичные заголовки парсера, типов сообщений и границ значений.
- `src/` — реализация `OrderBook`, парсера LOBSTER, бенчмарка и точка входа `main.cpp`.
- `tests/` — модульные, регрессионные, модельные (сверка с наивной моделью-оракулом) и статистические тесты на базе GoogleTest.
- `docs/` — спецификация требований (`requirements.md`) и описание архитектуры (`architecture.md`).
- `data/` — тестовый сэмпл событий LOBSTER (`lobster_sample.csv`).
- `run.sh` — скрипт сборки, запуска тестов и прогона на файле данных.

## Сборка, тесты и запуск

### Запуск одной командой

```bash
./run.sh data/lobster_sample.csv
```

### Ручная сборка и тесты

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

### Проверка форматирования

```bash
clang-format --dry-run --Werror $(find src tests include -type f \( -name '*.h' -o -name '*.hpp' -o -name '*.cpp' \))
```

## Трассируемость требований

| Требование | Реализация | Тесты |
| :--- | :--- | :--- |
| `FR-1` (Сборка и версия) | `CMakeLists.txt`, `src/version.cpp` | `tests/test_version.cpp` |
| `FR-2` (Разбор событий LOBSTER) | `src/lobster_parser.cpp`, `include/ticker_plant/message.h` | `tests/test_lobster_parser.cpp` |
| `FR-3` (Потоковое чтение и валидация) | `src/lobster_parser.cpp` | `tests/test_lobster_parser.cpp`, `tests/test_regressions.cpp` |
| `FR-4` (Книга заявок — Bid / Ask) | `src/order_book.hpp`, `src/order_book.cpp` | `tests/test_order_book.cpp`, `tests/test_book_semantics.cpp` |
| `FR-5` (Жизненный цикл и `BookStats`) | `src/order_book.hpp`, `src/order_book.cpp` | `tests/test_book_semantics.cpp`, `tests/test_book_stats.cpp`, `tests/test_book_model.cpp` |
| `FR-6` (Метрики микроструктуры) | `src/order_book.cpp` | `tests/test_order_book.cpp`, `tests/test_book_semantics.cpp` |
| `FR-7` (Тестирование и бенчмарки — **частично**) | `CMakeLists.txt`, `src/bench_order_book.cpp`, `tests/` | `ctest` (`ticker_plant_tests`) |
| `NFR-1..NFR-4` (Надёжность, масштаб цен, стиль, трассируемость) | `src/lobster_parser.cpp`, `src/order_book.cpp`, `.clang-format`, `docs/` | `tests/test_regressions.cpp`, `tests/test_book_stats.cpp`, `tests/test_book_model.cpp` |

## Известные ограничения и компромиссы

- **Масштаб цены (`int64_t` $\times 10\,000$):** цена без точки трактуется как уже масштабированная (формат LOBSTER), цена с точкой — как десятичная и умножается на $10\,000$; смешивать форматы в одном потоке нельзя, а дробные цифры после 4-го знака усекаются без округления. Состояние книги и спред хранятся в `int64_t`, а производные метрики (`mid_price`, `microprice`, `imbalance`) вычисляются в `double`.
- **Чтение потока:** ошибка чтения входного потока неотличима от конца файла (например, передача пути к директории вместо файла завершается с `0 valid lines` и кодом возврата `0`).
- **Неизвестные `order_id`:** события отмены/удаления/исполнения по несуществующему в текущем срезе `order_id` фиксируются в `BookStats::unknown_id` и не приводят к аварийному завершению (типично для частичных срезов исторических данных).
- **Бенчмарк:** текущий бенчмарк сравнивает два варианта векторной реализации; полноценное сравнение `std::vector` против `std::map` на разных глубинах стакана вынесено в дальнейшие итерации.
- **Pimpl:** добавляет косвенное обращение через `std::unique_ptr<Impl>` при создании/обращении к книге заявок; для задач с жёсткими требованиями к задержкам может быть упрощён после профилирования.