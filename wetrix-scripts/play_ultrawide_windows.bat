@echo off
rem Play Aqua Aqua at 21:9 (ultrawide): the 3D shows more at the sides, HUD and menus keep their shape.
rem Sits next to play.bat (wetrix-scripts\play_windows.bat); WETRIX_ASPECT=16:9 or 16:10 work the same way.
setlocal
set WETRIX_ASPECT=21:9
call "%~dp0play.bat"
