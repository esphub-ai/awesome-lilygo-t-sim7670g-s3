idf_component_register(
    SRCS "dashboard_core.c" "dashboard_ui.c" "dashboard_app.c"
    INCLUDE_DIRS "include"
    REQUIRES eh_agent driver esp_http_server esp_adc esp_wifi esp_netif esp_timer esp_hw_support
)
