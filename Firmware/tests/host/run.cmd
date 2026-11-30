@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat" >nul
if not "%errorlevel%"=="0" exit /b 1
pushd "%~dp0\..\.."
set "host_flags=/nologo /EHsc /std:c++20 /utf-8"
if /I "%~1"=="--asan" set "host_flags=%host_flags% /fsanitize=address /Zi"
set "host_includes=/Itests\host\control_stubs /Itests\host\stubs /Icomponents\meter_panda /Icomponents\leak_guard /Icomponents\valve_3point /Icomponents\ha_mqtt"
call :build ota_test tests\host\ota_test.cpp
if errorlevel 1 goto failed
call :build mqtt_test tests\host\mqtt_test.cpp
if errorlevel 1 goto failed
call :build mqtt_teardown_test tests\host\mqtt_teardown_test.cpp
if errorlevel 1 goto failed
call :build mqtt_identity_test tests\host\mqtt_identity_test.cpp
if errorlevel 1 goto failed
call :build valve_test tests\host\valve_test.cpp
if errorlevel 1 goto failed
call :build valve_feedback_test tests\host\valve_feedback_test.cpp
if errorlevel 1 goto failed
call :build valve_exercise_test tests\host\valve_exercise_test.cpp
if errorlevel 1 goto failed
call :build valve_concurrency_test tests\host\valve_concurrency_test.cpp
if errorlevel 1 goto failed
call :build control_regression_test tests\host\control_regression_test.cpp components\leak_guard\leak_guard.cpp
if errorlevel 1 goto failed
call :build app_interlock_test tests\host\app_interlock_test.cpp components\leak_guard\leak_guard.cpp components\valve_3point\valve_3point.cpp
if errorlevel 1 goto failed
call :build app_command_queue_test tests\host\app_command_queue_test.cpp components\leak_guard\leak_guard.cpp components\valve_3point\valve_3point.cpp
if errorlevel 1 goto failed
call :build parser_fuzz_test tests\host\parser_fuzz_test.cpp
if errorlevel 1 goto failed
call :build provisioning_input_test tests\host\provisioning_input_test.cpp
if errorlevel 1 goto failed
set "host_includes=/Itests\host\provisioning_stubs /Itests\host\config_stubs /Icomponents\config_store"
call :build provisioning_handler_test tests\host\provisioning_handler_test.cpp components\config_store\config_store.cpp
if errorlevel 1 goto failed
set "host_includes=/Itests\host\config_stubs"
call :build config_store_test tests\host\config_store_test.cpp
if errorlevel 1 goto failed
set "host_includes=/Itests\host\raii_stubs"
call :build raii_lifecycle_test tests\host\raii_lifecycle_test.cpp
if errorlevel 1 goto failed
set "host_includes=/Itests\host\wifi_stubs"
call :build wifi_lifecycle_test tests\host\wifi_lifecycle_test.cpp
if errorlevel 1 goto failed
pushd build\host-tests
for %%T in (ota_test mqtt_test mqtt_teardown_test mqtt_identity_test valve_test valve_feedback_test valve_exercise_test valve_concurrency_test control_regression_test app_interlock_test app_command_queue_test parser_fuzz_test provisioning_input_test provisioning_handler_test config_store_test raii_lifecycle_test wifi_lifecycle_test) do (
    .\%%T.exe
    if errorlevel 1 goto test_failed
    if errorlevel -2147483648 if not errorlevel 0 goto test_failed
)
popd
python tests\host\check_discovery.py
if not "%errorlevel%"=="0" goto failed
python tests\host\check_mqtt_identity.py
if not "%errorlevel%"=="0" goto failed
popd
exit /b 0

:build
if not exist build\host-tests\%~1 mkdir build\host-tests\%~1
cl %host_flags% %host_includes% %2 %3 %4 /Febuild\host-tests\%~1.exe /Fobuild\host-tests\%~1/ /Fdbuild\host-tests\%~1/
exit /b %errorlevel%

:test_failed
popd
:failed
popd
exit /b 1
