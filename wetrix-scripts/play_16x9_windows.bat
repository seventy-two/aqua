@echo off
rem Play Aqua Aqua at 16:9 (a 4K or 1080p TV): the 3D shows more at the sides, HUD and menus keep their shape.
rem Sits next to play.bat (wetrix-scripts\play_windows.bat) as play-16x9.bat.
setlocal
set WETRIX_ASPECT=16:9
call "%~dp0play.bat"
