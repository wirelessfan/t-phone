@echo off
setlocal

set QEMU=D:\bw\qemu-riscv-ext\build-arm\qemu-system-arm.exe
set FW=%~dp0..\build\evbv1p3_mod-t4modv4\application\u560_p1.elf
if not exist "%FW%" (
    set FW=%~dp0..\build\evbv1p3_mod\application\u560_p1.elf
)
set PATH=%PATH%;C:\msys64\ucrt64\bin

if not exist "%QEMU%" (
    echo [err] qemu-system-arm.exe not found: %QEMU%
    exit /b 1
)
if not exist "%FW%" (
    echo [err] firmware ELF not found: %FW%
    exit /b 1
)

echo [tphone] Launching Python virtual panel on 127.0.0.1:5560 ...
start "U560 T-Phone Virtual Panel" python "%~dp0qemu_fwp_panel.py" --host 127.0.0.1 --port 5560

echo [tphone] Launching QEMU u560-t4 with %FW% ...
"%QEMU%" -M u560-t4 -accel tcg,thread=single -m 32M -kernel "%FW%" ^
    -global u560-ipc.cp-present=on ^
    -chardev socket,id=fwp,host=127.0.0.1,port=5560,server=on,wait=off,nodelay=on ^
    -global u560-fwp-panel.chardev=fwp ^
    -nographic -serial mon:stdio %*

endlocal
