knit_fetch_doctest()

add_executable(knit_tests
    main.cpp
    BindingTests.cpp
    DrawListTests.cpp
    EventTests.cpp
    FontTests.cpp
    LayoutTests.cpp
    MarkupTests.cpp
    PaintTests.cpp
    StyleTests.cpp
    ScrollViewTests.cpp
    StyleSheetTests.cpp
    WidgetTests.cpp)
target_link_libraries(knit_tests PRIVATE Knit::retained doctest::doctest)
target_compile_definitions(knit_tests PRIVATE KNIT_TEST_FONT_DIR="${KNIT_FONT_DIR}")
knit_target_options(knit_tests)
add_test(NAME knit_tests COMMAND knit_tests)
