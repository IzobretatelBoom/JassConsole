# Интеграция UjAPI (1.26a)

Проверено на:

* Warcraft III `1.26.0.6401`
* UjAPI `1.1.40.405` (UjAPI.dll x86)

## Что сделано

UjAPI не экспортирует C-API для нативов — только класс `INIReader`. Нативы
регистрируются внутри `UjAPI.dll` через вызов регистратора `UjAPI+0xA1520`:

```asm
mov edx, <name string>      ; имя натива
push <signature string>     ; сигнатура, например "(S)Hjassthread;"
mov ecx, <function address> ; реализация
call UjAPI+0xA1520
```

По этому шаблону из `.text` UjAPI.dll извлечена таблица: **2334 натива**
(имя, сигнатура, RVA реализации). Для 1.26a используются «прямые» адреса
(`eax` перед `cmovne`); ветка `esi=UjAPI+0x9B00` — общий диспетчер для более
новых патчей.

Результат лежит в `src/ujapi_generated.h`. При запуске:

* `db::Init()` вызывает `db::InitUjApi()`;
* если загружен `UjAPI.dll`, адреса пересчитываются в абсолютные
  (`rva = ujapiBase + offset - gameBase`), чтобы существующий `CallInt()`
  (который прибавляет базу `game.dll`) вызывал их без изменений;
* `FindNative` сначала ищет в таблице UjAPI, затем в обычной;
* `find` / `help` тоже видят UjAPI-нативы.

## Полезные нативы

| Натив | Адрес (RVA в UjAPI.dll) | Назначение |
|---|---|---|
| `RunJassScriptSimple` | `0x854B0` | запустить `.j`-файл (common.j + скрипт; вызывает `main`) |
| `RunJassScriptEx` | `0x85490` | запуск с parent/helper; на 1.26 не принимает объявления UjAPI-нативов |
| `GetCodeByName` | `0x51030` | имя функции → `code` |
| `ExecuteCode` | `0x510C0` | выполнить `code` |
| `CallFunction` | `0x51210` | вызов JASS-функции по имени с сигнатурой/параметрами |
| `CallNative` | `0x51180` | вызов натива по имени |
| `EnumHandlesOfType` | `0x892C0` | перебор хэндлов по base type (`'item'`, `'+w3u'`, ...) |
| `HandleToItem` | см. таблицу | `handle` → `item` |

`RunJassScriptSimple` создаёт новый JASS-поток и вызывает функцию `main`
из загруженного файла. Это и есть «настоящий JASS»: циклы, `if`, функции,
`code`-callback’и и т.д.

Для аргументов `script` находит `ScriptMain`/`Main`, разбирает её параметры,
создаёт временный `.j`-файл с обёрткой:

```jass
function main takes nothing returns nothing
    call ScriptMain(<аргументы>)
endfunction
```

и запускает его. Старый `main` без аргументов запускается напрямую.

## Команды консоли

```
ujapi
script FindItemJass 'I000'
script SomeScript 5 1.5 "hello"
SomeMapFunction(5, 10)
GetPlayerStartLocationLoc(Player(0))
callnative GetUjAPIVersion ""
```

Любая функция, которой нет среди нативов, но которая существует в скрипте
карты/Blizzard.j, вызывается обычным JASS-синтаксисом: консоль строит
сигнатуру по типам аргументов и передаёт её в `CallFunction`. `callfunc`
остаётся для ручного указания сигнатуры.

`script` ищет файл:

1. как указано;
2. `<имя>.j` / `<имя>.jass`;
3. `Scripts\<имя>.j` / `Scripts\<имя>.jass`.

## Ограничения

* Нужен установленный UjAPI и запуск через `UjAPILauncher.exe`.
* Таблица адресов привязана к версии UjAPI.dll. При обновлении UjAPI её нужно
  перегенерировать: `python tools\gen_ujapi.py --dll UjAPI.dll` (использует
  `objdump` или готовый `--disasm`, результат — `src/ujapi_generated.h`).
* Без UjAPI `script`, `callfunc` и `callnative` недоступны; остаются обычные
  однострочные скрипты консоли.
* UjAPI-нативы отображаются в `find`; `help` показывает для них абсолютный
  адрес как `game.dll+...` (это внутренний пересчёт, не ошибка).
* В `.j`-скриптах (`script`) UjAPI-нативы доступны, если игра запущена с
  окружением UjAPI, где компилятору подставлен `common.j` с объявлениями
  UjAPI (например, запуск через Irina Connector). Проверено на UjAPI
  1.1.40.405: `GetJassMainThread`, `GetJassGlobalInteger/Real`,
  `SetJassGlobalInteger/Real`, `GetHandleCount`. `CallFunction` доступен,
  но его вызов из потока скрипта нужно проверять на функциях конкретной
  карты.
  Нативы, возвращающие `string`, в потоке `.j`-скрипта на 1.26
  нестабильны — используйте `integer`/`real`/`boolean`/`handle`.
* Если UjAPI запущен «голым» лаунчером без такого `common.j`, `.j`-скрипты
  видят только штатные нативы игры.


