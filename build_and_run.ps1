# Сборка и запуск лабораторной:  .\build_and_run.ps1 lab1   (или lab2, lab3, lab4)
# Использует MinGW (WinLibs), CMake и Vulkan SDK, установленные через winget.
param([Parameter(Mandatory = $true)][ValidateSet("lab1", "lab2", "lab3", "lab4")][string]$Lab)

$ErrorActionPreference = "Stop"

# Компилятор MinGW (WinLibs) ставится winget'ом в папку пакетов — добавляем в PATH
$mingw = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -Filter "BrechtSanders.WinLibs*" |
         Select-Object -First 1
if ($mingw) { $env:PATH = "$($mingw.FullName)\mingw64\bin;" + $env:PATH }
$env:PATH = "C:\Program Files\CMake\bin;" + $env:PATH

# Vulkan SDK (нужен glslc для компиляции шейдеров)
if (-not $env:VULKAN_SDK) {
    $sdk = Get-ChildItem "C:\VulkanSDK" -Directory | Sort-Object Name -Descending | Select-Object -First 1
    $env:VULKAN_SDK = $sdk.FullName
}
$env:PATH = "$env:VULKAN_SDK\Bin;" + $env:PATH

$root = Join-Path $PSScriptRoot $Lab
Push-Location $root
try {
    # Зависимости (GLFW, ImGui, VMA, vk-bootstrap) скачиваются один раз в общую папку
    $deps = Join-Path $PSScriptRoot "_deps"
    if (-not (Test-Path "build\build.ninja")) {
        cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug "-DFETCHCONTENT_BASE_DIR=$deps"
    }
    cmake --build build --parallel
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }

    # Запускаем из корня лабы: шейдеры и текстуры грузятся по относительным путям
    & ".\build\vulkan-starter-app.exe"
}
finally {
    Pop-Location
}
