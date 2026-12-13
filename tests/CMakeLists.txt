knit_fetch_doctest()

add_executable(knit_tests
    BindingTests.cpp
    DrawListTests.cpp
    EventTests.cpp
    FontTests.cpp
    ImageTests.cpp
    LayoutTests.cpp
    MarkupTests.cpp
    PaintTests.cpp
    StyleTests.cpp
    ScrollViewTests.cpp
    SplitViewTests.cpp
    VirtualListTests.cpp
    StyleSheetTests.cpp
    TreeViewTests.cpp
    WidgetTests.cpp)
target_link_libraries(knit_tests PRIVATE Knit::retained doctest::doctest)
target_compile_definitions(knit_tests PRIVATE KNIT_TEST_FONT_DIR="${KNIT_FONT_DIR}"
                                              KNIT_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
knit_target_options(knit_tests)
knit_add_tests(knit_tests) # and knit_tests_yoga: every test again with Yoga as the layout engine
if(TARGET knit_yoga)
    target_sources(knit_tests PRIVATE YogaLayoutTests.cpp)
endif()
