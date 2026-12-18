cmake_minimum_required(VERSION 3.21)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(ExpenseTrackerTests LANGUAGES CXX)
    enable_testing()
endif()

find_package(Qt6 6.3 REQUIRED COMPONENTS Core Sql Widgets Network Test)

add_library(expense_test_core STATIC
    ../src/storage/expensetracker.cpp
    ../src/models/expensetracker.h
    ../src/models/expensemodel.cpp
    ../src/storage/expensexml.cpp
    ../src/storage/expensediagnostics.cpp
)
target_link_libraries(expense_test_core PUBLIC Qt6::Core Qt6::Sql)
target_include_directories(expense_test_core PUBLIC
    ../src/models ../src/storage ../src/api
)

add_executable(expense_tracker_tests expense_tracker_tests.cpp)
target_link_libraries(expense_tracker_tests PRIVATE expense_test_core Qt6::Test)
add_test(NAME expense_tracker_core COMMAND expense_tracker_tests)

add_executable(expense_rate_cache_tests expense_rate_cache_tests.cpp ../src/api/ratesdialog.cpp)
target_link_libraries(expense_rate_cache_tests PRIVATE
    expense_test_core Qt6::Test Qt6::Widgets Qt6::Network
)
add_test(NAME expense_rate_cache COMMAND expense_rate_cache_tests)
set_tests_properties(expense_rate_cache PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(expense_history_sort_tests expense_history_sort_tests.cpp
    ../src/models/expensehistoryproxy.cpp)
target_link_libraries(expense_history_sort_tests PRIVATE expense_test_core Qt6::Test)
add_test(NAME expense_history_sort COMMAND expense_history_sort_tests)

foreach(target IN ITEMS expense_test_core expense_tracker_tests expense_rate_cache_tests expense_history_sort_tests)
    set_target_properties(${target} PROPERTIES
        AUTOMOC ON CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO
    )
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endforeach()

set_tests_properties(expense_tracker_core expense_rate_cache expense_history_sort PROPERTIES TIMEOUT 30)
