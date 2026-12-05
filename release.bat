@echo off
chcp 65001 >nul
title Bonderium Release
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0release.ps1"
pause