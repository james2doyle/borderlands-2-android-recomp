@echo off
setlocal
set "ROOT=%~dp0"
set "EXE=%ROOT%out\build\win-amd64-relwithdebinfo\borderlands.exe"
if not exist "%EXE%" (
  echo Not built yet. Put your game files in "%ROOT%game" and run build.bat first.
  exit /b 1
)
rem --log_flush_interval=1 keeps the log complete if the game crashes (attach logs\*.log to bug reports)
start "" "%EXE%" --game_data_root="%ROOT%game" --gpu_plugin=xenos --log_flush_interval=1 %*
