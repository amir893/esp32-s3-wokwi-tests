idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES driver esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Werror)
