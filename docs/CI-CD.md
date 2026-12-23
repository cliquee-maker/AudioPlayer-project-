# Сборка и выпуск для Windows x64

[К обзору проекта](../README.md) · [Workflow](../.github/workflows/ci.yml) · [Скрипт упаковки](../scripts/package-windows.ps1)

## Когда запускается GitHub Actions

| Событие | Результат |
|---|---|
| Открытие или обновление pull request, push в `main` | Сборка и тесты Linux и Windows. После успешной проверки Windows доступен архив. |
| **Actions → CI → Run workflow** | Та же проверка для выбранной ветки или тега без создания релиза. |
| Push нового тега вида `vX.Y.Z` | После обеих проверок GitHub создаёт черновик релиза с ZIP и контрольной суммой. |

Для проверки рабочей ветки откройте pull request в `main`. Обычная отправка такой ветки без pull request сама по себе проверку не запускает.

## Как скачать плеер

1. В **Actions → CI** откройте запуск для нужного коммита.
2. В разделе **Artifacts** скачайте `windows-x64`. Срок хранения — 14 дней.
3. Извлеките из артефакта ZIP плеера и файл `.zip.sha256`. В PowerShell из папки с этими двумя файлами проверьте контрольную сумму. Для версии 1.0.0 команда выглядит так.

```powershell
$zip = 'LocalAudioPlayer-1.0.0-Windows-x64.zip'
$expected = (Get-Content -Raw "$zip.sha256").Split(' ')[0]
(Get-FileHash -Algorithm SHA256 $zip).Hash -eq $expected
```

Если результат `True`, распакуйте ZIP целиком и запустите `LocalAudioPlayer.exe`. Если результат `False`, скачайте оба файла заново из одного запуска и повторите проверку.

## Как выпустить новую версию

1. Выберите свободный номер версии и одинаково укажите его в `project(AudioPlayer VERSION …)` в [CMakeLists.txt](../CMakeLists.txt) и поле `version` в [vcpkg.json](../vcpkg.json).
2. После слияния в `main` проверьте сборку из Actions. Откройте трек, проверьте звук, эквалайзер и повторное открытие медиатеки.
3. Создайте и отправьте **новый тег** на проверенном коммите. Например, для версии `1.0.1` тег должен называться `v1.0.1`. При несовпадении номеров упаковка остановится.
4. Дождитесь шага **Draft Windows release**. Он сверяет SHA-256 и вызывает [gh release create](https://cli.github.com/manual/gh_release_create) с параметрами `--verify-tag --draft --generate-notes`. Право записи есть только у задачи подготовки релиза.
5. В **Releases** откройте черновик, проверьте описание, ZIP и файл контрольной суммы. Для публикации нажмите **Publish release**.

## Как повторить сборку локально

Подготовьте Qt 6.8.3 с Qt Multimedia, vcpkg, CMake и Ninja по [инструкции для Windows](../README.md). В PowerShell 7 с окружением MSVC x64 должны быть заданы `QT_ROOT_DIR` и `VCPKG_ROOT`. Выполняйте команды из корня проекта по очереди. При ошибке остановитесь и проверьте вывод.

```powershell
$env:PATH = "$env:QT_ROOT_DIR\bin;$env:PATH"
cmake --preset windows-msvc -DCMAKE_BUILD_TYPE=Release -DVCPKG_TARGET_TRIPLET=x64-windows -DAUDIOPLAYER_FETCH_DEPS=OFF -DBUILD_TESTING=ON
cmake --build --preset windows-msvc --parallel
$env:QT_QPA_PLATFORM = 'offscreen'
$env:PATH = "$PWD\build\windows-msvc\vcpkg_installed\x64-windows\bin;$env:PATH"
ctest --test-dir build/windows-msvc --output-on-failure --no-tests=error
./scripts/package-windows.ps1 -BuildDir build/windows-msvc
```

Скрипт собирает EXE, библиотеки Qt, FFmpeg, TagLib, zlib, среду выполнения MSVC и лицензии. Для загрузки текстов лицензий нужен интернет. Папка `assets/music` внутри архива остаётся пустой. Готовые файлы появляются в `dist/`, которую Git игнорирует. Локальный запуск ничего не публикует.
