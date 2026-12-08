idf_component_register(SRCS "light.c" "line.c"
                       INCLUDE_DIRS "."
                       REQUIRES driver esp_timer esp_wifi efuse json log)
# build.sh --bench-line: the JSON line on UART0, the USB serial of a bench board, to be tried from a Mac.
if(DEFINED ENV{COFFEE_LINE_BENCH})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE COFFEE_LINE_BENCH)
endif()
