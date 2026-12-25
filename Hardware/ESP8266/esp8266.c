#include "esp8266.h"
#include "esp8266_config.h"   /* 本模块唯一的配置文件（WiFi/引脚/超时） */
#include "esp8266_port.h"     /* millis() 时钟源，见 README */
#include "esp_uart.h"         /* 本工程改为 USART3 (PB10/PB11) */
#include <stdio.h>
#include <string.h>

/*
 * STM32-side driver for the CUSTOM "ESP-12F-TC-AT" firmware
 * (source: Z:/8266/esp8266_mqtt_at_src, fw 1.0.4; manual: AT指令手册.md).
 *
 * IMPORTANT
 * --------
 * The ESP module does NOT run the stock Espressif AT firmware.  It runs a
 * self-written ThingsCloud gateway, so this file must only use the commands
 * implemented in that firmware's at.c:
 *
 *   AT                                -> OK
 *   ATE0                              -> OK (echo off, echo would pollute RX)
 *   AT+TCSTATUS?                      -> +TCSTATUS:STATE,CLOUD_READY ... OK
 *   AT+TCRECONN=1                     -> OK
 *   AT+TCINTERVAL=0                   -> OK (STM32 decides the upload period)
 *   AT+TCAUTOREPLY=0                  -> OK (STM32 replies via AT+TCCMDREPLY)
 *   AT+TCRECV=1                       -> OK (forward commands as +TCCMD and
 *                                          attribute pushes as +TCPUSH)
 *   AT+TCWIFI="ssid","pwd"            -> OK (only when WIFI_SSID is filled in;
 *                                            otherwise the WiFi saved in the
 *                                            ESP firmware's NVS is used)
 *   AT+TCSTART                        -> OK
 *   (wait for +TCEVT:MQTT_CONNECTED, or poll AT+TCSTATUS? for CLOUD_READY)
 *   AT+TCATTR="key",value             -> OK  (accumulates up to 16 slots)
 *   AT+TCPUB                          -> OK / +TCPUB:ACK,... / +TCPUB:ERR,-1
 *
 * The firmware implements a small compatibility subset with official syntax
 * (AT+CWMODE / AT+CWJAP / AT+CWQAP / AT+CIPSTATUS / AT+CIFSR), but the whole
 * official TCP/MQTT flow (AT+CIPSTART, AT+CIPSEND, AT+CIPSERVER,
 * AT+MQTTUSERCFG, ...) does NOT exist.  This driver deliberately avoids even
 * the compatible ones and uses only the author's AT+TC* commands, so never
 * fall back to a stock ESP-AT sequence here.
 *
 * The firmware boots with "+TCRDY:<name>,<version>" and, when a WiFi is saved
 * in NVS, auto-joins the AP and starts MQTT by itself (app_main.c).  So the
 * very first AT+TCSTATUS? may already report CLOUD_READY, in which case the
 * whole setup/join sequence is skipped.
 *
 * All URCs and command replies share USART2, so complete lines are parsed by
 * prefix rather than assuming a fixed "one command / one response" pairing.
 * One command is sent at a time and OK / ERROR must arrive before the next.
 */

#define ESP_LINE_MAX        768U   /* matches firmware TC_LINE_MAX */
#define ESP_CMD_MAX         320U
#define ESP_ATTR_MAX        16U    /* firmware ATTR_SLOTS */
#define ESP_ATTR_KEY_MAX    24U    /* firmware ATTR_KEY_MAX = 32 */
#define ESP_ATTR_VAL_MAX    48U    /* firmware ATTR_VAL_MAX = 96 */

/* Fallbacks for older app_config.h copies that predate the TC-only rewrite. */
#ifndef ESP_CLOUD_WAIT_MS
#define ESP_CLOUD_WAIT_MS   30000UL
#endif
#ifndef ESP_STATUS_POLL_MS
#define ESP_STATUS_POLL_MS   3000UL
#endif
/* 事件上报最小间隔（配置在 esp8266_config.h；老工程副本缺这个宏时兜底） */
#ifndef ESP_EVENT_PUBLISH_MIN_GAP_MS
#define ESP_EVENT_PUBLISH_MIN_GAP_MS   2000UL
#endif

