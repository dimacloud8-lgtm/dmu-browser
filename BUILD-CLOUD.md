# Отримати DMU.exe без встановлення програм

Локальна збірка потребує Visual Studio, Qt, CMake, Inno Setup. Якщо ставити їх неможливо, збірку виконує безкоштовний сервер GitHub (потрібні лише браузер та обліковий запис github.com).

1. Зайдіть на github.com → **New repository** → ім'я `dmu-browser` → **Private** → Create.
2. На сторінці репозиторію: **uploading an existing file** → розпакуйте цей архів і перетягніть **весь вміст** папки `DMU-Browser-v0.9.0` (разом із прихованою папкою `.github`; якщо браузер її не бере — натисніть Add file → Create new file, ім'я `.github/workflows/build.yml`, і вставте вміст файлу) → **Commit changes**.
3. Вкладка **Actions** → робочий процес `build-windows` запуститься сам (≈ 40–70 хв при першому запуску: Qt WebEngine великий).
4. Після завершення відкрийте запуск → розділ **Artifacts** → `DMU-Browser-windows-x64` → завантажте: `DMU-Browser-Setup-0.9.0-x64.exe`, `DMU-Browser-0.9.0-portable-x64.zip`, `SHA256SUMS.txt`.
5. Якщо крок червоний — відкрийте його лог і надішліть мені текст помилки: виправлю.

Вбудований Tor: за замовчуванням завантажується Tor Expert Bundle 15.0.8 (змінюється в `workflow_dispatch → tor_version`). Якщо завантаження не вдалося, збірка триває без Tor (режим `--tor` тоді потребує зовнішнього Tor на `127.0.0.1:9050`).

Примітки: Qt WebEngine поширюється за LGPLv3 (див. THIRD-PARTY-NOTICES.txt). Для комерційного розповсюдження підпишіть інсталятор сертифікатом підпису коду, інакше SmartScreen показуватиме попередження.


cd D:\PROJECT2025\DMU_Browser\DMU-Browser-v0.9.0-source\DMU-Browser-v0.9.0
git init
git add .
git commit -m "Initial commit - DMU Browser v0.9.0"
git branch -M main
git remote add origin https://github.com/dimacloud8-lgtm/dmu-browser.git
git push -u origin main


git pull origin main --rebase
git push -u origin main