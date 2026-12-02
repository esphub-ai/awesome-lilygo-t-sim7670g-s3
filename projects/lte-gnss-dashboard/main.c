#include "eh_agent.h"
#include "esp_err.h"

void lte_gnss_dashboard_start(void);

void app_main(void)
{
    ESP_ERROR_CHECK(eh_agent_start());
    ESP_ERROR_CHECK(eh_manage_wifi());

    lte_gnss_dashboard_start();
}