typedef enum
{
    ESP_ST_RESET_LOW = 0,
    ESP_ST_BOOT_WAIT,
    ESP_ST_AT,
    ESP_ST_ATE0,
    ESP_ST_PROBE,          /* AT+TCSTATUS? - already online after boot? */
    ESP_ST_TCRECONN,
    ESP_ST_TCINTERVAL,
    ESP_ST_TCAUTOREPLY,
    ESP_ST_TCRECV,
    ESP_ST_TCWIFI,
    ESP_ST_TCSTART,
    ESP_ST_WAIT_MQTT,
    ESP_ST_ONLINE,
    ESP_ST_ATTR,
    ESP_ST_PUB,
    ESP_ST_BACKOFF
} ESP_State_t;

typedef enum
{
    ESP_WAIT_BUSY = 0,
    ESP_WAIT_OK,
    ESP_WAIT_FAIL
} ESP_Wait_t;

static ESP_State_t s_state = ESP_ST_RESET_LOW;

static uint32_t s_state_ms;
static uint32_t s_cmd_ms;
static uint32_t s_last_pub_ms;
static uint8_t s_cmd_started;
static uint8_t s_status_pending;

static char s_line[ESP_LINE_MAX];
static uint16_t s_line_len;
static uint8_t s_line_overflow;

static uint8_t s_ok;
static uint8_t s_err;
static uint8_t s_mqtt_connected;
static uint8_t s_cloud_ready;      /* last +TCSTATUS:STATE,CLOUD_READY */
static uint8_t s_boot_ready;       /* +TCRDY seen */
static uint8_t s_wifi_lost;
static uint8_t s_pub_ack;
static uint8_t s_pub_err;

static uint8_t s_wifi_joined;
static uint8_t s_init_done;
static uint8_t s_fail_count;

static char s_cmd_buf[ESP_CMD_MAX];
static char s_attr_key[ESP_ATTR_MAX][ESP_ATTR_KEY_MAX];
static char s_attr_val[ESP_ATTR_MAX][ESP_ATTR_VAL_MAX];
static uint8_t s_attr_count;
static uint8_t s_attr_index;
static uint8_t s_publish_requested;
static uint8_t s_publish_again;   /* 发送过程中又有状态变化 -> 发完立刻再报一次 */

/* ---- 自动属性上报 ---- */
static ESP8266_AttrFillCallback s_attr_fill_cb = 0;  /* 发送前填充属性回调 */

/* ---- 云端下发命令 / 属性 ---- */
static ESP8266_CmdHandler s_cmd_handler = 0;      /* 用户注册的命令回调 */
static char s_pending_action[32];                 /* 待处理的 action（URC 里解析） */
static uint8_t s_cmd_pending;                      /* 有命令待交给主循环处理 */
static char s_reply_buf[64];                       /* AT+TCCMDREPLY 命令缓冲 */
static uint8_t s_reply_pending;                    /* 有命令回复待发送 */

/* ---- 云端下发属性（App 面板开关）：+TCPUSH:{"door_ctrl":true} ---- */
#define ESP_PUSH_MAX        8U    /* 一次下发最多处理几个属性 */
static char s_attr_push_key[ESP_PUSH_MAX][ESP_ATTR_KEY_MAX];
static char s_attr_push_val[ESP_PUSH_MAX][ESP_ATTR_VAL_MAX];
static uint8_t s_attr_push_count;
static uint8_t s_attr_push_pending;                /* 有属性下发待交给主循环 */
static ESP8266_AttrSetHandler s_attr_set_handler;  /* 用户注册的属性下发回调 */

/* 1 = WIFI_SSID was filled in, so the MCU sends AT+TCWIFI.
 * 0 = leave WiFi alone and use the one stored in the ESP firmware's NVS. */
static uint8_t wifi_from_mcu(void)
{
    if (strlen(WIFI_SSID) == 0U)
    {
        return 0U;
    }
    if (strcmp(WIFI_SSID, "YOUR_WIFI_SSID") == 0)
    {
        return 0U;
    }
    return 1U;
}

static void esp_enter(ESP_State_t state, uint32_t now)
{
    s_state = state;
    s_state_ms = now;
    s_cmd_ms = now;
    s_cmd_started = 0U;
    s_status_pending = 0U;
}

static void esp_clear_flags(void)
{
    s_ok = 0U;
    s_err = 0U;
    s_pub_ack = 0U;
    s_pub_err = 0U;
}

