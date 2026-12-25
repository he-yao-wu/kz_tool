@echo off
chcp 936 >nul
echo 正在加密 ClientQaPlugin 下全部 .lua 脚本（不修改原明文文件）...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0EncryptLua.ps1"
echo.
pause