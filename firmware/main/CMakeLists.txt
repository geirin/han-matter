idf_component_register(SRCS "app_main.cpp" "diag_faults.cpp" "han_parser.cpp" "han_uart.cpp" "meter_endpoints.cpp" "net_tools.cpp"
                       PRIV_INCLUDE_DIRS "." "${ESP_MATTER_PATH}/examples/common/utils")

target_compile_options(${COMPONENT_LIB} PRIVATE "-DCHIP_HAVE_CONFIG_H")
