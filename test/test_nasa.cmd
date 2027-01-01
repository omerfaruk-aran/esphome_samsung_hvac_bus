@echo ""
@echo ==== TESTING NASA ====
@call "%~dp0%build_and_run.cmd" test/main_test_nasa.cpp
@if errorlevel 1 exit /b 1
@call "%~dp0%build_and_run.cmd" test/main_test_nasa_units.cpp
@exit /b %errorlevel%