static void esp_process_line(void)
{
    if (s_line[0] == '\0')
    {
        return;
    }

    /* ---- command terminators ---- */
    if (strcmp(s_line, "OK") == 0)
    {
        s_ok = 1U;
        return;
    }
    if ((strcmp(s_line, "ERROR") == 0) ||
        (strncmp(s_line, "+CME ERROR", 10U) == 0))
    {
        s_err = 1U;
        return;
    }

    /* ---- custom firmware URCs / replies (see net.c, at.c) ---- */
    if (strncmp(s_line, "+TCRDY:", 7U) == 0)
    {
        s_boot_ready = 1U;                       /* firmware finished booting */
        return;
    }
    if (strncmp(s_line, "+TCSTATUS:STATE,", 16U) == 0)
    {
        if (strcmp(s_line + 16U, "CLOUD_READY") == 0)
        {
            s_cloud_ready = 1U;
            s_mqtt_connected = 1U;
        }
        else
        {
            /* IDLE / WIFI_CONNECTING / WIFI_READY / CLOUD_CONNECTING */
            s_cloud_ready = 0U;
        }
        return;
    }
    if (strncmp(s_line, "+TCEVT:MQTT_CONNECTED", 21U) == 0)
    {
        s_mqtt_connected = 1U;
        return;
    }
    if ((strncmp(s_line, "+TCEVT:MQTT_DISCONNECTED", 24U) == 0) ||
        (strncmp(s_line, "+TCEVT:MQTT_ERROR", 17U) == 0))
    {
        s_mqtt_connected = 0U;
        s_cloud_ready = 0U;
        return;
    }
    if (strncmp(s_line, "+TCEVT:WIFI_DISCONNECTED", 24U) == 0)
    {
        /* AT+TCWIFI itself triggers esp_wifi_disconnect() -> this URC is
         * normal during a join, so only record it; the state machine decides
         * what to do (ONLINE/ATTR/PUB -> WAIT_MQTT). */
        s_wifi_lost = 1U;
        s_wifi_joined = 0U;
        s_mqtt_connected = 0U;
        s_cloud_ready = 0U;
        return;
    }
    if (strncmp(s_line, "+TCPUB:ACK", 10U) == 0)
    {
        /* Cloud "attributes/response". {"result":0,...} means rejected. */
        if (strstr(s_line, "\"result\":0") != 0)
        {
            s_pub_err = 1U;
        }
        else
        {
            s_pub_ack = 1U;
        }
        return;
    }
    if (strncmp(s_line, "+TCPUB:OK,", 10U) == 0)
    {
        s_pub_ack = 1U;                          /* HTTP mode confirmation */
        return;
    }
    if (strncmp(s_line, "+TCPUB:ERR", 10U) == 0)
    {
        s_pub_err = 1U;
        return;
    }
    if ((strncmp(s_line, "+TCWIFI:FAIL", 12U) == 0) ||
        (strncmp(s_line, "+CWJAP:FAIL", 11U) == 0))
    {
        s_err = 1U;
        return;
    }

    /* ---- 云端命令：+TCCMD:{"action":"open"} ----
     * 同时兼容平台"下发规则"把开关当命令发的场景：{"door_ctrl":true/false}。
     * 统一映射成 open/close，仍走 s_cmd_handler，并正常回报 TCCMDREPLY。 */
    if (strncmp(s_line, "+TCCMD:", 7U) == 0)
    {
        const char *json = s_line + 7U;
        const char *p;

        s_pending_action[0] = '\0';
        /* 极简解析：找 "action" 键，再取其后第一个引号内的字符串 */
        p = strstr(json, "\"action\"");
        if (p != 0)
        {
            p = strchr(p, ':');
            if (p != 0)
            {
                p = strchr(p + 1U, '"');
                if (p != 0)
                {
                    uint16_t i = 0U;
                    p++;
                    while ((*p != '\0') && (*p != '"') &&
                           (i < (sizeof(s_pending_action) - 1U)))
                    {
                        s_pending_action[i++] = *p++;
                    }
                    s_pending_action[i] = '\0';
                }
            }
        }
        /* 没有 action 时，尝试按属性推送规则解析 door_ctrl 布尔值 */
        if (s_pending_action[0] == '\0')
        {
            p = strstr(json, "\"door_ctrl\"");
            if (p != 0)
            {
                p = strchr(p, ':');
                if (p != 0)
                {
                    p++;
                    while ((*p == ' ') || (*p == '\t') || (*p == '"')) p++;
                    if ((strncmp(p, "true", 4U) == 0) || (*p == '1'))
                    {
                        strcpy(s_pending_action, "open");
                    }
                    else if ((strncmp(p, "false", 5U) == 0) || (*p == '0'))
                    {
                        strcpy(s_pending_action, "close");
                    }
                }
            }
        }
        if (s_pending_action[0] != '\0')
        {
            s_cmd_pending = 1U;   /* 交给主循环执行，避免在中断上下文里动作 */
        }
        return;
    }

    /* ---- 云端属性下发：+TCPUSH:{"door_ctrl":true} ----
     * App 面板的"开关控制"组件绑定布尔属性，拨动时云端走 attributes/push，
     * 固件原样吐 +TCPUSH:<json>。这里做一个极简 JSON 扫描，提取 "key":value
     * 对（value 保留原始 JSON 文本，如 true / false / 123 / "abc"），交给主
     * 循环里的属性回调处理。支持一次下发多个属性。 */
    if (strncmp(s_line, "+TCPUSH:", 8U) == 0)
    {
        const char *p = s_line + 8U;
        s_attr_push_count = 0U;

        while ((*p != '\0') && (s_attr_push_count < ESP_PUSH_MAX))
        {
            const char *key_start;
            const char *key_end;
            const char *val_start;
            const char *q;
            uint16_t n;

            /* 找 "key" */
            while ((*p != '\0') && (*p != '"')) p++;
            if (*p == '\0') break;
            key_start = ++p;
            q = strchr(p, '"');
            if (q == 0) break;
            key_end = q;
            p = q + 1U;

            /* 找 ':' 后面的值起点 */
            q = strchr(p, ':');
            if (q == 0) break;
            p = q + 1U;
            while ((*p == ' ') || (*p == '\t')) p++;
            val_start = p;

            /* 值：字符串取到下一个引号（含引号），否则取到 , 或 } */
            if (*p == '"')
            {
                p++;
                q = strchr(p, '"');
                if (q == 0) break;
                p = q + 1U;
            }
            else
            {
                while ((*p != '\0') && (*p != ',') && (*p != '}')) p++;
            }

            /* 复制 key */
            n = (uint16_t)(key_end - key_start);
            if (n >= ESP_ATTR_KEY_MAX) n = ESP_ATTR_KEY_MAX - 1U;
            memcpy(s_attr_push_key[s_attr_push_count], key_start, n);
            s_attr_push_key[s_attr_push_count][n] = '\0';

            /* 复制 value（去掉尾随空白） */
            n = (uint16_t)(p - val_start);
            while ((n > 0U) && ((val_start[n - 1U] == ' ') ||
                                (val_start[n - 1U] == '\t') ||
                                (val_start[n - 1U] == '\r'))) n--;
            if (n >= ESP_ATTR_VAL_MAX) n = ESP_ATTR_VAL_MAX - 1U;
            memcpy(s_attr_push_val[s_attr_push_count], val_start, n);
            s_attr_push_val[s_attr_push_count][n] = '\0';

            s_attr_push_count++;
        }

        if (s_attr_push_count != 0U)
        {
            s_attr_push_pending = 1U;   /* 交给主循环，避免中断上下文动作 */
        }
        return;
    }

    /* +TCEVT:WIFI_CONNECTED / WIFI_GOTIP, +TCATTRS,
     * +TCLAT, +TCSTATUS:IP/MODE/... are not needed by this application. */
}

