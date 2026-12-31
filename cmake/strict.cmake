# Power of Ten rule 10 from the first build: every warning is an error. include() before targets,
# then p10_strict(<target>) on each of this repo's own targets (not SDK or vendor libraries).
# Add SDK and vendor include folders as SYSTEM, or their headers trip -Wundef and friends.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # tools/static_analysis.py reads build/*/compile_commands.json

function(p10_strict target)
    target_compile_options(${target} PRIVATE
        -Wall -Wextra -Werror -Wshadow -Wundef -Wdouble-promotion -Wformat=2
        -Wstrict-prototypes -Wmissing-prototypes -Wvla)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU") # host tests on a Mac use Apple Clang, which has none of these
        target_compile_options(${target} PRIVATE -fstack-usage -fcallgraph-info=su) # for tools/stack_depth.py
        # Rule 3: a heap call fails the link, not just tools/p10_check.py
        target_link_options(${target} PRIVATE -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free)
    endif()
endfunction()
