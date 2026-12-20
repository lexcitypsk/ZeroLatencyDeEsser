# Zero-Latency De-Esser (VST3 + AU)

Де-ессер (подавитель шипящих/свистящих) для macOS и Windows с **настоящей нулевой
задержкой** и собственной нативной панелью. Подходит для записи, трекинга и живой
работы в сессии — там, где look-ahead де-ессеры добавляют задержку и мешают играть.

Форматы: **VST3** (macOS + Windows x64) и **AU** (macOS, Audio Unit — грузится в
Logic Pro как обычный эффект). Vendor в DAW: **CDXXXVI**.

## Скачать / Download

- **Установщик:** [`ZeroLatencyDeEsser-1.0.0.pkg`](https://github.com/lexcitypsk/ZeroLatencyDeEsser/releases/download/v1.0.0/ZeroLatencyDeEsser-1.0.0.pkg)
  — VST3 + Audio Unit, universal (**Apple Silicon + Intel**), macOS 11.0+.
- **Образ с установщиком:** [`ZeroLatencyDeEsser-1.0.0.dmg`](https://github.com/lexcitypsk/ZeroLatencyDeEsser/releases/download/v1.0.0/ZeroLatencyDeEsser-1.0.0.dmg)
  — `.pkg`, памятка и `Fix Gatekeeper.command` для неподписанной сборки.
- **Windows (VST3, 64-bit):** [`ZeroLatencyDeEsser-1.0.0-windows-x64-setup.exe`](https://github.com/lexcitypsk/ZeroLatencyDeEsser/releases/download/v1.0.0/ZeroLatencyDeEsser-1.0.0-windows-x64-setup.exe)
  — установщик в `C:\Program Files\Common Files\VST3`, Windows 10/11 x64, без VC++
  Redistributable (статический CRT).
- **Windows portable:** [`ZeroLatencyDeEsser-1.0.0-windows-x64.zip`](https://github.com/lexcitypsk/ZeroLatencyDeEsser/releases/download/v1.0.0/ZeroLatencyDeEsser-1.0.0-windows-x64.zip)
  — `ZeroLatencyDeEsser.vst3` + `portable-install.cmd` для установки только текущему
  пользователю (без прав администратора).

Все релизы: [github.com/lexcitypsk/ZeroLatencyDeEsser/releases](https://github.com/lexcitypsk/ZeroLatencyDeEsser/releases)

![Интерфейс Zero-Latency De-Esser](docs/ui.png)

## Интерфейс

Панель **560 × 480** в той же тёмной теме, что и `ZeroLatencyLimiter` (фон `#1C1C1F`,
акцент `#0A84FF`; на macOS — системный SF и нативный AppKit/NSView, на Windows —
Segoe UI и owner-drawn HWND с GDI+/GDI, без VSTGUI).

- **Sibilance analyzer** — живой анализатор спектра, как в FabFilter Pro-DS: видно,
  какая область сигнала реально обрабатывается де-ессером.
  - **Синяя линия и заливка** — спектр входа, **белая линия** — спектр выхода.
  - **Янтарная заливка (CUT)** — разница между входом и выходом, т. е. энергия,
    которую де-ессер убрал. В режиме *Parallel* она появляется только под
    подсвеченной зоной детектора, в *Full* — тянется по всему спектру, пока
    срабатывает шипящая.
  - **Синяя колоколообразная кривая с маркером** — АЧХ полосы детектора; её
    **−3 дБ зона** подсвечена полупрозрачным синим. При движении `Frequency` и
    `Bandwidth` кривая, зона и подпись (`7.00 kHz · Q 2.00`) обновляются на лету.
  - Логарифмическая ось **100 Гц – 20 кГц** (метки 100 / 1k / 2k / 4k / 8k / 16k),
    уровни −60…0 dBFS (сетка на −24 / −48 dBFS), легенда `IN · OUT · CUT`.
  - FFT 8192 точки с окном Ханна считается **в UI-потоке** (30 обновлений/с).
    Аудиопоток в это время лишь пишет пару `{вход, выход}` на сэмпл в lock-free
    кольцевой буфер: без блокировок, аллокаций и ожиданий. Поэтому обработка звука
    остаётся **без задержки**, а анализатор может отставать на окно FFT — как и
    задумано. Когда звук перестаёт идти, картинка на ~0.3 с замирает и плавно
    гаснет в состояние «no signal».
- **Слайдеры + числовые поля** — 7 Continuous-параметров. Клик по числу превращает
  его в поле ввода: можно напечатать `7.5 kHz`, `7500`, `4:1`, `-18 dB`, `2 ms`,
  `1,5 Q` и т. п. `Enter`/`Tab`/клик мимо — применить, `Esc` — отменить; неверный
  текст возвращает прежнее значение, выход за диапазон — ограничивается.
  Стрелки на выбранном слайдере меняют значение на 1 % диапазона.
- **Mode** — переключатель-пилюля `FULL | PARALLEL` (клик или пробел/стрелки).
- **Bypass** — кнопка `BYPASS` → `BYPASSED` (акцентная заливка); при обходе
  анализатор и GR-метр притухают, чтобы состояние было видно сразу.
- **Gain reduction** — полоса 0…−30 дБ (зелёный → янтарный → красный) и значение
  в дБ; обновление 30 Гц, значения следуют за автоматизацией хоста.
- **Доступность**: подписи VoiceOver у всех контролов, подсказки при наведении,
  Tab-фокус, управление с клавиатуры (пробел/стрелки на переключателях, стрелки
  на слайдерах).

Одна и та же панель используется в VST3 и в AU (AU-обёртка встраивает тот же VST3).

### Анализатор в работе

Режим **Parallel**, шипящая полоса 7 кГц: янтарная зона «CUT» лежит точно под
подсвеченной зоной детектора, бас и середина (синяя и белая линии совпадают) не тронуты.

![Анализатор в режиме Parallel](docs/ui_analyzer.png)

Режим **Full**: та же шипящая приглушает весь сигнал, поэтому янтарная разница
между входом и выходом идёт по всему спектру.

![Анализатор в режиме Full](docs/ui_analyzer_full.png)

## Что это по сути

Комбинация идей **FabFilter Pro-DS** (частотно-зависимое детектирование шипящих,
режим «параллельного» подавления только полосы) и штатного **DeEsser в Logic Pro**
(frequency / threshold / ratio / attack / release). Реализовано как
feed-forward компрессор по полосе sibilance:

```
sidechain = 0.5·(L + R)              стерео-линк детектора
band      = band-pass(sidechain)     изолирует область шипящих (2–12 кГц)
level     = RMS(band)                быстрый RMS, ~5 мс
excess    = level − threshold
targetGR  = excess > 0 ? excess·(1 − 1/ratio) : 0     feed-forward закон
GR        = envelope(targetGR, attack, release)        каузальный конверт
gain      = 10^(−GR/20)

Full mode:      out = in · gain
Parallel mode:  out = (in − band) + band·gain          режет только шипящую полосу
```

## Характеристики

- **Задержка 0 сэмплов** — нет look-ahead, нет буфера, `getLatencySamples() == 0`.
- **Без хвоста (no tail)** — обработка заканчивается вместе с сигналом.
- **Анализатор не влияет на звук и задержку** — аудио-путь не меняется: сэмпл
  проходит ту же цепочку, а для панели лишь копируется в отдельный кольцевой буфер
  (`AnalyzerTap`, 16384 кадра, single-producer/single-consumer, атомарные позиции).
  Нет блокировок, аллокаций и системных вызовов в audio-callback; FFT, сглаживание
  и отрисовка — только в UI-потоке. Если панель не успевает забирать кадры, они
  отбрасываются, а не тормозят обработку. У каждого экземпляра плагина свой tap.
- **Частотная селективность** — детектор и подавление работают по band-pass на
  частоте шипящих, бас и середина не трогаются (в parallel-режиме — точно прозрачны).
- **Стерео-линк** — gain reduction общий для L/R (детектор по моно-сумме).
- **Два режима подавления**: *parallel* (по умолчанию, чище — режется только полоса
  шипящих) и *full* (как классический DeEsser — при срабатывании приглушается всё).
- **RMS-детектор + attack/release** — независимые от sample rate константы времени.
- **Make-up gain** и **safety clip** на 0 dBFS.
- **Мгновенная атака энвелопы**, плавное восстановление — без щелчков и «накачки».
- **Собственная панель** — живой анализатор спектра (вход / выход / вырезанная
  энергия / полоса детектора), GR-метр, ввод точных значений.
- **Universal binary**: `arm64` (Apple Silicon) + `x86_64` (Intel).

## Параметры

| Параметр | Диапазон | По умолчанию | Назначение |
|---|---|---|---|
| Bypass | on/off | off | Пропускает сухой сигнал |
| Frequency | 2000…12000 Hz | 5000 Hz | Центр полосы детектирования шипящих |
| Bandwidth | 0.5…8.0 (Q) | 1.41 | Ширина полосы; выше = уже |
| Threshold | −60…0 dBFS | −12 dB | Порог срабатывания по полосе |
| Ratio | 1…10 : 1 | 4 : 1 | Степень подавления |
| Attack | 0.1…100 ms | 5 ms | Скорость начала подавления |
| Release | 10…500 ms | 80 ms | Скорость восстановления |
| Mode | 0/1 (Full/Parallel) | Parallel | Что именно приглушается |
| Make-Up | 0…12 dB | 0 dB | Компенсация уровня после подавления |

## Как пользоваться

- Вокал: `Frequency` ~5–7 кГц (для «с»/«ш»), `Threshold` подберите так, чтобы
  GR-метр дёргался только на шипящих, а не на всём вокале.
- `Bandwidth` ~1.0–2.0 — типично; уже (Q выше) — точечно, шире — мягче.
- `Attack` 1–10 ms, `Release` 50–150 ms — музыкально.
- **Parallel** — почти всегда лучший выбор: бас и тело вокала остаются нетронутыми.
- **Full** — если нужен «классический» эффект, как в штатном DeEsser Logic.
- Точные значения удобно вводить с клавиатуры: клик по числу справа от названия
  параметра → ввод (`7.5 kHz`, `4:1`, `80 ms`) → `Enter`.

## Совместимость

- **macOS:** 11.0+ (deployment target; universal `arm64` + `x86_64`)
- **Windows:** 10/11 x64 (один самодостаточный `ZeroLatencyDeEsser.vst3`, статический
  CRT — VC++ Redistributable не требуется)
- **Форматы:** VST3 (`com.example.deesser`), AU (`aufx / dees / ZDES`, `.component`)
- **DAW:** Logic Pro, Ableton Live 12, Cubase/Nuendo, Studio One, REAPER, Bitwig,
  FL Studio и другие хосты с поддержкой AU/VST3
- **Панель:** 560 × 480, масштабируется хостом (HiDPI/Retina)

## Сборка и установка

Требуется **Xcode Command Line Tools**, **CMake 3.25+** и **VST3 SDK**
(нужен также Apple-модуль `external.apple.audiounitsdk` для AU-обёртки).

```bash
git clone https://github.com/lexcitypsk/ZeroLatencyDeEsser.git
cd ZeroLatencyDeEsser
git clone --recurse-submodules https://github.com/steinbergmedia/vst3sdk.git ../vst3sdk-master

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSMTG_ENABLE_AUV2_BUILDS=ON
cmake --build build --target deesser_dsp_test deesser_ui_preview DeEsser DeEsser_AU -j4

./build/deesser_dsp_test                       # DSP-тесты (zero-latency, селективность, прозрачность)
mkdir -p build/ui && ./build/deesser_ui_preview build/ui   # UI-тесты + PNG-снимки панели
cmake --install build                          # VST3 → ~/Library/Audio/Plug-Ins/VST3
```

CMake ищет SDK в `../vst3sdk-master` рядом с проектом. Другой путь можно задать
через `-DVST3SDK_ROOT=/path/to/vst3sdk` или переменную окружения `VST3SDK_ROOT`.

Или всё сразу одной командой:

```bash
./build.sh    # сборка + DSP-тесты + установка VST3 + auval
```

AU автоматически копируется в `~/Library/Audio/Plug-Ins/Components` на этапе
POST_BUILD (`DeEsser.component`, внутрь встроена копия VST3). При изменении VST3
цель `DeEsser_AU` перелинковывается и заново собирает/подписывает/устанавливает
AU-бандл.

### Готовый установщик (Apple Silicon + Intel)

Плагин собран как **universal binary** (`arm64` + `x86_64`), macOS 11.0+.
Установщик ставит обе версии сразу для всех пользователей:

- `installer/dist/ZeroLatencyDeEsser-1.0.0.pkg` — пакет установки
  (положит `DeEsser.vst3` в `/Library/Audio/Plug-Ins/VST3` и `DeEsser.component`
  в `/Library/Audio/Plug-Ins/Components`; спросит пароль администратора);
- `installer/dist/ZeroLatencyDeEsser-1.0.0.dmg` — образ с этим `.pkg`, `README.txt`
  и `Fix Gatekeeper.command` (снимает карантин и открывает установщик).

Сборка установщика из исходников:

```bash
./installer/build-installer.sh
```

Скрипт пересобирает `DeEsser` + `DeEsser_AU`, staging-копирует бандлы, подписывает
ad-hoc, собирает `.pkg` (`pkgbuild`, `postinstall`: снимает quarantine, убирает старые
пользовательские копии из `~/Library/Audio/Plug-Ins` в
`~/Library/Audio/Plug-Ins/DeEsser-UserCopies-Backup`, обновляет кэш
`AudioComponentRegistrar`), затем `.dmg` (`hdiutil`) и проверяет payload:
SHA-256 совпадает со сборкой, `lipo` подтверждает `x86_64 arm64`, `minos 11.0`,
`auval` — `AU VALIDATION SUCCEEDED`.

Подпись — **ad-hoc** (Developer ID в системе нет), поэтому скачанный из сети установщик
macOS пометит как «от неустановленного разработчика»: откройте `.pkg` правым кликом →
«Открыть» либо запустите `2. Fix Gatekeeper.command` из DMG (снимает `com.apple.quarantine`).

Проверка AU штатной утилитой Apple:

```bash
auval -v aufx dees ZDES
```

UI-тест `deesser_ui_preview` собирает реальный AppKit-редактор off-screen и проверяет:
синхронизацию «хост → панель» (слайдеры, поля, режим, полоса и подпись анализатора,
GR-метр), обратную связь «панель → контроллер» (слайдеры, ввод значений с единицами,
неверный ввод, клэмп по диапазону, Bypass, Mode), а также сквозной путь анализатора
`процессор → AnalyzerTap → FFT → вид`: калибровку спектра на тонах (7.5 кГц = −1.9 dBFS),
что в *Parallel* режется только полоса, в *Full* — весь сигнал, что в Bypass разница
вход/выход равна нулю, что задержка остаётся `0` сэмплов, а после остановки звука
спектр гаснет в «no signal». Снимки пишутся в `build/ui/`:
`ui_preview.png`, `ui_preview_full.png`, `ui_preview_bypassed.png`,
`ui_preview_analyzer.png`, `ui_preview_analyzer_full.png`.

### Сборка для Windows (VST3 x64)

Windows-версия собирается из тех же исходников: общий DSP/контроллер и
owner-drawn редактор `source/DeEsserViewWin.cpp` (HWND + GDI+, без VSTGUI).
CI — `.github/workflows/windows.yml` (`windows-latest`, MSVC, NSIS): собирает
`ZeroLatencyDeEsser.vst3`, гоняет DSP-тест и VST3 load/UI smoke-тест (загружает
DLL как DAW, открывает редактор, кликает Bypass/Mode/слайдер, вводит `3.5 kHz`,
пишет `deesser_editor.png`), пакует portable-zip и NSIS-установщик.

Локально (Visual Studio 2022 + CMake 3.25+ + NSIS 3):

```powershell
git clone --recurse-submodules https://github.com/steinbergmedia/vst3sdk.git ..\vst3sdk
powershell -ExecutionPolicy Bypass -File installer\windows\build-windows.ps1
```

Скрипт собирает плагин и тесты, запускает smoke-тест и кладёт в `installer\dist\`:

- `ZeroLatencyDeEsser-1.0.0-windows-x64-setup.exe` — установщик для всех
  пользователей в `C:\Program Files\Common Files\VST3` (плюс запись в
  «Программы и компоненты» и деинсталлятор);
- `ZeroLatencyDeEsser-1.0.0-windows-x64.zip` — portable-комплект с
  `portable-install.cmd` (`%LOCALAPPDATA%\Programs\Common\VST3`).

Ручная установка уже собранного файла:
`powershell -File installer\install-windows.ps1 [-AllUsers] [-Source <path>]`.
После установки перезапустите DAW и нажмите Rescan; плагин появится как
**Zero-Latency De-Esser** (vendor **CDXXXVI**).

## Подключение в DAW

**Logic Pro**
`Settings → Plug-In Manager → Reset & Rescan Selection`
`Audio Units → CDXXXVI / Zero-Latency De-Esser → aufx dees ZDES`

**Ableton Live 12**
`Preferences → Plug-Ins → VST3 → Rescan` → `Audio Effects → Zero-Latency De-Esser`.

**Windows (Cubase / Nuendo / Studio One / REAPER / Bitwig / FL Studio)**
`Studio → VST Plug-in Manager → Rescan All` (Cubase/Nuendo) либо
`Preferences → Plug-Ins → VST3 → Rescan` (REAPER) → `CDXXXVI → Zero-Latency De-Esser`.

## Структура

```
source/DeEsserIDs.h             ID/FUID, диапазоны и дефолты параметров
source/DeEsserProcessor.h/.cpp  DSP-ядро (feed-forward zero-latency de-esser) + запись в tap
source/DeEsserController.h/.cpp VST3-контроллер (9 параметров, createView → DeEsserView),
                                владеет AnalyzerTap и отдаёт его процессору через IAnalyzerPeer
source/DeEsserAnalyzer.h        AnalyzerTap (lock-free SPSC-кольцо) + IAnalyzerPeer
source/DeEsserView.h/.mm        AppKit-редактор: IPlugView + NSView-панель и контролы
source/DeEsserViewWin.h/.cpp    Windows-редактор: IPlugView + HWND/GDI+ (анализатор, слайдеры, поля ввода)
source/DeEsserAnalyzerView.h    ZDAnalyzerView: анализатор спектра (FFT 8192, Hann, UI-поток, macOS)
source/DeEsserTheme.h           палитра, типографика и метрики панели
source/PluginFactory.cpp        VST3 factory
source/au-info.plist            AU metadata (aufx/dees/ZDES)
source/fix_vst3_plist.py        исправление Info.plist VST3 + мин. версия macOS
tests/dsp_test.cpp              автономные DSP-тесты (без DAW)
tests/ui_preview.mm             UI-тест синхронизации + off-screen скриншоты (macOS)
tests/vst3_load_test.cpp        Windows smoke-тест: загрузка VST3, редактор HWND/GDI+, клики и ввод
docs/ui*.png                    снимки панели (обычный вид, bypass, анализатор Parallel/Full)
CMakeLists.txt                  сборка VST3 (macOS/Windows) + AU + тесты + UI-preview
.github/workflows/windows.yml   CI: Windows VST3 + DSP/UI-тесты + NSIS-установщик + релизные ассеты
installer/windows/              NSIS-скрипт, portable cmd, build-windows.ps1, README для Windows
installer/icon/CDXXXVI.ico      иконка установщика Windows
installer/install-windows.ps1   установка собранного .vst3 в per-user или общую папку VST3
build.sh                        сборка, тесты, установка, auval
installer/build-installer.sh    сборка .pkg + .dmg (universal arm64 + x86_64)
installer/scripts/postinstall   postinstall пакета (quarantine, дубли, кэш AU)
installer/Fix Gatekeeper.command  помощник для неподписанного установщика
installer/README.txt            памятка пользователю внутри DMG
installer/dist/                 готовые ZeroLatencyDeEsser-1.0.0.pkg и .dmg
```