static void esp_poll_rx(void)
{
    uint8_t ch;

    while (UART2_ReadByte(&ch) != 0U)
    {
        if (ch == (uint8_t)'\n')
        {
            if (s_line_overflow == 0U)
            {
                s_line[s_line_len] = '\0';
                esp_process_line();
            }
            s_line_len = 0U;
            s_line[0] = '\0';
            s_line_overflow = 0U;
        }
        else if ((ch != (uint8_t)'\r') && (s_line_overflow == 0U))
        {
            if (s_line_len < (ESP_LINE_MAX - 1U))
            {
                s_line[s_line_len] = (char)ch;
                s_line_len++;
            }
            else
            {
                /* Drop the whole overlong line until the next newline. */
                s_line_len = 0U;
                s_line[0] = '\0';
                s_line_overflow = 1U;
            }
        }
    }
}

static void esp_send_cmd(const char *cmd, uint32_t now)
{
    /* Consume any URC that arrived since the last task tick before clearing
     * the OK/ERROR flags; never flush the UART RX FIFO here (that would lose
     * +TCEVT:MQTT_CONNECTED and similar URCs). */
    esp_poll_rx();
    esp_clear_flags();
    s_line_len = 0U;
    s_line[0] = '\0';
    s_line_overflow = 0U;
    s_cmd_started = 1U;
    s_cmd_ms = now;
    UART2_SendString(cmd);
}

