# Сетевые сервисы и тексты песен

[К обзору проекта](../README.md) · [Хранение данных](DB.md)

Локальные треки, очередь и подборки по истории работают без интернета. Сеть нужна для получения новых текстов песен и сведений о других исполнителях.

| Сервис | Что делает плеер |
|---|---|
| [MusicBrainzClient](../src/api/MusicBrainzClient.cpp) | Ищет исполнителя, уточняет его идентификатор и получает сведения о релизах. |
| [ListenBrainzClient](../src/api/ListenBrainzClient.cpp) | Находит похожих исполнителей по идентификатору MusicBrainz. |
| [LrclibClient](../src/lyrics/LrclibClient.cpp) | Ищет обычный текст песни и строки с временными метками по метаданным трека. |

## Рекомендации

[ExternalDiscoveryService](../src/api/ExternalDiscoveryService.cpp) объединяет результаты MusicBrainz и ListenBrainz. Запросы выполняются асинхронно. У сервисов отдельные [ограничители частоты запросов](../src/api/RateLimiter.cpp). [ApiCache](../src/api/ApiCache.cpp) хранит ответы в `stats.db` и учитывает срок их действия. При запуске приложение удаляет из этого кэша просроченные записи.

## Тексты песен

[LyricsService](../src/lyrics/LyricsService.cpp) сначала проверяет кэш. Если нужен свежий ответ, сервис обращается к LRCLIB. [LrcParser](../src/lyrics/LrcParser.cpp) разбирает метки времени, по которым интерфейс выбирает текущую строку. Для текста без меток доступен обычный просмотр.

Если у трека нет текста, проверьте название и исполнителя в тегах файла. Сетевые клиенты можно проверить отдельно с подменой HTTP-ответов.

```powershell
ctest --test-dir build -R 'test_(http|lyrics|musicbrainz|listenbrainz)' --output-on-failure
```
