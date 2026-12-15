@echo off
rem Usage: build_x64.bat <builddir>
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
set CM=%USERPROFILE%\AppData\Local\Programs\Python\Python312\Lib\site-packages\cmake\data\bin\cmake.exe
set VP=C:/2026_projects/zandronum_multitagging/deps/vcpkg/installed/x64-windows-static
set SRC=C:\2026_projects\zandronum_multitagging\rob_zand_vehicleview
if not exist "%SRC%\%1\build.ninja" "%CM%" -S "%SRC%" -B "%SRC%\%1" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MAKE_PROGRAM=%USERPROFILE%/AppData/Local/Programs/Python/Python312/Scripts/ninja.exe "-DFMOD_INCLUDE_DIR=C:/Program Files (x86)/FMOD SoundSystem/FMOD Programmers API Windows/api/inc" "-DFMOD_LIBRARY=C:/Program Files (x86)/FMOD SoundSystem/FMOD Programmers API Windows/api/lib/fmodex64_vc.lib" -DOPENSSL_ROOT_DIR=%VP% -DOPENSSL_INCLUDE_DIR=%VP%/include -DLIB_EAY_RELEASE=%VP%/lib/libcrypto.lib -DSSL_EAY_RELEASE=%VP%/lib/libssl.lib -DOPUS_INCLUDE_DIR=%VP%/include/opus -DOPUS_LIBRARIES=%VP%/lib/opus.lib -DOPUS_LIBRARY=%VP%/lib/opus.lib -DZSTD_INCLUDE_DIR=%VP%/include -DZSTD_LIBRARY=%VP%/lib/zstd.lib || exit /b 1
"%CM%" --build "%SRC%\%1" --target zdoom pk3 skulltag_actors_pk3 || exit /b 1