/* Send one command and wait for its OK / ERROR.  Used by the init steps. */
static ESP_Wait_t esp_cmd_step(uint32_t now, const char *cmd,
                               uint32_t timeout_ms)
{
    if (s_cmd_started == 0U)
    {
        esp_send_cmd(cmd, now);
        return ESP_WAIT_BUSY;
    }
    if (s_ok != 0U)
    {
        return ESP_WAIT_OK;
    }
    if ((s_err != 0U) || ((now - s_cmd_ms) > timeout_ms))
    {
        return ESP_WAIT_FAIL;
    }
    return ESP_WAIT_BUSY;
}

/* Optional behaviour switches: a missing/older command must not block boot. */
static void esp_optional(uint32_t now, const char *cmd, ESP_State_t next)
{
    if (esp_cmd_step(now, cmd, ESP_AT_TIMEOUT_MS) != ESP_WAIT_BUSY)
    {
        esp_enter(next, now);
    }
}

static void esp_hard_reset(uint32_t now)
{
    GPIO_ResetBits(ESP_RST_PORT, ESP_RST_PIN);
    s_fail_count = 0U;
    s_init_done = 0U;
    s_wifi_joined = 0U;
    s_mqtt_connected = 0U;
    s_cloud_ready = 0U;
    s_boot_ready = 0U;
    s_wifi_lost = 0U;
    s_cmd_started = 0U;
    s_status_pending = 0U;
    s_line_len = 0U;
    s_line_overflow = 0U;
    s_line[0] = '\0';
    esp_clear_flags();
    esp_enter(ESP_ST_RESET_LOW, now);
}

static void esp_fail(uint32_t now)
{
    s_fail_count++;

    if ((s_init_done == 0U) || (s_fail_count >= 3U))
    {
        esp_hard_reset(now);
        return;
    }

    esp_enter(ESP_ST_BACKOFF, now);
}

void ESP8266_Init(void)
{
    GPIO_InitTypeDef gpio;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

    GPIO_SetBits(ESP_RST_PORT, ESP_RST_PIN);
    gpio.GPIO_Pin = ESP_RST_PIN;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    gpio.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(ESP_RST_PORT, &gpio);

    UART2_Init();

    s_attr_count = 0U;
    s_attr_index = 0U;
    s_publish_requested = 0U;
    s_publish_again = 0U;
    s_attr_push_count = 0U;
    s_attr_push_pending = 0U;
    s_last_pub_ms = 0U;
    s_state_ms = 0U;
    s_cmd_ms = 0U;
    s_cmd_started = 0U;
    s_status_pending = 0U;
    s_line_len = 0U;
    s_line_overflow = 0U;
    s_line[0] = '\0';
    s_ok = 0U;
    s_err = 0U;
    s_pub_ack = 0U;
    s_pub_err = 0U;
    s_wifi_lost = 0U;
    s_boot_ready = 0U;

    esp_hard_reset(millis());
}

void ESP8266_BeginAttrs(void)
{
    s_attr_count = 0U;
    s_attr_index = 0U;
}

uint8_t ESP8266_AttrSet(const char *key, const char *json_value)
{
    size_t key_len;
    size_t val_len;

    if ((key == 0) || (json_value == 0) ||
        (s_attr_count >= ESP_ATTR_MAX))
    {
        return 0U;
    }

    key_len = strlen(key);
    val_len = strlen(json_value);
    if ((key_len == 0U) || (key_len >= ESP_ATTR_KEY_MAX) ||
        (val_len >= ESP_ATTR_VAL_MAX))
    {
        return 0U;
    }

    memcpy(s_attr_key[s_attr_count], key, key_len + 1U);
    memcpy(s_attr_val[s_attr_count], json_value, val_len + 1U);
    s_attr_count++;
    return 1U;
}

uint8_t ESP8266_AttrSetStr(const char *key, const char *text)
{
    char quoted[ESP_ATTR_VAL_MAX];

    if (text == 0)
    {
        text = "";
    }
    if (snprintf(quoted, sizeof(quoted), "\"%s\"", text) >=
        (int)sizeof(quoted))
    {
        return 0U;
    }
    return ESP8266_AttrSet(key, quoted);
}

uint8_t ESP8266_AttrSetInt(const char *key, int32_t value)
{
    char text[ESP_ATTR_VAL_MAX];

    (void)snprintf(text, sizeof(text), "%ld", (long)value);
    return ESP8266_AttrSet(key, text);
}

