# Penetration v35 — статус проверок

## Статические проверки из комплекта v35

- API version `35` согласован между публичным header и C++-реализацией
- Выходное имя CMake target — `penetration.dll`; Lua загружает тот же filename из `%LOCALAPPDATA%\\skeet\\native\\`
- В production source нет файлового логгера, trace-логирования, диагностического экспорта или Lua checkpoint-вызовов
- Код результата `2` означает блокирующую первую поверхность; `0` означает отсутствие surface update до cutoff
- Root `crosshair.lua`
- Тестовый executable проверяет API version, профили известных оружий, валидацию входов и повторный shutdown

## Проверки, выполненные при подготовке репозитория

- Clang 17 C++17 syntax-only для `src/crosshair.cpp` и `tests/crosshair_tests.cpp` со stubs: PASS. Для Linux-hosted Clang отключено предупреждение `-Wignored-attributes`, так как Windows calling convention и `dllexport` не поддерживаются целевой Linux ABI; это не является Windows ABI/build-проверкой

- В новом репозитории сохранены CMake, presets, исходник, публичный header, Lua, тесты и compatibility stubs
- `README_RU.md`, `docs/LUA_API.md`, исследование Transparent Walls и этот verification-файл согласованы с API 35
- ZIP integrity нового архива проверена после упаковки

## Не выполнено / не подтверждено

- Production DLL build через Windows/MSVC
- Выполнение CTest на Windows
- Проверка LuaJIT/Skeet FFI и реального освобождения файла DLL после остановки Lua
- Игровая проверка penetration на реальных поверхностях, углах, разных оружиях и после переключения оружия
- Реализация или игровая проверка Transparent Walls

Clang syntax-only checks, если они запускаются со stubs, подтверждают только синтаксис и предупреждения C++ в пределах этих заглушек Они не подтверждают ABI Windows SDK, MSVC SEH semantics, линковку, сигнатуры функций движка или работу в CS2
