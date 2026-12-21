# Три библиотеки на C++20

[Результаты проверок](VERIFY.md) · [Журнал ИИ](LLM-USAGE.md)

## Мой вариант

V = 3. Все параметры вычислены по таблицам, даже там, где примеры для других V расходятся с формулами.

| Проект | Параметры | Основная проверка |
|---|---|---|
| [jilog](jilog/README.md) | A=0, B=1, C=1, D=0, E=192 | Текст ЖИ-1, координаты, точная запись |
| [lablog](lablog/README.md) | K=2, S=0, M=0, F=0, T=0, C=1, R=2 | Дампы, восстановление после обрыва |
| [wavebench](wavebench/README.md) | T=0, H=0, G=1, W=0, S=0, K=32 | Два шага вручную, сравнение полей по битам |

Вложенные README содержат расчёты и объяснения. Журнал помощи ИИ находится в [LLM-USAGE.md](LLM-USAGE.md).

## Сборка и тестирование

На Linux нужны CMake ≥ 3.16, Make или Ninja, GCC ≥ 12 или Clang ≥ 15 и стандартная библиотека с поддержкой C++20. Сетевых зависимостей нет. Если установлен только Ninja, выполните `export CMAKE_GENERATOR=Ninja` перед первой конфигурацией.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
(cd build && ctest --output-on-failure)
```

Можно заменить Release на Debug. Цель `unit_tests` собирает все тестовые программы. Команда `ctest -N` из каталога сборки выводит имена. Для отбора используйте, например, `ctest -R '^jilog_' --output-on-failure`.

```sh
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_SANITIZERS=ON
cmake --build build-asan -j 4
(cd build-asan && ctest --output-on-failure)

cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DENABLE_TSAN=ON
cmake --build build-tsan -j 4
(cd build-tsan && ctest -R '^wavebench_' --output-on-failure)
```

Каждая проверка запускается в своём процессе. Временные файлы создаются в отдельном каталоге. В коде имена функций и классов из эскиза сохранены в snake_case. Форматирование задаёт .clang-format.

## Как получить исходники

Для клонирования нужен доступ к приватному репозиторию.

```sh
git clone -b all-tasks https://github.com/Royal-Go-oose/zach.git
cd zach
git log --oneline --graph
```

Ветка `all-tasks` объединяет три задания с общей базой и историей разработки. Описания отдельных модулей находятся в [jilog/PR.md](jilog/PR.md), [lablog/PR.md](lablog/PR.md) и [wavebench/PR.md](wavebench/PR.md).

## Работа с материалом

Это учебный разбор с кодом, подготовленным при помощи Codex. Для защиты самостоятельно рассчитайте контрольные примеры, обоснуйте ожидаемые результаты и напишите свои тесты по требованиям курса. В каждом модуле приведены шаги для самопроверки. Автоматический прогон проверяет поведение кода, но не заменяет личный разбор.