uint8_t ESP8266_AttrSetUInt(const char *key, uint32_t value)
{
    char text[ESP_ATTR_VAL_MAX];

    (void)snprintf(text, sizeof(text), "%lu", (unsigned long)value);
    return ESP8266_AttrSet(key, text);
}

uint8_t ESP8266_AttrSetBool(const char *key, uint8_t value)
{
    return ESP8266_AttrSet(key, (value != 0U) ? "true" : "false");
}

void ESP8266_PublishAttrs(void)
{
    if (s_attr_count != 0U)
    {
        s_publish_requested = 1U;
    }
}

void ESP8266_SetAttrFillCallback(ESP8266_AttrFillCallback cb)
{
    s_attr_fill_cb = cb;
}

void ESP8266_RequestPublish(void)
{
    s_publish_requested = 1U;
    /* 若此刻正在发上一帧，记住"发完还要再报一次"，否则 PUB 成功时的清零
     * 会把这次状态变化吞掉（开锁/落锁常常在上一帧发送途中发生）。 */
    if ((s_state == ESP_ST_ATTR) || (s_state == ESP_ST_PUB))
    {
        s_publish_again = 1U;
    }
}

void ESP8266_SetCommandHandler(ESP8266_CmdHandler handler)
{
    s_cmd_handler = handler;
}

void ESP8266_SetAttrSetHandler(ESP8266_AttrSetHandler handler)
{
    s_attr_set_handler = handler;
}

uint8_t ESP8266_IsOnline(void)
{
    return (s_state == ESP_ST_ONLINE) ? 1U : 0U;
}

const char *ESP8266_StatusText(void)
{
    switch (s_state)
    {
        case ESP_ST_RESET_LOW:   return "RESET";
        case ESP_ST_BOOT_WAIT:   return "BOOT";
        case ESP_ST_AT:
        case ESP_ST_ATE0:
        case ESP_ST_PROBE:
        case ESP_ST_TCRECONN:
        case ESP_ST_TCINTERVAL:
        case ESP_ST_TCAUTOREPLY:
        case ESP_ST_TCRECV:      return "INIT";
        case ESP_ST_TCWIFI:      return "WIFI";
        case ESP_ST_TCSTART:
        case ESP_ST_WAIT_MQTT:   return "CLOUD";
        case ESP_ST_ONLINE:      return "ONLINE";
        case ESP_ST_ATTR:
        case ESP_ST_PUB:         return "SEND";
        case ESP_ST_BACKOFF:     return "RETRY";
        default:                 return "?";
    }
}

