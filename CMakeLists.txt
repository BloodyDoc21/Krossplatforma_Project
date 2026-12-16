cmake_minimum_required(VERSION 3.21)
project(ExpenseTracker LANGUAGES CXX)

find_package(Qt6 6.3 REQUIRED COMPONENTS Core Gui Widgets Sql Network)
qt_standard_project_setup()

qt_add_executable(ExpenseTracker
    main.cpp
    console.cpp
    expensetracker.cpp
    expensetracker.h
    expensemodel.cpp
    expensewindow.cpp
    expensewindow.h
    expensechart.cpp
    expensechart.h
    assets.qrc
)

# A checkout of an earlier lab builds without source files from later tags.
foreach(module IN ITEMS peersdialog ratesdialog expensexml expensediagnostics expenseplatform)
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
target_link_libraries(ExpenseTracker PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network
)

# Keep the console subsystem so that --console works in a Windows terminal.
if(MSVC)
    target_compile_options(ExpenseTracker PRIVATE /W4 /utf-8)
else()
    target_compile_options(ExpenseTracker PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Match the relocatable layout from deploy/linux.sh.
    set_target_properties(ExpenseTracker PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
endif()

install(TARGETS ExpenseTracker RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
