# JASS Console для Warcraft III 1.26a

Консоль (обычное окно Windows-терминала), в которую можно вводить вызовы JASS-функций,
и они выполняются прямо в запущенной игре.

Проверено на `Warcraft III 1.26.0.6401` (game.dll, x86).

## Требования

* Windows (x86/x64).
* Warcraft III `1.26.0.6401`.
* Для команд `script`, `callfunc`, `callnative` и UjAPI-нативов —
  UjAPI (проверено на `1.1.40.405`), запуск через UjAPI-лаунчер/коннектор.
  Остальные возможности консоли работают без UjAPI.
* Для сборки из исходников — Visual Studio с C++ x86; для обычного запуска
  достаточно готового `JassConsole.mix`.

---

## Установка

1. Собери `JassConsole.mix` (см. «Сборка») или возьми готовый из этой папки.
2. Положи `JassConsole.mix` в корень Warcraft III (рядом с `war3.exe`).
   Игра сама подхватывает `.mix` при запуске.
3. Запусти игру. В корне появится `JassConsole.ini` (настройки) и `JassConsole.log` (лог).
   Пример всех настроек — `JassConsole.ini.example` в этом проекте.
4. Нажми **F8** — откроется консоль. Повторное **F8** (или `hide`) — скрыть.
5. Для демо-скриптов скопируй файлы из `examples\` в `<папка игры>\Scripts\`.

## Настройки (`JassConsole.ini`)

```ini
[settings]
; Клавиша показа/скрытия: F1..F24, HOME, END, INSERT, ` или один символ
Hotkey=F8
; Клавиша показа/скрытия оверлея в игре
UiHotkey=F7
; Позиция и размер оверлея в игре (0..1)
UiX=0.24
UiY=0.44
UiWidth=0.31
UiHeight=0.28
; Ширина строки в символах и цвет текста оверлея (RRGGBB, пусто = стандартный)
UiWrapWidth=72
UiColor=
; Размер шрифта консоли
FontSize=18
; 1 = консоль скрыта при старте, 0 = показать сразу
StartHidden=1

[hotkeys]
; F9=run MyScript
; F10=help GetHandleCount
```

