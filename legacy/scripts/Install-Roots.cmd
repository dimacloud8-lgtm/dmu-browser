@echo off
rem Встановлення кореневих сертифікатів у сховище Windows (для XP/7, де немає сучасних коренів).
rem Покладіть файли .cer/.crt/.der (наприклад, isrgrootx1.der з letsencrypt.org/certs) у папку "certs" поруч зі скриптом.
rem Запуск від імені адміністратора.
setlocal
set "DIR=%~dp0certs"
if not exist "%DIR%" (
  echo Створіть папку "%DIR%" і покладіть туди кореневі сертифікати.
  pause
  exit /b 1
)
for %%F in ("%DIR%\*.cer" "%DIR%\*.crt" "%DIR%\*.der") do (
  echo Встановлення %%~nxF
  certutil -addstore -f Root "%%~fF" >nul 2>nul
  if errorlevel 1 rundll32 cryptext.dll,CryptExtAddCER "%%~fF"
)
echo Готово.
pause
