<# 
.SYNOPSIS
    Скрипт релиза Bonderium: сборка, тег, пуш, создание GitHub Release с ZIP.
.DESCRIPTION
    1. Спрашивает версию (vX.Y.Z или vX.Y.Z-beta.N)
    2. Спрашивает заметки релиза (можно пропустить — откроет редактор)
    3. Собирает Release-бинарник через CMake + MinGW
    4. Создаёт ZIP: Bonderium-windows-x64.zip
    5. Коммитит изменения (если есть), создаёт тег, пушит в origin
    6. Создаёт GitHub Release через gh CLI (или API, если gh нет)
.REQUIREMENTS
    - Git в PATH
    - CMake в PATH
    - LLVM-MinGW (clang++/mingw32-make) в PATH
    - gh CLI (GitHub CLI) в PATH ИЛИ переменная GH_TOKEN с Personal Access Token (repo scope)
    - Репозиторий уже подключён к origin (git remote add origin ...)
#>

param(
    [switch]$SkipBuild,      # Пропустить сборку (использовать существующий Bonderium.exe)
    [switch]$Draft,          # Создать как черновик
    [switch]$Prerelease,     # Пометить как предварительный релиз (beta)
    [string]$Version,        # Версия (если не задана — спросит интерактивно)
    [string]$Notes,          # Заметки релиза (если не заданы — откроет notepad)
    [string]$Repo = ""       # owner/repo (если не задан — возьмёт из git remote)
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# ---------- Утилиты ----------
function Ask([string]$Prompt, [string]$Default = "") {
    if ($Default) { $Prompt += " [$Default]" }
    $Prompt += ": "
    $ans = Read-Host -Prompt $Prompt
    if (-not $ans -and $Default) { return $Default }
    return $ans
}

function AskMultiline([string]$Prompt) {
    Write-Host $Prompt -ForegroundColor Cyan
    Write-Host "Введите текст. Пустая строка — завершить ввод." -ForegroundColor Gray
    $lines = @()
    while ($true) {
        $line = Read-Host
        if ($line -eq "") { break }
        $lines += $line
    }
    return $lines -join "`n"
}

function Run([string]$Cmd, [string]$Desc = "") {
    if ($Desc) { Write-Host "▶ $Desc" -ForegroundColor Green }
    Write-Host "  $Cmd" -ForegroundColor Gray
    $exit = (cmd /c $Cmd 2>&1)
    $code = $LASTEXITCODE
    if ($code -ne 0) {
        Write-Host "Ошибка ($code):" -ForegroundColor Red
        $exit | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
        throw "Команда упала: $Cmd"
    }
    return $exit
}

function HasCmd([string]$Name) { return (Get-Command $Name -ErrorAction SilentlyContinue) -ne $null }

# ---------- Проверки ----------
Write-Host "=== Bonderium Release Script ===" -ForegroundColor Cyan

if (-not (HasCmd git))    { throw "Git не найден в PATH" }
if (-not (HasCmd cmake))  { throw "CMake не найден в PATH" }
if (-not (HasCmd mingw32-make) -and -not (HasCmd make)) { throw "MinGW (mingw32-make) не найден в PATH" }

# gh CLI или GH_TOKEN
$UseGh = HasCmd gh
$HasToken = $env:GH_TOKEN -or $env:GITHUB_TOKEN
if (-not $UseGh -and -not $HasToken) {
    Write-Host "⚠ gh CLI не найден и нет GH_TOKEN." -ForegroundColor Yellow
    Write-Host "  Установи gh: winget install GitHub.cli" -ForegroundColor Gray
    Write-Host "  Или задай $env:GH_TOKEN (PAT с scope=repo)" -ForegroundColor Gray
    if (-not (Ask "Продолжить без создания Release на GitHub? (только тег+пуш) [y/N]") -match '^y') {
        exit 1
    }
}

# ---------- Ввод версии ----------
if (-not $Version) {
    $lastTag = git describe --tags --abbrev=0 2>$null
    $hint = if ($lastTag) { "последний тег: $lastTag" } else { "пример: v0.2.0 или v0.2.0-beta.1" }
    $Version = Ask "Версия (SemVer с префиксом v)" $hint
}
if ($Version -notmatch '^v\d+\.\d+\.\d+(-beta\.\d+)?$') {
    throw "Неверный формат версии. Ожидается vX.Y.Z или vX.Y.Z-beta.N (например v0.2.0)"
}
$IsBeta = $Version -match '-beta\.\d+$'
if ($IsBeta -and -not $Prerelease) { $Prerelease = $true; Write-Host "Обнаружен beta-суффикс → Prerelease = true" -ForegroundColor Yellow }

# ---------- Обновляем version.txt (для CMake) ----------
$verForFile = $Version -replace '^v', ''
$verPath = Join-Path $ProjectDir "version.txt"
$verForFile | Set-Content -Encoding UTF8 -NoNewline $verPath
Write-Host "✓ version.txt обновлён: $verForFile" -ForegroundColor Green

# ---------- Заметки релиза ----------
if (-not $Notes) {
    $Notes = AskMultiline "Заметки релиза (Enter — открыть notepad, пустая строка — закончить):"
    if (-not $Notes) {
        $tmp = [IO.Path]::GetTempFileName() + ".md"
        "@ $Version

## Изменения
- 

## Скачивание
- \`Bonderium-windows-x64.zip\` — Windows x64" | Set-Content -Encoding UTF8 $tmp
        notepad $tmp
        $Notes = Get-Content -Raw -Encoding UTF8 $tmp
        Remove-Item -Force $tmp
    }
}

# ---------- Репозиторий ----------
if (-not $Repo) {
    $url = git remote get-url origin 2>$null
    if ($url -match 'github\.com[:/](.+?)/(.+?)(?:\.git)?$') {
        $Repo = "$($matches[1])/$($matches[2])"
    } else {
        $Repo = Ask "Репозиторий (owner/repo)"
    }
}
Write-Host "Репозиторий: $Repo" -ForegroundColor Cyan

# ---------- Сборка ----------
$ProjectDir = $PSScriptRoot
$BuildDir = Join-Path $ProjectDir "build"
$ExePath = Join-Path $BuildDir "Bonderium.exe"
$ZipName = "Bonderium-windows-x64.zip"
$ZipPath = Join-Path $ProjectDir $ZipName

if (-not $SkipBuild) {
    Write-Host "`n=== Сборка Release ===" -ForegroundColor Cyan
    if (Test-Path $BuildDir) { Remove-Item -Recurse -Force $BuildDir }
    Run "cmake -S `"$ProjectDir`" -B `"$BuildDir`" -DCMAKE_BUILD_TYPE=Release -G `"MinGW Makefiles`"" "Configure"
    Run "cmake --build `"$BuildDir`" --config Release" "Build"
    if (-not (Test-Path $ExePath)) { throw "Не найден $ExePath после сборки" }
    Write-Host "✓ Собрано: $ExePath" -ForegroundColor Green
} else {
    if (-not (Test-Path $ExePath)) { throw "Файл $ExePath не найден. Убери -SkipBuild или собери вручную." }
    Write-Host "✓ Используем существующий: $ExePath" -ForegroundColor Green
}

# ---------- ZIP ----------
Write-Host "`n=== Упаковка ZIP ===" -ForegroundColor Cyan
if (Test-Path $ZipPath) { Remove-Item -Force $ZipPath }
if (HasCmd 7z) {
    Run "7z a `"$ZipPath`" `"$ExePath`"" "7-Zip"
} elseif (HasCmd zip) {
    Run "zip -j `"$ZipPath`" `"$ExePath`"" "zip"
} else {
    # PowerShell нативный (медленнее, но работает)
    Compress-Archive -Path $ExePath -DestinationPath $ZipPath -Force
}
Write-Host "✓ ZIP: $ZipPath" -ForegroundColor Green

# ---------- Git: коммит, тег, пуш ----------
Write-Host "`n=== Git: коммит, тег, пуш ===" -ForegroundColor Cyan

# Проверим, есть ли изменения
$status = git status --porcelain
if ($status) {
    $msg = Ask "Сообщение коммита" "Release $Version"
    Run "git add -A" "Add all"
    Run "git commit -m `"$msg`"" "Commit"
} else {
    Write-Host "Нет изменений для коммита — пропускаем." -ForegroundColor Yellow
}

# Тег
if (git rev-parse "$Version" >$null 2>&1) {
    Write-Host "Тег $Version уже существует локально." -ForegroundColor Yellow
    if ((Ask "Удалить и пересоздать? [y/N]") -match '^y') {
        Run "git tag -d $Version" "Delete local tag"
        Run "git push origin :refs/tags/$Version" "Delete remote tag"
    } else {
        throw "Тег уже есть. Удали вручную или выбери другую версию."
    }
}
Run "git tag -a $Version -m `"Release $Version`"" "Create tag"
Run "git push origin main --tags" "Push + tags"

# ---------- GitHub Release ----------
if ($UseGh -or $HasToken) {
    Write-Host "`n=== GitHub Release ===" -ForegroundColor Cyan
    
    $ghArgs = @("release", "create", $Version, $ZipPath, "--repo", $Repo, "--title", "Bonderium $Version", "--notes", $Notes)
    if ($Draft)    { $ghArgs += "--draft" }
    if ($Prerelease) { $ghArgs += "--prerelease" }
    
    if ($UseGh) {
        Run "gh $($ghArgs -join ' ')" "Create release via gh"
    } else {
        # Fallback: GitHub REST API через Invoke-RestMethod
        $api = "https://api.github.com/repos/$Repo/releases"
        $body = @{
            tag_name = $Version
            name = "Bonderium $Version"
            body = $Notes
            draft = $Draft
            prerelease = $Prerelease
        } | ConvertTo-Json -Depth 3
        
        $headers = @{ Authorization = "token $($env:GH_TOKEN ?? $env:GITHUB_TOKEN)" }
        $rel = Invoke-RestMethod -Method Post -Uri $api -Headers $headers -Body $body -ContentType "application/json"
        $uploadUrl = $rel.upload_url -replace '\{.*$', ''
        $uploadUrl += "?name=$ZipName"
        
        $fileBytes = [IO.File]::ReadAllBytes($ZipPath)
        $upHeaders = $headers.Clone()
        $upHeaders["Content-Type"] = "application/zip"
        $upHeaders["Content-Length"] = $fileBytes.Length
        Invoke-RestMethod -Method Post -Uri $uploadUrl -Headers $upHeaders -Body $fileBytes
        Write-Host "✓ Release создан через API (id: $($rel.id))" -ForegroundColor Green
    }
} else {
    Write-Host "`n⚠ Пропуск создания GitHub Release (нет gh и нет токена)." -ForegroundColor Yellow
    Write-Host "  Тег $Version запушен. Release создай вручную на github.com/$Repo/releases/new?tag=$Version" -ForegroundColor Gray
}

Write-Host "`n=== Готово! ===" -ForegroundColor Cyan
Write-Host "Версия: $Version" -ForegroundColor Green
Write-Host "ZIP:    $ZipPath" -ForegroundColor Green
if ($UseGh -or $HasToken) {
    Write-Host "Release: https://github.com/$Repo/releases/tag/$Version" -ForegroundColor Green
}