# Отримати DMU.exe без встановлення програм

Локальна збірка потребує Visual Studio, Qt, CMake, Inno Setup. Якщо ставити їх неможливо, збірку виконує безкоштовний сервер GitHub (потрібні лише браузер та обліковий запис github.com).

1. Зайдіть на github.com → **New repository** → ім'я `dmu-browser` → **Private** → Create.
2. На сторінці репозиторію: **uploading an existing file** → розпакуйте цей архів і перетягніть **весь вміст** папки `DMU-Browser-v0.9.0` (разом із прихованою папкою `.github`; якщо браузер її не бере — натисніть Add file → Create new file, ім'я `.github/workflows/build.yml`, і вставте вміст файлу) → **Commit changes**.
3. Вкладка **Actions** → робочий процес `build-windows` запуститься сам (≈ 40–70 хв при першому запуску: Qt WebEngine великий).
4. Після завершення відкрийте запуск → розділ **Artifacts** → `DMU-Browser-windows-x64` → завантажте: `DMU-Browser-Setup-0.9.0-x64.exe`, `DMU-Browser-0.9.0-portable-x64.zip`, `SHA256SUMS.txt`.
5. Якщо крок червоний — відкрийте його лог і надішліть мені текст помилки: виправлю.

Вбудований Tor: за замовчуванням завантажується Tor Expert Bundle 15.0.8 (змінюється в `workflow_dispatch → tor_version`). Якщо завантаження не вдалося, збірка триває без Tor (режим `--tor` тоді потребує зовнішнього Tor на `127.0.0.1:9050`).

Примітки: Qt WebEngine поширюється за LGPLv3 (див. THIRD-PARTY-NOTICES.txt). Для комерційного розповсюдження підпишіть інсталятор сертифікатом підпису коду, інакше SmartScreen показуватиме попередження.

## Запуск без компіляції
Після кроку 3 збірка сама публікує **Release** (розділ Releases праворуч на сторінці репозиторію): там лежать `DMU-Browser-Setup-…exe`, `DMU-Browser-…-portable-x64.zip` і `SHA256SUMS.txt`.

- **Portable (без інсталяції):** завантажте zip → розпакуйте будь-куди → запустіть `Start-DMU.cmd` (або `Start-DMU-Private.cmd`, `Start-DMU-Tor.cmd`). Дані зберігаються у папці `data` поруч — можна носити на флешці.
- **Автозавантаження останньої версії:** `powershell -ExecutionPolicy Bypass -File scripts\Get-DMU.ps1 -Repo ваш-логін/dmu-browser` — скачує, перевіряє SHA-256, розпаковує в `%LOCALAPPDATA%\DMU-Portable` і запускає; повторний запуск оновлює програму, не чіпаючи даних.
- Для `Get-DMU.ps1` репозиторій має бути **публічним** (інакше Release не завантажити без токена). Приватний репозиторій: беріть файли вручну з Actions → Artifacts.
- Release з'являється після push у гілку `main`/`master`; Windows SmartScreen для непідписаного exe покаже попередження («Докладніше → Виконати в будь-якому разі»).

## Якщо Actions пише «Artifact storage quota has been hit»
Це ліміт безкоштовного сховища артефактів, а не помилка коду. Файли все одно потрапляють у **Releases** (вони квоту не витрачають). Щоб звільнити квоту: Settings → Actions → видаліть старі запуски/артефакти; квота перераховується кожні 6–12 годин.

git add .
git commit -m "Update project files"
git push origin main