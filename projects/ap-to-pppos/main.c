#include "eh_agent.h"
#include "esp_err.h"

void ap_to_pppos_upstream_main(void);

void app_main(void)
{
    /* App-managed AP+STA Wi-Fi: do not call eh_manage_wifi();
     * ap_to_pppos reads saved credentials via eh_wifi_list(). */
    ESP_ERROR_CHECK(eh_agent_start());

    ap_to_pppos_upstream_main();
}
