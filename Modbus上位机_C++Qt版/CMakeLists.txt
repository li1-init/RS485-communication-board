cmake_minimum_required(VERSION 3.21)

project(ModbusMonitorCpp VERSION 1.0.1 LANGUAGES CXX)

# Qt 6's moc cannot emit generated files under non-ASCII object paths on
# Windows. Keep artifacts in a stable ASCII location while allowing the
# checked-out project itself to stay on a localized Desktop.
file(TO_CMAKE_PATH "${CMAKE_BINARY_DIR}" _ascii_build_check)
if(NOT _ascii_build_check MATCHES "^[A-Za-z]:/[A-Za-z0-9_./ -]+$")
    message(FATAL_ERROR
        "Use an ASCII build directory, for example: "
        "cmake -S . -B C:/build/ModbusMonitorCpp")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core Gui Widgets Sql Test Concurrent)
find_package(Qt6 6.5 OPTIONAL_COMPONENTS SerialPort)

qt_standard_project_setup()

set(MODBUS_CORE_SOURCES
    src/core/settings.cpp
    src/core/settings.h
    src/core/modbusrtu.cpp
    src/core/modbusrtu.h
    src/core/serialchannel.cpp
    src/core/serialchannel.h
    src/core/monitorcontroller.cpp
    src/core/monitorcontroller.h
    src/core/ruleengine.cpp
    src/core/ruleengine.h
    src/core/storage.cpp
    src/core/storage.h
    src/core/storageworker.cpp
    src/core/storageworker.h
)

add_library(modbus_core STATIC ${MODBUS_CORE_SOURCES})
target_include_directories(modbus_core PUBLIC src)
target_link_libraries(modbus_core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Sql
)
if(TARGET Qt6::SerialPort)
    target_link_libraries(modbus_core PUBLIC Qt6::SerialPort)
    target_compile_definitions(modbus_core PUBLIC MODBUS_HAS_QT_SERIALPORT)
endif()
target_compile_definitions(modbus_core PUBLIC QT_NO_CAST_FROM_ASCII)

if(MSVC)
    set(MODBUS_WARNING_FLAGS /W4)
else()
    set(MODBUS_WARNING_FLAGS -Wall -Wextra)
    # GCC 13 在 -O2/-O3 下会对 Qt 容器 QList(std::initializer_list) 内部的 memcpy
    # 误报 -Wmaybe-uninitialized（qarraydataops.h:51，由 Settings 的
    # reconnectDelaysMs{2000,5000,10000} 触发，即使代码本身完全正确）。
    # 实测本工程每个 .cpp 单独以 -O3 -Wall -Wextra 编译均无任何告警，
    # 确认是 Qt 头文件内部的误报；这里只关掉这个启发式版本，
    # -Wall 内置的 -Wuninitialized 仍然生效。
    # 注意：升级 Qt 或 GCC 之后请临时去掉这一行重测一次，确认误报是否已消失。
    set(MODBUS_WARNING_FLAGS ${MODBUS_WARNING_FLAGS} -Wno-maybe-uninitialized)
endif()
target_compile_options(modbus_core PRIVATE ${MODBUS_WARNING_FLAGS})

qt_add_executable(ModbusMonitor
    src/main.cpp
    src/ui/mainwindow.cpp
    src/ui/mainwindow.h
    src/ui/monitorpage.cpp
    src/ui/monitorpage.h
    src/ui/rulespage.cpp
    src/ui/rulespage.h
    src/ui/recordspage.cpp
    src/ui/recordspage.h
    src/ui/settingspage.cpp
    src/ui/settingspage.h
    src/ui/widgets.cpp
    src/ui/widgets.h
    resources/resources.qrc
)

# app.manifest 由 version.rc 以 RT_MANIFEST 方式嵌入（MSVC 也不会重复嵌入），
# 这里只需要把 resources 加入资源编译器的搜索路径。
target_include_directories(ModbusMonitor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)
target_compile_options(ModbusMonitor PRIVATE ${MODBUS_WARNING_FLAGS})

target_link_libraries(ModbusMonitor PRIVATE modbus_core)
target_link_libraries(ModbusMonitor PRIVATE Qt6::Concurrent)
target_compile_definitions(ModbusMonitor PRIVATE MODBUS_VERSION="${PROJECT_VERSION}")

if(WIN32)
    target_sources(ModbusMonitor PRIVATE resources/version.rc)
endif()

if(WIN32)
    set_target_properties(ModbusMonitor PROPERTIES WIN32_EXECUTABLE TRUE)
elseif(APPLE)
    set_target_properties(ModbusMonitor PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_GUI_IDENTIFIER com.example.modbusmonitor
    )
endif()

enable_testing()

qt_add_executable(modbus_core_tests
    tests/core_tests.cpp
)
target_link_libraries(modbus_core_tests PRIVATE
    modbus_core Qt6::Test Qt6::Concurrent)
target_compile_options(modbus_core_tests PRIVATE ${MODBUS_WARNING_FLAGS})
add_test(NAME modbus_core_tests COMMAND modbus_core_tests)
if(WIN32)
    set_tests_properties(modbus_core_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

include(cmake/DeployQt.cmake)
