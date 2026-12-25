#ifndef __ESP8266_CONFIG_H
#define __ESP8266_CONFIG_H

#include "stm32f10x.h"

/*
 * ============================================================================
 * ESP8266 / ThingsCloud WiFi 模块 —— 唯一需要按新项目修改的配置文件
 * ============================================================================
 *
 * 配套固件：自定义 "ESP-12F-TC-AT" v1.0.4
 *           （源码 Z:/8266/esp8266_mqtt_at_src，手册 AT指令手册.md）
 * 配套驱动：esp8266.c / esp8266.h + esp_uart.c / esp_uart.h（USART3, 115200 8N1）
 *
 * 移植到新项目时，只需要检查/修改本文件的 3 处：
 *   1) ESP_RST_PORT / ESP_RST_PIN  —— ESP8266 复位脚接到 STM32 哪个 GPIO
 *   2) WIFI_SSID / WIFI_PASSWORD   —— WiFi 凭据（或留空用 ESP 固件里存的）
 *   3) IOT_UPLOAD_MS               —— 属性上报周期（>= 10000，防 403 限流）
 *
 * 硬件连接（门锁工程实际用 USART3，PB10/PB11）：
 *   STM32 PB10 (USART3_TX) -> ESP RX
 *   STM32 PB11 (USART3_RX) <- ESP TX
 *   STM32 GPIO(下方配置)   -> ESP RST（也可不接，见 README）
 *   STM32 GND             <-> ESP GND（必须共地）
 *   ESP VCC 需独立 3.3V，峰值电流 >= 300mA，不要用 STM32 板载 LDO 直接带。
 * ============================================================================
 */

/* -------------------------------------------------------------------------- */
/* 1. ESP8266 复位引脚                                                          */
/* -------------------------------------------------------------------------- */
/* 门锁工程：PB1（PB0 也空，但 PB1 离 USART3 的 PB10/PB11 远，走线方便）。
 * 接线：STM32 PB1 -> ESP RST；不接也能工作（见 README），但异常时无法硬复位。 */
#define ESP_RST_PORT                   GPIOB
#define ESP_RST_PIN                    GPIO_Pin_1

/* -------------------------------------------------------------------------- */
/* 2. WiFi 凭据                                                                 */
/* -------------------------------------------------------------------------- */
/* 自定义固件把 WiFi 存在 ESP 自己的 NVS 里，上电自动重连，所以这里可以留空。
 *
 *   - 保持 "YOUR_WIFI_SSID" 占位符或空串 ""：
 *       驱动【不发送】AT+TCWIFI，直接用 ESP 固件 NVS 里已存的 WiFi（推荐）。
 *   - 填真实 SSID/密码：
 *       驱动上电时发送一次 AT+TCWIFI="ssid","pwd"，覆盖 ESP 里存的 WiFi。
 *
 * 只支持 2.4 GHz。SSID/密码里不能含 '"' 或 ','（固件参数解析器不支持）。 */
#define WIFI_SSID                      "YOUR_WIFI_SSID"
#define WIFI_PASSWORD                  "YOUR_WIFI_PASSWORD"

/* -------------------------------------------------------------------------- */
/* 3. 属性上报周期                                                              */
/* -------------------------------------------------------------------------- */
/* ThingsCloud 手册建议 >= 10 s；更快会被限流返回 errcode 403。
 * 这是"无事件时的心跳周期"，状态变化触发的事件上报可绕过它（见下）。 */
#define IOT_UPLOAD_MS                  10000UL

/* 事件上报最小间隔：开锁/落锁等状态变化调用 ESP8266_RequestPublish() 后，
 * 允许立即上报（不必等 10 s 心跳），但两次 AT+TCPUB 之间至少隔这么久，
 * 防止连续拨开关把平台打限流。若控制台出现 errcode 403，调大到 5000~10000。 */
#define ESP_EVENT_PUBLISH_MIN_GAP_MS    2000UL

/* -------------------------------------------------------------------------- */
/* 4. 超时与状态机参数（一般不用改）                                            */
/* -------------------------------------------------------------------------- */
#define ESP_AT_TIMEOUT_MS              1500UL   /* 单条 AT 指令等待 OK/ERROR */
#define ESP_JOIN_TIMEOUT_MS            25000UL  /* AT+TCWIFI 最长阻塞 20 s */
#define ESP_TCSTART_TIMEOUT_MS         5000UL   /* AT+TCSTART 等待 */
#define ESP_SEND_TIMEOUT_MS            5000UL   /* AT+TCPUB 等待 */
#define ESP_CLOUD_WAIT_MS              30000UL  /* 等 STATE,CLOUD_READY */
#define ESP_STATUS_POLL_MS             3000UL   /* AT+TCSTATUS? 轮询间隔 */
#define ESP_BACKOFF_MS                 3000UL   /* 失败重试退避 */
#define ESP_RESET_LOW_MS               200UL    /* RST 低电平脉宽 */
#define ESP_BOOT_WAIT_MS               2000UL   /* 等 +TCRDY 开机就绪 */

#endif /* __ESP8266_CONFIG_H */