В `[hotkeys]` можно привязать клавиши (`F1..F24`, `HOME`, `END`, `INSERT`, `PAUSE`,
`TAB`, `SCROLL`, `` ` `` или символ) к любым консольным командам. Команда
выполняется через оверлейный диспетчер, когда окно игры в фокусе.

Алиасы команд хранятся в секции `[aliases]` (создаётся командами `alias`/`unalias`).

Дополнительно автоматически создаётся `JassConsole\stock.toc` — список
стандартных FDF-шаблонов для оверлея.

Позиция и размер оверлея задаются `UiX`, `UiY`, `UiWidth`, `UiHeight` (0..1,
начало координат — левый нижний угол). По умолчанию окно стоит по центру,
чуть выше середины, компактного размера.

## Консоль в игре (F7)

Кроме внешнего окна, в самой игре есть оверлей-консоль. **F7** (настраивается
через `UiHotkey`) показывает/скрывает её. Старая консоль на **F8** остаётся
основной.

Ввод: нажмите **Enter** в игре (откроется обычный чат), наберите `>> команда`
и снова **Enter**:

```
>> bj_PI
>> GetPlayerState(Player(0), PLAYER_STATE_RESOURCE_GOLD)
>> $u = sel()
>> GetUnitState($u, UNIT_STATE_LIFE)
```

Строки с `>>` не уходят в чат: они выполняются локально, а результат
печатается в оверлее. `>> ui clear` очищает оверлей, `>> ui off` / `>> ui on`
скрывает/показывает его.

Оверлей хранит историю (до 2000 строк) и автоматически прокручивается к
последним. Колесо мыши и **PageUp/PageDown** листают историю, `ui top` /
`ui bottom` переходят в начало/конец. `ui copy` копирует весь вывод в буфер
обмена. `ui clear` очищает оверлей, `ui off` / `ui on` скрывают/показывают его.
В открытом чате стрелка **↑** подставляет последнее отправленное сообщение
(в том числе команду `>> ...`).

Оверлей использует стандартные `EscMenu`-фреймы. Для их загрузки DLL:
- включает в реестре `Allow Local Files=1`;
- создаёт `JassConsole\stock.toc` рядом с `war3.exe`.

Если после первого запуска оверлея нет — перезапустите игру один раз.

Оверлей использует тот же диспетчер команд, что и внешняя консоль, поэтому
в нём доступны все команды: `help`, `find`, `globals`, `funcs`, `run`/`exec`
(построчные скрипты), `scripts`, `script`, `callfunc`, `callnative`, `say`,
`block`/`unblock`, `vars`/`reset`, `watch`, `alias`, `events`, `ujapi`,
JASS-выражения и глобалы (чтение и запись). `clear`/`cls` очищают оверлей,
`hide`/`exit`/`quit` скрывают его (как `ui off`).

Внешняя консоль поддерживает историю команд (**↑/↓**) и автодополнение по **Tab**
(команды, алиасы и имена нативов).

## Команды консоли

| Команда | Описание |
|---|---|
| `help` | справка |
| `help <имя>` | сигнатура нативной функции или значение константы |
| `find <текст>` | поиск функций по имени |
| `globals [префикс]` | глобалы карты/Blizzard.j с типами и значениями |
| `funcs [префикс]` | функции скрипта (включая функции карты) |
| `run <файл> [аргументы]` | выполнить скрипт из файла (ищет в `Scripts\`) |
| `scripts` | список доступных скриптов |
| `script <файл> [аргументы]` | выполнить JASS-скрипт через UjAPI (`ScriptMain`) |
| `say <текст>` | отправить сообщение в игровой чат (реальный ввод, как будто напечатал в чате) |
| `block <имя>` | заблокировать натив (сразу `return`) |
| `unblock <имя>` | разблокировать натив |
| `blocked` | список заблокированных |
| `unblockall` | разблокировать все |
| `watch <глобал>` | следить за значением в оверлее (`unwatch`, `unwatchall`) |
| `alias <имя> = <команда>` | командный алиас с сохранением в ini (`unalias`) |
| `events on\|off` | логировать вводимый чат в оверлей |
| `set <глобал> <значение>` | записать глобал карты (также `udg_X = ...`) |
| `vars` | список переменных |
| `unset $имя` | удалить переменную |
| `reset` | удалить все переменные |
| `clear` | очистить экран |
| `hide` | скрыть окно (F8 — показать) |

`say` не вызывает `DisplayChatMessage` — он реально отправляет сообщение через
игровой чат: вставляет текст в чат-бар игры и вызывает штатный обработчик
отправки. Это обычное сетевое сообщение, его видят другие игроки, и на него
срабатывают map-триггеры чата. Нужна загруженная карта: в главном меню
чат-бара нет.

## Скрипты

Можно заранее подготовить файл с командами консоли и запускать его по имени.
Если указано просто имя, сначала ищется `Scripts\<имя>` рядом с `war3.exe`,
затем имя в корне игры. Если указан путь — он используется как есть (и
дополнительно проверяется относительно корня игры и папки `Scripts`).

Если расширение не указано, пробуются `.jass`, `.j`, `.txt`, `.cmd`, `.jc`.

```
run example
run Scripts\example.jass
exec example
script example
scripts
```

Формат — одна команда на строку, как в `JassConsole.cmd`:

```
// комментарий
bj_PI
ExecuteFunc("InitBlizzardGlobals")
bj_FORCE_PLAYER[GetPlayerId(Player(0))]
$u = sel()
GetUnitState($u, UNIT_STATE_LIFE)
```

Строки, начинающиеся с `//`, игнорируются; `//` можно писать и в конце строки.
Для совместимости также поддерживаются `#` и `;`. Поддерживаются вложенные
`run` (до 8 уровней), локальные команды (`help`, `find`, `vars`, ...) и обычные
JASS-команды. Всё выполняется на потоке игры, как будто команды введены вручную.
Команды из файла выводятся в консоль с префиксом `>>`.

Скрипт может принимать аргументы:

```
run MyScript.jass 42 hello "two words"
```

Внутри доступны `$argc` и `$1..$N`. Аргументы передаются строками
(подставляются в JASS-выражения, например
`DisplayTextToPlayer(lp(), 0, 0, $1)`), кроме fourcc в одинарных кавычках —
такой аргумент передаётся как целое число (`run DemoSpawnAtCamera 'hfoo'`).
Путь с пробелами заключается в кавычки: `run "Scripts\My Script.jass" 1`.
Строка `@echo off` отключает вывод `>>` для последующих строк, `@echo on`
включает обратно.

Кодировка: UTF-8 (с BOM или без), UTF-16 LE/BE или ANSI. Размер файла — до 4 МБ.

## Демонстрационные скрипты (`Scripts\`)

Готовые файлы лежат в папке `examples\` этого проекта — скопируй их в
`<папка игры>\Scripts\` рядом с `war3.exe`.

Одиночная игра:

```
run DemoSpawnAtCamera 'hfoo'   // создать юнита с rawcode 'hfoo' в точке камеры
script DemoSpawnSquad 'hfoo' 5 // отряд из 5 пехотинцев вокруг точки камеры
```

Сетевая игра (клиентские/визуальные, игровое состояние не меняют):

```
script DemoPingItems 'I000'    // пинг предметов с rawcode 'I000' (0 = все предметы)
script DemoPingUnits 'hfoo'    // пинг всех пехотинцев на карте
run DemoConsoleTour            // чтение глобалов, камеры, имени игрока
run DemoChat                   // отправить реальное сообщение в общий чат
```

`DemoSpawnAtCamera` и `DemoSpawnSquad` создают юнитов только для локального
игрока — это демонстрации для одиночной игры; в мультиплеере создание юнитов
локально приведёт к рассинхрону. `DemoPingItems`/`DemoPingUnits` используют
локальные пинги и безопасны как клиентские помощники.

## Скрипты с аргументами (JASS)

Настоящие JASS-скрипты запускаются командой `script` (нужен UjAPI):

```
script FindItemJass 'I000'
script SomeScript 5 1.5 "hello"
```

Единый формат скрипта — функция `ScriptMain` (можно `Main`), в которую
передаются аргументы:

```jass
function ScriptMain takes integer rawcode returns nothing
    ...
endfunction
```

Аргументы из консоли конвертируются по типам параметров:
`integer`, `real`, `boolean`, `string`. Для `integer` можно использовать
fourcc (`'I000'`) или число. Строки можно брать в кавычки, если есть пробелы.

Готовый пример — `Scripts\FindItemJass.j` (пинг всех предметов с rawcode).

Набор доступных нативов зависит от окружения UjAPI. Если игра запущена
через UjAPI с его `common.j` (например, через Irina Connector), внутри
`.j`-скрипта доступны и нативы UjAPI:

```jass
function ScriptMain takes nothing returns nothing
    local jassthread t = GetJassMainThread()
    local integer gold = GetJassGlobalInteger(t, "udg_Gold")

    call SetJassGlobalInteger(t, "udg_Gold", gold + 100)
    call CallFunction("SomeMapFunction", "II", "1,2")
endfunction
```

Проверено на UjAPI 1.1.40.405: `GetJassMainThread`,
`GetJassGlobalInteger/Real`, `SetJassGlobalInteger/Real`,
`GetHandleCount`. `CallFunction` доступен, но его вызов из потока скрипта
нужно проверять на функциях конкретной карты — в тестовой melee-карте
пользовательских функций нет. Нативы, возвращающие `string`, в потоке
`.j`-скрипта на 1.26 работают нестабильно (пустая строка или падение),
поэтому для обмена используйте `integer`/`real`/`boolean`/`handle`.

Готовый мост к глобалам карты — `Scripts\GlobalBridge.j`:

```
script GlobalBridge udg_Gold 100
```

читает `udg_Gold`, прибавляет `100` и записывает обратно.

## Блокировка функций

Можно «выключить» нативную функцию — она будет сразу возвращать `0`/`null`:

```
block SetDayNightModels
blocked
unblock SetDayNightModels
unblockall
```

Например, `block SetDayNightModels` не даст карте менять модели дня/ночи.

Чтобы заблокировать функцию ещё до инициализации карты, добавь её в
`JassConsole.ini`:

```ini
[settings]
BlockNatives=SetDayNightModels
```

В ini по умолчанию строка с примером закомментирована — раскомментируй её,
если нужно блокировать постоянно.

Можно несколько через запятую:

```ini
BlockNatives=SetDayNightModels,SetTimeOfDayScale
```

Работает для **нативов из `game.dll`**. Функции скрипта карты (не нативы)
так блокировать нельзя — они не являются машинным кодом.

## UjAPI: настоящий JASS и его нативы

Если игра запущена через **UjAPILauncher** (UjAPI поддерживает 1.26a), консоль
автоматически подхватывает natives из `UjAPI.dll` — около 2334 функций.

```
ujapi
find GetUjAPIVersion
help GetUjAPIVersion
```

Запуск полноценного JASS-скрипта (не построчного, а настоящего — с функциями,
циклами, `if`, callback’ами):

```
script FindItemJass 'I000'
script SomeScript 5 1.5 "hello"
```

`script` запускает файл в JASS-VM UjAPI. Единый формат скрипта — функция
`ScriptMain` (или `Main`), в которую передаются аргументы. Старый `main`
без аргументов тоже поддерживается.
Путь можно указывать без папки `Scripts\` и без расширения.

Пример настоящего JASS-скрипта — `Scripts\FindItemJass.j`:

```jass
globals
    integer FIND_RAWCODE = 0
endglobals

function PingItem takes nothing returns nothing
    local item it = GetEnumItem()
    if GetItemTypeId(it) == FIND_RAWCODE then
        call PingMinimapEx(GetItemX(it), GetItemY(it), 10.0, 255, 0, 0, true)
    endif
endfunction

function ScriptMain takes integer rawcode returns nothing
    set FIND_RAWCODE = rawcode
    call EnumItemsInRect(GetWorldBounds(), null, function PingItem)
endfunction
```

Вызов функций карты **с аргументами** теперь обычным синтаксисом:

```
SomeMapFunction(5, 10)
AdjustPlayerStateBJ(Player(0), PLAYER_STATE_RESOURCE_GOLD, 100)
GetPlayerStartLocationLoc(Player(0))
```

Сигнатура строится автоматически по типам аргументов. Если нужен явный
контроль сигнатуры/параметров, остаётся `callfunc`:

```
callfunc SomeMapFunction "II" "5,10"
```

Вызов любого натива по имени:

```
callnative GetUjAPIVersion ""
```

В оверлее F7 это тоже работает:

```
>> script FindItemJass 'I000'
>> SomeMapFunction(5, 10)
```

Без UjAPI остаются только обычные однострочные скрипты консоли; `script`
вернёт сообщение, что `UjAPI.dll` не загружен.

## Синтаксис

Обычные вызовы JASS, вложенные вызовы, несколько команд через `;`.

* целые: `123`, `0x1F`, `-5`
* дробные: `1.5`, `0.25`, `1e3`
* логические: `true`, `false`
* строки: `"текст"` (поддерживаются `\n`, `\"`, `\\`)
* fourcc: `'hfoo'`, `'A000'`
* `null`
* переменные: `$имя` (присваивание `$имя = ...`)
* константы из `common.j`: `PLAYER_STATE_RESOURCE_GOLD`, `UNIT_STATE_LIFE`, ...

Встроенные функции:

* `lp()` — локальный игрок (`GetLocalPlayer`)
* `sel()` — первый выделенный юнит

## Примеры

```
Player(0)
GetPlayerState(Player(0), PLAYER_STATE_RESOURCE_GOLD)
SetPlayerState(Player(0), PLAYER_STATE_RESOURCE_GOLD, 100000)

$u = CreateUnit(Player(0), 'hfoo', 0, 0, 0)
GetUnitName($u)
GetUnitState($u, UNIT_STATE_LIFE)
SetUnitPosition($u, 300, 300)
SelectUnit($u, true)
sel()
KillUnit($u)
RemoveUnit($u)

DisplayTextToPlayer(lp(), 0, 0, "Привет из консоли")
Cheat("greedisgood 100000")
PanCameraToTimed(0, 0, 1.0)
```

Полезное:

```
$g = CreateGroup()
GroupEnumUnitsSelected($g, lp(), null)
FirstOfGroup($g)

ExecuteFunc("SomeFunctionFromMapScript")
```

## Функции карты

Функции из скрипта карты без аргументов вызываются обычным нативом `ExecuteFunc`:

```
ExecuteFunc("MyFunction")
```

С UjAPI функции с аргументами вызываются обычным синтаксисом:

```
MyFuncWithArgs(5, 10)
```

## Хранилище: gamecache / hashtable

Всё делается обычными JASS-функциями. Gamecache доступен и консоли, и карте
**по имени** (`InitGameCache("имя.w3v")` возвращает одни и те же данные):

```
$c = InitGameCache("JassConsole.w3v")
StoreInteger($c, "vars", "gold", 1000)
StoreReal($c, "vars", "rate", 2.5)
StoreBoolean($c, "vars", "flag", true)
StoreString($c, "vars", "name", "hello world")

GetStoredInteger($c, "vars", "gold")
GetStoredString($c, "vars", "name")
HaveStoredInteger($c, "vars", "gold")
FlushStoredInteger($c, "vars", "gold")
FlushStoredMission($c, "vars")

SaveGameCache($c)            // сохранить на диск (переживает перезапуск игры)
ReloadGameCachesFromDisk()   // перечитать кеши с диска
```

В карте тот же кеш:

```jass
local gamecache c = InitGameCache("JassConsole.w3v")
call StoreInteger(c, "vars", "gold", udg_gold)
set udg_gold = GetStoredInteger(c, "vars", "gold")
```

Обычные хеш-таблицы:

```
$h = InitHashtable()
SaveInteger($h, 0, 1, 12345)
LoadInteger($h, 0, 1)
SaveStr($h, 0, 2, "hello")
LoadStr($h, 0, 2)
```

## Переменные карты

Глобальные переменные скрипта **читаются напрямую по имени** — без правок карты:

```
bj_PI
bj_DEGTORAD
bj_isSinglePlayer
bj_changeLevelMapName
gg_trg_____________________________________001
udg_Score                         // глобал вашей карты
GetPlayerState(Player(0), PLAYER_STATE_RESOURCE_GOLD)
```

Поддерживаются типы:

* `integer` — целое,
* `real` — дробное,
* `boolean` — true/false,
* `string` — строка,
* `handle` — хэндл (выводится как `0x...`).

Массивы читаются по индексу (0..8191), элементы — те же типы:

```
bj_FORCE_PLAYER[0]
udg_Arr[5]
udg_Arr[GetPlayerId(Player(0)) + 1]
```

Индекс может быть целочисленным выражением: `+ - * / %` и скобки.
Если массив ещё не выделен или индекс больше текущего размера, возвращается
значение по умолчанию: `0` / `0.0` / `false` / `""` / `0x00000000`.

Глобалы можно **записывать прямо из консоли и оверлея** — без правок карты и
без UjAPI:

```
udg_Score = 100
bj_pauseAllUnitsFlag = true
udg_Arr[2] = 5
set udg_Score 100
```

Тип значения проверяется по типу символа: `integer`, `real`, `boolean`,
`string`, `handle`. Для массивов запись доступна в уже выделенные элементы
(`0..size-1`); если массив ещё не выделен или индекс вне размера — будет
понятная ошибка.

Списки символов:

```
globals udg_        // глобалы с типами и значениями
globals bj_queued
funcs Init          // функции скрипта/карты
```

Мониторинг значений в оверлее:

```
watch udg_Score bj_PI
unwatch udg_Score
unwatchall
```

При изменении значения оверлей печатает `[watch] udg_Score = ...`.

Запись также доступна из `.j`-скрипта (`script GlobalBridge udg_Score 10`).
При смене карты консольные переменные `$...` и `watch`-списки очищаются
автоматически. Подробности внутреннего устройства JASS VM (таблица символов,
`JassArray`, таблица функций) — в `docs/JASS_VM_1.26.md`.

## Пакетные команды (JassConsole.cmd)

Если положить в корень игры файл `JassConsole.cmd` (по одной команде в строке),
консоль выполнит его, как только карта загрузится, и запишет результат в
`JassConsole.log`. Строки, начинающиеся с `//` (а также `#` или `;`), — комментарии.
Это удобно для скриптов/тестов; файл после выполнения удаляется.

## Как это работает

* DLL загружается игрой как `.mix` и создаёт стандартную консоль Windows.
* Ввод читается в отдельном потоке.
* Команда передаётся в поток игры (`SendMessage` в подменённый WndProc окна
  Warcraft III) и выполняется там же, где работает JASS-VM. Это важно: JASS-функции
  нельзя вызывать из чужого потока — состояние VM хранится в TLS.
* Таблица 1291 нативной функции и адреса в `game.dll` уже сгенерированы в
  `src/natives_generated.h` (пересборка — `tools/gen.ps1`, см. раздел «Сборка»).
* Строки JASS создаются через внутреннюю функцию `game.dll+0x3BAA20`
  (C-строка → id строки), а для передачи в натив берётся указатель на объект строки
  из пула (`subsystem + 0x2874`).
* `real`-аргументы передаются в нативы **по указателю** (особенность 1.26), а
  `real`-результат возвращается в `EAX` как 32-битные биты float.
* Глобалы карты читаются из `ScriptDataTable` экземпляра `CJassInstance`
  (`vm+0x285C`): поиск по имени — `game.dll+0x42D560`, тип символа — `+0x18`,
  значение — `+0x20` (4=integer, 5=real, 6=string, 7=handle, 8=boolean;
  9/A/B/C/D — массивы). Массив — это объект `JassArray`
  (`+0x08` — размер, `+0x0C` — данные, элементы по 4 байта).
* Если натив падает, вызов перехватывается через SEH и консоль пишет
  `[!] native call raised an access violation`, игра обычно остаётся жива.

## Ограничения

* Только Warcraft III 1.26.0.6401. Для другой версии нужна новая таблица
  адресов — перегенерируйте `src/natives_generated.h` через `tools/gen.ps1`
  с `functions.txt`/`common.j` для нужной версии (и при необходимости
  `src/ujapi_generated.h` через `tools/gen_ujapi.py`).
* Одиночная игра. В мультиплеере изменения будут локальными (только у тебя) —
  это рассинхрон; использовать на свой риск.
* В одиночной игре при фокусе консоли игра ставится на паузу (стандартное поведение
  War3). Команды при этом всё равно выполняются.
* Часть AI-функций (адреса `0x2D....`) рассчитана на контекст AI-скрипта и может
  не работать/падать.
* Функции из скрипта карты без аргументов вызываются по имени через
  `ExecuteFunc("имя")`. С UjAPI функции с аргументами вызываются обычным
  синтаксисом `MyFunc(1, 2)`; для ручного случая есть `callfunc`.
* Глобальные переменные читаются и пишутся по имени
  (integer/real/boolean/string/handle), массивы — по индексу
  (`udg_Arr[0]`, `bj_FORCE_PLAYER[0]`). Запись в массивы — только в уже
  выделенные элементы (`0..size-1`).
* Консольные переменные `$...` и `watch`-списки не переживают смену карты —
  консоль очищает их автоматически при загрузке новой карты.
* В `.j`-скриптах (`script`) нативы UjAPI, возвращающие `string`, работают
  нестабильно; используйте `integer`/`real`/`boolean`/`handle`.

## Сборка

Нужен Windows и Visual Studio с C++ x86 (MSVC, компонент «Desktop development
with C++»). Внешние файлы и `UjAPI.dll` для обычной сборки **не нужны**:
таблицы `src/natives_generated.h` и `src/ujapi_generated.h` уже лежат в проекте.

Из папки проекта:

```
build.bat
```

Скрипт сам находит `vcvarsall.bat` через `vswhere`, компилирует `src\*.cpp`
в `JassConsole.mix` (статический CRT `/MT`, зависимости — только системные
DLL Windows). Удалить `obj\` и `.mix`:

```
build.bat clean
```

Если `cl.exe` не найден, установи Visual Studio с C++ x86 или запусти
`build.bat` из Developer Command Prompt (x86).

### Опциональная перегенерация таблиц

Обычной сборке это не требуется; инструменты нужны только при обновлении
таблиц (например, после смены версии игры или UjAPI):

* `tools\gen.ps1 -FunctionsFile <functions.txt> -CommonJ <common.j>`
  пересобирает `src/natives_generated.h`. Если параметры не указаны, скрипт
  ищет `tools\functions.txt` и `tools\common.j`.
* `python tools\gen_ujapi.py --dll <UjAPI.dll>` пересобирает
  `src/ujapi_generated.h` (нужен `objdump` в PATH или готовый файл
  дизассемблера через `--disasm`). Готовая таблица уже в репозитории.

## Файлы

```
JassConsole/
  build.bat                 - сборка (build.bat clean — очистка)
  JassConsole.mix           - готовая DLL (переименованная в .mix)
  JassConsole.ini.example   - пример настроек
  examples/                 - демонстрационные и примерные скрипты (скопировать в Scripts\)
  tools/gen.ps1             - генератор natives_generated.h (опционально)
  tools/gen_ujapi.py        - генератор ujapi_generated.h (опционально)
  docs/JASS_VM_1.26.md      - заметки по реверсу JASS VM (символы, массивы, вызовы)
  docs/UJAPI_INTEGRATION.md - интеграция UjAPI: таблица нативов, script, CallFunction
  src/
    main.cpp                - DllMain, рабочий поток
    terminal.cpp/.h         - консоль, ввод/вывод, hotkey
    game.cpp/.h             - поиск окна игры, подмена WndProc, вызов в потоке игры
    exec.cpp/.h             - парсер и исполнитель команд
    jass.cpp/.h             - вызов нативов, строки, константы
    native_db.cpp/.h        - быстрый поиск функций/констант
    natives_generated.h     - таблица нативов game.dll и констант
    ujapi_generated.h       - таблица нативов UjAPI (UjAPI 1.1.40.405)
```

