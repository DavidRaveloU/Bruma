add_library(bruma_warnings INTERFACE)

if (MSVC)
    target_compile_options(bruma_warnings INTERFACE
        /W4
        /permissive-
        /utf-8
        /EHsc
        /Zc:__cplusplus
    )
    # Warnings are errors in CI only, so local iteration stays fast.
    if (DEFINED ENV{CI})
        target_compile_options(bruma_warnings INTERFACE /WX)
    endif()
endif()
