Zero-Latency De-Esser v1.0.0  (CDXXXVI)
=======================================

Де-ессер с настоящей нулевой задержкой (VST3 + Audio Unit) для macOS.
Universal binary: Apple Silicon (arm64) + Intel (x86_64), macOS 11.0+.

ЧТО В ОБРАЗЕ
------------
  1. Install ZeroLatencyDeEsser.pkg — обычный установщик
  2. Fix Gatekeeper.command         — помощник для неподписанной сборки:
                                      снимает quarantine с пакета и установленных
                                      плагинов и открывает установщик
  README.txt                        — этот файл

УСТАНОВКА
---------
Способ 1 (если macOS пишет «разработчик не подтверждён»):
  правый клик по «2. Fix Gatekeeper.command» → «Открыть» (Open) → «Открыть».
  Скрипт скопирует .pkg в ~/Downloads, снимет карантин и откроет установщик.

Способ 2:
  правый клик по «1. Install ZeroLatencyDeEsser.pkg» → «Открыть» → «Открыть»,
  либо в Терминале:
     xattr -cr ~/Downloads/ZeroLatencyDeEsser-1.0.0.pkg   # если пакет скачан отдельно
     open ~/Downloads/ZeroLatencyDeEsser-1.0.0.pkg

Установщик попросит пароль администратора и поставит плагины для всех пользователей:
  /Library/Audio/Plug-Ins/VST3/DeEsser.vst3
  /Library/Audio/Plug-Ins/Components/DeEsser.component

ВАЖНО: если плагин уже ставился вручную в ~/Library/Audio/Plug-Ins (командой
./build.sh), установщик сам уберёт старые пользовательские копии из папок
сканирования, чтобы хост не показал дубль: они переедут в
  ~/Library/Audio/Plug-Ins/DeEsser-UserCopies-Backup/
Проверить можно так: папки VST3/Components в ~/Library/Audio/Plug-Ins снова
пусты, а сам плагин лежит в /Library/Audio/Plug-Ins.

ПОСЛЕ УСТАНОВКИ
---------------
  Logic Pro:
    Settings → Plug-In Manager → Reset & Rescan Selection
    Audio Units → CDXXXVI → Zero-Latency De-Esser   (aufx dees ZDES)

  Ableton Live 12:
    Preferences → Plug-Ins → VST3 → Rescan
    Audio Effects → Zero-Latency De-Esser

ЧТО ВНУТРИ
----------
  * обработка с нулевой задержкой (0 samples latency, no tail);
  * два режима: Full и Parallel (по умолчанию);
  * встроенный анализатор спектра: вход (синий), выход (белый),
    вырезанная энергия (янтарный), полоса детектора (синий колокол);
  * панель 560 × 480 на нативном AppKit;
  * AU содержит собственную копию VST3.

Сборка подписана ad-hoc (без Developer ID), поэтому macOS может показать
предупреждение Gatekeeper — пользуйтесь способом 1 или 2 выше.
