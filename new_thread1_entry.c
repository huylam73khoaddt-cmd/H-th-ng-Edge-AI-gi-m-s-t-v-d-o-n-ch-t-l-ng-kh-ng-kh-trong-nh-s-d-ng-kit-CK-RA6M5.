#include "new_thread1.h"
/* New Thread entry function */

/* pvParameters contains TaskHandle_t */
void new_thread1_entry(void *pvParameters)
{
    FSP_PARAMETER_NOT_USED (pvParameters);

    /* TODO: add your own code here */
    R_SCI_UART_Open(&g_uart3_ctrl, &g_uart3_cfg);
    char rx_msg[128];

    while (1)
    {
        // Nằm chờ dữ liệu từ Queue g_new_queue_uart3
                        if (xQueueReceive(g_new_queue_uart3, &rx_msg, portMAX_DELAY) == pdPASS)
                        {
                            // Có dữ liệu thì đem đi in ra UART
                            R_SCI_UART_Write(&g_uart3_ctrl, (uint8_t *)rx_msg, strlen(rx_msg));

                            // Delay 1 chút cho UART kịp đẩy tín hiệu điện ra chân TX
                            vTaskDelay(pdMS_TO_TICKS(10));
                        }

    }
}
