# Yoga (https://github.com/facebook/yoga) for Knit::yoga: an installed Yoga if found, otherwise
# fetched and built statically. Only Yoga's core library is built (not its tests). Sets
# KNIT_YOGA_TARGET to the target to link and KNIT_YOGA_IMPORTED to whether it is installed
# (only then can Knit::yoga be part of Knit's installed package).
include_guard(GLOBAL)

macro(knit_find_yoga)
    if(NOT TARGET yogacore AND NOT TARGET yoga::yogacore)
        find_package(yoga CONFIG QUIET)
    endif()
    if(TARGET yoga::yogacore)
        set(KNIT_YOGA_TARGET yoga::yogacore)
        set(KNIT_YOGA_IMPORTED ON)
    else()
        if(NOT TARGET yogacore)
            include(FetchContent)
            FetchContent_Declare(yoga
                GIT_REPOSITORY https://github.com/facebook/yoga.git
                GIT_TAG v3.2.2
                GIT_SHALLOW TRUE
                SOURCE_SUBDIR yoga
                SYSTEM)
            FetchContent_MakeAvailable(yoga)
        endif()
        set(KNIT_YOGA_TARGET yogacore)
        set(KNIT_YOGA_IMPORTED OFF)
    endif()
endmacro()
