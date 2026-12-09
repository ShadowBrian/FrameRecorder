@echo off
setlocal

set PLINK="C:\Program Files\PuTTY\plink.exe"
set PSCP="C:\Program Files\PuTTY\pscp.exe"
set HOST=steamos@frame
set PW=a
set HOSTKEY=SHA256:ohiGYJPKvgJxk8rdU7/UXKj7N+qAcYvkXBqJ3BRxt4g
set REMOTE_DIR=/home/steamos/FrameRecorder

echo.
echo =========================================
echo  FrameRecorder -- Deploy ^& Build
echo =========================================
echo.

:: ── Sync source + assets ──────────────────────────────────────────────────────
echo [1/5] Syncing files to %HOST%...
%PSCP% -pw %PW% -hostkey %HOSTKEY% -r "%~dp0src"                 %HOST%:%REMOTE_DIR%/     >nul
%PSCP% -pw %PW% -hostkey %HOSTKEY%    "%~dp0CMakeLists.txt"       %HOST%:%REMOTE_DIR%/     >nul
%PSCP% -pw %PW% -hostkey %HOSTKEY%    "%~dp0run.sh"               %HOST%:%REMOTE_DIR%/     >nul
%PSCP% -pw %PW% -hostkey %HOSTKEY%    "%~dp0frame_recorder.svg"   %HOST%:%REMOTE_DIR%/     >nul
%PSCP% -pw %PW% -hostkey %HOSTKEY%    "%~dp0frame_recorder.desktop" %HOST%:%REMOTE_DIR%/   >nul
if %errorlevel% neq 0 (
    echo ERROR: Failed to sync files. Is the device on the network?
    pause
    exit /b 1
)
echo        Done.

:: ── Fix line endings ─────────────────────────────────────────────────────────
echo [2/5] Normalizing line endings...
%PLINK% -ssh -pw %PW% -hostkey %HOSTKEY% %HOST% ^
    "tr -d '\r' < %REMOTE_DIR%/run.sh > /tmp/run_fix && cat /tmp/run_fix > %REMOTE_DIR%/run.sh && chmod +x %REMOTE_DIR%/run.sh && tr -d '\r' < %REMOTE_DIR%/frame_recorder.desktop > /tmp/dtop_fix && cat /tmp/dtop_fix > %REMOTE_DIR%/frame_recorder.desktop"
if %errorlevel% neq 0 (
    echo WARNING: Line ending normalization failed, but continuing...
)
echo        Done.

:: ── Build on device (includes parakeet.cpp via FetchContent) ─────────────────
echo [3/5] Building on device (includes parakeet.cpp + ggml)...
echo.
%PLINK% -ssh -pw %PW% -hostkey %HOSTKEY% %HOST% ^
    "cd %REMOTE_DIR% && cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DGGML_NATIVE=OFF -DGGML_LLAMAFILE=OFF -Wno-dev 2>&1 && cmake --build build -j$(nproc) 2>&1"
if %errorlevel% neq 0 (
    echo.
    echo ERROR: Build failed. See output above.
    pause
    exit /b 1
)

:: ── Download parakeet model (small 120M streaming model) ─────────────────────
echo.
echo [4/5] Downloading Parakeet ASR model for live captions...
%PLINK% -ssh -pw %PW% -hostkey %HOSTKEY% %HOST% ^
    "mkdir -p %REMOTE_DIR%/models && if [ ! -f %REMOTE_DIR%/models/parakeet-120m-f16.gguf ]; then curl -L --fail https://huggingface.co/nvidia/parakeet-ctc-120m/resolve/main/realtime_eou_120m-v1-f16.gguf -o %REMOTE_DIR%/models/parakeet-120m-f16.gguf && echo 'Model downloaded.'; else echo 'Model already present.'; fi"
if %errorlevel% neq 0 (
    echo WARNING: Model download failed. Captions won't work until model is available.
)
echo        Done.

:: ── Install .desktop entry ────────────────────────────────────────────────────
echo.
echo [5/5] Installing desktop entry...
%PLINK% -ssh -pw %PW% -hostkey %HOSTKEY% %HOST% ^
    "tr -d '\r' < %REMOTE_DIR%/frame_recorder.desktop > /tmp/dtop && cat /tmp/dtop > %REMOTE_DIR%/frame_recorder.desktop && mkdir -p ~/.local/share/applications && cp %REMOTE_DIR%/frame_recorder.desktop ~/.local/share/applications/ && chmod +x ~/.local/share/applications/frame_recorder.desktop && update-desktop-database ~/.local/share/applications/ 2>/dev/null; kbuildsycoca6 --noincremental 2>/dev/null || kbuildsycoca5 --noincremental 2>/dev/null || true"
echo        Done.

echo.
echo =========================================
echo  Build successful!
echo  Launch from the KDE app launcher, or:
echo  ssh %HOST% "cd %REMOTE_DIR% ^&^& ./run.sh"
echo =========================================
echo.
pause
