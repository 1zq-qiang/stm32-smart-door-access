#include "esp_uart.h"
#include <string.h>

#define UART2_RX_SIZE   1024U

static volatile uint8_t s_rx_buffer[UART2_RX_SIZE];
static volatile uint16_t s_rx_head = 0U;
static volatile uint16_t s_rx_tail = 0U;

void UART2_Init(void)
{
    GPIO_InitTypeDef gpio;
    USART_InitTypeDef usart;
    NVIC_InitTypeDef nvic;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART3, ENABLE);

    /* PB10: USART3_TX -> ESP RX, PB11: USART3_RX <- ESP TX. */
    gpio.GPIO_Pin = GPIO_Pin_10;
    gpio.GPIO_Mode = GPIO_Mode_AF_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &gpio);

    gpio.GPIO_Pin = GPIO_Pin_11;
    gpio.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOB, &gpio);

    usart.USART_BaudRate = 115200U;
    usart.USART_WordLength = USART_WordLength_8b;
    usart.USART_StopBits = USART_StopBits_1;
    usart.USART_Parity = USART_Parity_No;
    usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    usart.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART3, &usart);

    USART_ITConfig(USART3, USART_IT_RXNE, ENABLE);
    USART_Cmd(USART3, ENABLE);

    nvic.NVIC_IRQChannel = USART3_IRQn;
    nvic.NVIC_IRQChannelPreemptionPriority = 1U;
    nvic.NVIC_IRQChannelSubPriority = 0U;
    nvic.NVIC_IRQChannelCmd = ENABLE;
    NVIC_Init(&nvic);

    s_rx_head = 0U;
    s_rx_tail = 0U;
}

void UART2_Flush(void)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    s_rx_tail = s_rx_head;
    __set_PRIMASK(primask);
}

uint8_t UART2_ReadByte(uint8_t *value)
{
    if ((value == 0) || (s_rx_tail == s_rx_head))
    {
        return 0U;
    }

    *value = s_rx_buffer[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) % UART2_RX_SIZE);
    return 1U;
}

uint16_t UART2_Available(void)
{
    uint16_t head = s_rx_head;
    uint16_t tail = s_rx_tail;

    if (head >= tail)
    {
        return (uint16_t)(head - tail);
    }
    return (uint16_t)(UART2_RX_SIZE - tail + head);
}

void UART2_SendByte(uint8_t value)
{
    while (USART_GetFlagStatus(USART3, USART_FLAG_TXE) == RESET)
    {
    }
    USART_SendData(USART3, (uint16_t)value);
}

void UART2_SendBuf(const uint8_t *data, uint16_t length)
{
    uint16_t i;

    if (data == 0)
    {
        return;
    }

    for (i = 0U; i < length; i++)
    {
        UART2_SendByte(data[i]);
    }
}

void UART2_SendString(const char *text)
{
    if (text == 0)
    {
        return;
    }

    while (*text != '\0')
    {
        UART2_SendByte((uint8_t)(*text));
        text++;
    }
}

void USART3_IRQHandler(void)
{
    uint16_t next;

    if (USART_GetITStatus(USART3, USART_IT_RXNE) != RESET)
    {
        uint8_t value = (uint8_t)USART_ReceiveData(USART3);
        next = (uint16_t)((s_rx_head + 1U) % UART2_RX_SIZE);

        if (next != s_rx_tail)
        {
            s_rx_buffer[s_rx_head] = value;
            s_rx_head = next;
        }
    }
}
