@echo off
rem Double-click: build and run this lab
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\build_and_run.ps1" lab3
if errorlevel 1 pause
