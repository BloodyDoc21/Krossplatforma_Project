cmake_minimum_required(VERSION 3.21)
project(ExpenseTracker LANGUAGES CXX)

find_package(Qt6 6.3 REQUIRED COMPONENTS Core Gui Widgets Sql Network)
qt_standard_project_setup()

qt_add_executable(ExpenseTracker
    src/core/main.cpp
    src/core/console.cpp
    src/storage/expensetracker.cpp
    src/models/expensetracker.h
    src/models/expensemodel.cpp
    src/models/expensehistoryproxy.cpp
    src/models/expensehistoryproxy.h
    src/windows/expensewindow.cpp
    src/windows/expensewindow.h
    src/widgets/expensechart.cpp
    src/widgets/expensechart.h
    resources/resources.qrc
)

# Ранние версии лабораторной собираются без исходников из последующих тегов.
foreach(module IN ITEMS src/network/peersdialog src/api/ratesdialog
        src/storage/expensexml src/storage/expensediagnostics src/windows/expenseplatform)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${module}.cpp")
        target_sources(ExpenseTracker PRIVATE "${module}.cpp")
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${module}.h")
            target_sources(ExpenseTracker PRIVATE "${module}.h")
        endif()
    endif()
endforeach()

set_target_properties(ExpenseTracker PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO
    AUTORCC ON
)
target_include_directories(ExpenseTracker PRIVATE
    src/core src/models src/widgets src/windows src/storage src/network src/api
)
target_link_libraries(ExpenseTracker PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network
)

# Сохраняем консольную подсистему, чтобы --console работал в терминале Windows.
if(MSVC)
    target_compile_options(ExpenseTracker PRIVATE /W4 /utf-8)
else()
    target_compile_options(ExpenseTracker PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Путь соответствует структуре переносимой сборки из deploy/linux.sh.
    set_target_properties(ExpenseTracker PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
endif()

install(TARGETS ExpenseTracker RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
