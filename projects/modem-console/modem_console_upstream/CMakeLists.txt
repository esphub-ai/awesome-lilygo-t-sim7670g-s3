if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    include("${CMAKE_CURRENT_LIST_DIR}/fetch.cmake")
endif()

idf_component_register(
    SRCS ${modem_console_sources}
    INCLUDE_DIRS ${modem_console_include_dirs}
    REQUIRES espressif__esp_modem console esp_http_client lwip nvs_flash driver esp_netif esp_event eh_agent
)
