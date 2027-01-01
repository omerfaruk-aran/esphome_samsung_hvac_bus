@g++ -std=c++17 -include cstdint "%~1" components/samsung_ac/protocol.cpp components/samsung_ac/protocol_nasa.cpp components/samsung_ac/nasa_diagnostics.cpp components/samsung_ac/protocol_non_nasa.cpp components/samsung_ac/external_room_temperature.cpp components/samsung_ac/util.cpp components/samsung_ac/debug_mqtt.cpp components/samsung_ac/log.cpp -Itest -o test.exe
@if errorlevel 1 exit /b 1
@test.exe
@exit /b %errorlevel%
