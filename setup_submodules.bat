@echo off
cd /d "%~dp0" || exit /b 1
rmdir /s /q thirdparty\fftw3
git clone https://gitlab.com/chwick/fftw3-qmake.git thirdparty/fftw3

rmdir /s /q thirdparty\libuv\libuv
git clone https://github.com/libuv/libuv.git thirdparty/libuv/libuv

rmdir /s /q thirdparty\qwt-lib
git clone https://gitlab.com/chwick/qwt-lib.git thirdparty/qwt-lib

rmdir /s /q thirdparty\tp3log
git clone https://gitlab.com/tp3/tp3log.git thirdparty/tp3log
