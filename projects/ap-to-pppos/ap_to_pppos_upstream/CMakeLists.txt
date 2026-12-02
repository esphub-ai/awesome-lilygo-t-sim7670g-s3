if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    include("${CMAKE_CURRENT_LIST_DIR}/fetch.cmake")
endif()

idf_component_register(
    SRCS ${ap_to_pppos_sources}
    INCLUDE_DIRS ${ap_to_pppos_include_dirs}
    REQUIRES espressif__esp_modem esp_wifi esp_netif esp_event nvs_flash lwip driver eh_agent
)
target_compile_options(${COMPONENT_LIB} PRIVATE "-Wno-strict-prototypes")
