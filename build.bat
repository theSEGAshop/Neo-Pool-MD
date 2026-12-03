@echo off
rem ---------------------------------------------------------------------------------------------------
rem  Neo-Pool MD - build from the real project folder (no N: drive needed).
rem
rem    build            build the ROM (out\rom.bin, padded to 3 MB) and copy it to the link page
rem    build clean      clean first, then build
rem
rem  SGDK's make can't cope with spaces in the folder's path ("theSEGAshop Projects", "Neo Pool MD"),
rem  so this runs it from the folder's short 8.3 name (no spaces). If the drive has short names turned
rem  off, it maps a spare drive letter for the build and removes it again afterwards.
rem
rem  After a good build the ROM is padded to 3 MB (tools\neopool_pad_rom.py: the flash cart keeps the
rem  game's saves working at that size; needs Python) and copied to:
rem    adapter\web\neopool.bin                (the repository's copy)
rem    ..\Neo-Pool-MD-Link\neopool.bin        (the folder the local web server runs from)
rem  together with the link page (as index.html) and npl_items.js.
rem ---------------------------------------------------------------------------------------------------
setlocal EnableDelayedExpansion
if not defined GDK set "GDK=C:\sgdk"
if not exist "%GDK%\makefile.gen" (echo SGDK not found at %GDK%. Set GDK first, e.g.  set GDK=C:\sgdk & exit /b 1)
set "PATH=%GDK%\bin;%PATH%"

set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
set "LINK=%HERE%\..\Neo-Pool-MD-Link"
set "DRIVE="

for %%I in ("%HERE%") do set "SHORT=%%~sI"
if not "!SHORT: =!"=="!SHORT!" (
    rem no short names on this drive: borrow a free drive letter for the build
    for %%L in (Z Y X W V U T S R Q P O) do if not defined DRIVE if not exist %%L:\ set "DRIVE=%%L:"
    if not defined DRIVE (echo No free drive letter to build from. & exit /b 1)
    subst !DRIVE! "%HERE%" || exit /b 1
    set "SHORT=!DRIVE!\"
)

pushd "%SHORT%"
if /i "%~1"=="clean" "%GDK%\bin\make" -f "%GDK%\makefile.gen" clean
"%GDK%\bin\make" -f "%GDK%\makefile.gen" release
set "ERR=%ERRORLEVEL%"
popd
if defined DRIVE subst %DRIVE% /d

if not "%ERR%"=="0" (echo. & echo BUILD FAILED & exit /b %ERR%)
if not exist "%HERE%\out\rom.bin" (echo. & echo BUILD FAILED: no out\rom.bin & exit /b 1)

rem pad out\rom.bin itself to 3 MB (there's no unpadded copy): stops the build if Python is missing or the ROM is over 3 MB
set "PY="
where py >nul 2>nul && set "PY=py -3"
if not defined PY where python >nul 2>nul && set "PY=python"
if not defined PY (echo. & echo BUILD STOPPED: Python is needed to pad the ROM to 3 MB. Get it from https://www.python.org/downloads/ & exit /b 1)
%PY% "%HERE%\tools\neopool_pad_rom.py" "%HERE%\out\rom.bin" --in-place
if errorlevel 1 (echo. & echo BUILD FAILED: the ROM couldn't be padded to 3 MB ^(see above^) & exit /b 1)

copy /Y "%HERE%\out\rom.bin" "%HERE%\adapter\web\neopool.bin" >nul
if exist "%LINK%\" (
    copy /Y "%HERE%\out\rom.bin"                   "%LINK%\neopool.bin"  >nul
    copy /Y "%HERE%\adapter\web\neopool_link.html" "%LINK%\index.html"   >nul
    copy /Y "%HERE%\adapter\web\npl_items.js"      "%LINK%\npl_items.js" >nul
    echo. & echo Built out\rom.bin ^(3 MB^) - copied to adapter\web and Neo-Pool-MD-Link.
) else (
    echo. & echo Built out\rom.bin ^(3 MB^) - copied to adapter\web ^(no Neo-Pool-MD-Link folder next to this one^).
)
endlocal