void ESP8266_Task(uint32_t now)
{
    char command[ESP_CMD_MAX];
    ESP_Wait_t result;

    esp_poll_rx();

    /* 云端命令：调用用户回调执行动作，并把执行结果排队等待回报云端 */
    if (s_cmd_pending != 0U)
    {
        uint8_t ok = 0U;
        s_cmd_pending = 0U;
        if (s_cmd_handler != 0)
        {
            ok = s_cmd_handler(s_pending_action);   /* 如：开锁 3 秒后自动落锁 */
        }
        /* 关掉固件自动回复后，由这里回报真实执行结果，避免"假成功" */
        (void)snprintf(s_reply_buf, sizeof(s_reply_buf),
                       "AT+TCCMDREPLY={\"result\":%u}\r\n",
                       (unsigned)(ok != 0U ? 1U : 0U));
        s_reply_pending = 1U;
    }

    /* 云端属性下发：逐个交给用户回调（如物模型 door_ctrl 开关） */
    if (s_attr_push_pending != 0U)
    {
        uint8_t i;
        s_attr_push_pending = 0U;
        if (s_attr_set_handler != 0)
        {
            for (i = 0U; i < s_attr_push_count; i++)
            {
                s_attr_set_handler(s_attr_push_key[i], s_attr_push_val[i]);
            }
        }
    }

    if (s_wifi_lost != 0U)
    {
        s_wifi_lost = 0U;
        /* Do NOT force a state change here: AT+TCWIFI disconnects WiFi on
         * purpose and would otherwise abort its own 20 s join. */
    }

    if (((s_state == ESP_ST_ONLINE) ||
         (s_state == ESP_ST_ATTR) ||
         (s_state == ESP_ST_PUB)) && (s_mqtt_connected == 0U))
    {
        esp_enter(ESP_ST_WAIT_MQTT, now);
    }

    switch (s_state)
    {
        case ESP_ST_RESET_LOW:
            if ((now - s_state_ms) >= ESP_RESET_LOW_MS)
            {
                GPIO_SetBits(ESP_RST_PORT, ESP_RST_PIN);
                esp_enter(ESP_ST_BOOT_WAIT, now);
            }
            break;

        case ESP_ST_BOOT_WAIT:
            if ((s_boot_ready != 0U) ||
                ((now - s_state_ms) >= ESP_BOOT_WAIT_MS))
            {
                esp_enter(ESP_ST_AT, now);
            }
            break;

        case ESP_ST_AT:
            result = esp_cmd_step(now, "AT\r\n", ESP_AT_TIMEOUT_MS);
            if (result == ESP_WAIT_OK)
            {
                esp_enter(ESP_ST_ATE0, now);
            }
            else if (result == ESP_WAIT_FAIL)
            {
                esp_fail(now);
            }
            break;

        case ESP_ST_ATE0:
            result = esp_cmd_step(now, "ATE0\r\n", ESP_AT_TIMEOUT_MS);
            if (result == ESP_WAIT_OK)
            {
                s_cloud_ready = 0U;
                esp_enter(ESP_ST_PROBE, now);
            }
            else if (result == ESP_WAIT_FAIL)
            {
                esp_fail(now);
            }
            break;

        case ESP_ST_PROBE:
            /* Firmware may already be online (WiFi + MQTT from NVS). */
            result = esp_cmd_step(now, "AT+TCSTATUS?\r\n",
                                  ESP_AT_TIMEOUT_MS);
            if (result != ESP_WAIT_BUSY)
            {
                if (s_cloud_ready != 0U)
                {
                    s_mqtt_connected = 1U;
                    s_init_done = 1U;
                    s_fail_count = 0U;
                    s_last_pub_ms = now;
                    esp_enter(ESP_ST_ONLINE, now);
                }
                else
                {
                    esp_enter(ESP_ST_TCRECONN, now);
                }
            }
            break;

        case ESP_ST_TCRECONN:
            esp_optional(now, "AT+TCRECONN=1\r\n", ESP_ST_TCINTERVAL);
            break;

        case ESP_ST_TCINTERVAL:
            /* Disable the firmware's auto publish; the MCU drives AT+TCPUB. */
            esp_optional(now, "AT+TCINTERVAL=0\r\n", ESP_ST_TCAUTOREPLY);
            break;

        case ESP_ST_TCAUTOREPLY:
            /* 关掉固件自动回复：由 STM32 执行开门后回 AT+TCCMDREPLY，
             * 这样手机收到的 result 反映真实执行情况，而不是"收到即成功"。 */
            esp_optional(now, "AT+TCAUTOREPLY=0\r\n", ESP_ST_TCRECV);
            break;

        case ESP_ST_TCRECV:
            /* 强制打开命令转发：确保云端 command/send 会以 +TCCMD URC
             * 发给 STM32。recv 默认=1，但它在 NVS 里，可能被旧工程/误操作
             * 设成 0，导致下发命令有记录却收不到、不回复。这里每次上电兜底。 */
            esp_optional(now, "AT+TCRECV=1\r\n",
                         (wifi_from_mcu() != 0U) ? ESP_ST_TCWIFI
                                                 : ESP_ST_TCSTART);
            break;

        case ESP_ST_TCWIFI:
            if (s_cmd_started == 0U)
            {
                (void)snprintf(s_cmd_buf, sizeof(s_cmd_buf),
                               "AT+TCWIFI=\"%s\",\"%s\"\r\n",
                               WIFI_SSID, WIFI_PASSWORD);
            }
            result = esp_cmd_step(now, s_cmd_buf, ESP_JOIN_TIMEOUT_MS);
            if (result == ESP_WAIT_OK)
            {
                s_wifi_joined = 1U;
                esp_enter(ESP_ST_TCSTART, now);
            }
            else if (result == ESP_WAIT_FAIL)
            {
                s_wifi_joined = 0U;
                esp_fail(now);
            }
            break;

        case ESP_ST_TCSTART:
            result = esp_cmd_step(now, "AT+TCSTART\r\n",
                                  ESP_TCSTART_TIMEOUT_MS);
            if (result == ESP_WAIT_OK)
            {
                esp_enter(ESP_ST_WAIT_MQTT, now);
            }
            else if (result == ESP_WAIT_FAIL)
            {
                esp_fail(now);
            }
            break;

        case ESP_ST_WAIT_MQTT:
            if (s_mqtt_connected != 0U)
            {
                s_init_done = 1U;
                s_fail_count = 0U;
                s_last_pub_ms = now;
                esp_enter(ESP_ST_ONLINE, now);
            }
            else if ((now - s_state_ms) > ESP_CLOUD_WAIT_MS)
            {
                esp_fail(now);
            }
            else if (s_status_pending == 0U)
            {
                /* Fallback if the +TCEVT:MQTT_CONNECTED URC was missed.
                 * Only the custom AT+TCSTATUS? gives STATE,CLOUD_READY. */
                if ((now - s_cmd_ms) >= ESP_STATUS_POLL_MS)
                {
                    s_cloud_ready = 0U;
                    esp_send_cmd("AT+TCSTATUS?\r\n", now);
                    s_status_pending = 1U;
                }
            }
            else if ((s_ok != 0U) || (s_err != 0U) ||
                     ((now - s_cmd_ms) > ESP_AT_TIMEOUT_MS))
            {
                s_status_pending = 0U;
                s_cmd_started = 0U;
                s_cmd_ms = now;
            }
            break;

        case ESP_ST_ONLINE:
            /* 命令回复优先：AT+TCCMDREPLY 回报开锁执行结果给云端 */
            if (s_reply_pending != 0U)
            {
                if (s_cmd_started == 0U)
                {
                    esp_send_cmd(s_reply_buf, now);
                }
                else if ((s_ok != 0U) || (s_err != 0U) ||
                         ((now - s_cmd_ms) > ESP_AT_TIMEOUT_MS))
                {
                    s_reply_pending = 0U;
                    s_cmd_started = 0U;
                    s_cmd_ms = now;
                }
            }
            else if ((s_attr_fill_cb != 0) &&
                     ((s_publish_requested != 0U) ||
                      ((now - s_last_pub_ms) >= IOT_UPLOAD_MS)) &&
                     ((now - s_last_pub_ms) >= ESP_EVENT_PUBLISH_MIN_GAP_MS))
            {
                /* 事件上报（开锁/落锁后同步 App 开关）绕过 10 s 心跳周期，
                 * 只受最小间隔保护；无事件时仍按 IOT_UPLOAD_MS 周期心跳。
                 * 发送前的那一刻才拉取最新业务属性，避免与状态机抢缓冲。 */
                s_attr_fill_cb();
                s_attr_index = 0U;
                esp_enter(ESP_ST_ATTR, now);
            }
            break;

        case ESP_ST_ATTR:
            if (s_attr_index >= s_attr_count)
            {
                esp_send_cmd("AT+TCPUB\r\n", now);
                esp_enter(ESP_ST_PUB, now);
            }
            else if (s_cmd_started == 0U)
            {
                (void)snprintf(command, sizeof(command),
                               "AT+TCATTR=\"%s\",%s\r\n",
                               s_attr_key[s_attr_index],
                               s_attr_val[s_attr_index]);
                esp_send_cmd(command, now);
            }
            else if (s_ok != 0U)
            {
                s_attr_index++;
                s_cmd_started = 0U;
            }
            else if ((s_err != 0U) ||
                     ((now - s_cmd_ms) > ESP_AT_TIMEOUT_MS))
            {
                esp_fail(now);
            }
            break;

        case ESP_ST_PUB:
            /* at.c: AT+TCPUB returns OK as soon as the MQTT publish is
             * enqueued; +TCPUB:ACK is the (optional) cloud confirmation and
             * may arrive before or after OK.  Either one means success. */
            if ((s_err != 0U) || (s_pub_err != 0U))
            {
                esp_fail(now);
            }
            else if ((s_pub_ack != 0U) || (s_ok != 0U))
            {
                s_fail_count = 0U;
                s_last_pub_ms = now;
                s_publish_requested = s_publish_again;   /* 发送期间的新变化再报一帧 */
                s_publish_again = 0U;
                s_attr_count = 0U;
                s_attr_index = 0U;
                esp_enter(ESP_ST_ONLINE, now);
            }
            else if ((now - s_state_ms) > ESP_SEND_TIMEOUT_MS)
            {
                esp_fail(now);
            }
            break;

        case ESP_ST_BACKOFF:
            if ((now - s_state_ms) >= ESP_BACKOFF_MS)
            {
                if ((wifi_from_mcu() != 0U) && (s_wifi_joined == 0U))
                {
                    esp_enter(ESP_ST_TCWIFI, now);
                }
                else
                {
                    esp_enter(ESP_ST_TCSTART, now);
                }
            }
            break;

        default:
            esp_enter(ESP_ST_BACKOFF, now);
            break;
    }
}
