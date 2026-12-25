#ifndef __ESP8266_H
#define __ESP8266_H

#include "stm32f10x.h"

void ESP8266_Init(void);
void ESP8266_Task(uint32_t now);

/* ThingsCloud attribute API, matching the CUSTOM ESP-12F-TC-AT firmware
 * (Z:/8266/esp8266_mqtt_at_src).  Only the author's AT+TC* commands are used;
 * the stock ESP-AT TCP/MQTT flow does not exist on that firmware.
 *   ESP8266_BeginAttrs()
 *   ESP8266_AttrSet...()       -> AT+TCATTR="key",value
 *   ESP8266_PublishAttrs()     -> AT+TCPUB
 * WiFi / cloud setup is done with AT+TCWIFI / AT+TCSTART / AT+TCSTATUS?.
 */
void ESP8266_BeginAttrs(void);
uint8_t ESP8266_AttrSet(const char *key, const char *json_value);
uint8_t ESP8266_AttrSetStr(const char *key, const char *text);
uint8_t ESP8266_AttrSetInt(const char *key, int32_t value);
uint8_t ESP8266_AttrSetUInt(const char *key, uint32_t value);
uint8_t ESP8266_AttrSetBool(const char *key, uint8_t value);
void ESP8266_PublishAttrs(void);

uint8_t ESP8266_IsOnline(void);
const char *ESP8266_StatusText(void);

/* --------------------------------------------------------------------------
 * 自动属性上报（推荐用于业务属性）
 * -------------------------------------------------------------------------- */
/* 注册"发送前填充属性"回调：驱动在真正要发 AT+TCPUB 前的那一刻调用它，
 * 回调里用 ESP8266_BeginAttrs()/ESP8266_AttrSet*() 填入最新业务数据即可。
 * 这样属性永远是最新的，且不会和状态机的发送过程冲突。
 * 注册后，应用只需在状态变化时调用 ESP8266_RequestPublish() 请求上报。
 * 事件上报会绕过 IOT_UPLOAD_MS 心跳周期立即发送（开门后同步 App 开关），
 * 但仍受 ESP_EVENT_PUBLISH_MIN_GAP_MS 最小间隔保护，避免被平台限流。 */
typedef void (*ESP8266_AttrFillCallback)(void);
void ESP8266_SetAttrFillCallback(ESP8266_AttrFillCallback cb);
void ESP8266_RequestPublish(void);

/* --------------------------------------------------------------------------
 * Cloud command ( ThingsCloud "command/send" -> ESP prints +TCCMD:<json> )
 * -------------------------------------------------------------------------- */
/* 注册命令回调：收到 +TCCMD 时驱动解析出 action 字符串并调用 handler。
 *   例：云端发 {"action":"open"} -> handler 收到 "open"。
 *   兼容平台下发规则 {"door_ctrl":true/false} -> 映射成 "open"/"close"。
 * handler 返回 0 表示执行失败，非 0 表示成功；驱动据此回 +TCCMDREPLY。 */
typedef uint8_t (*ESP8266_CmdHandler)(const char *action);
void ESP8266_SetCommandHandler(ESP8266_CmdHandler handler);

/* --------------------------------------------------------------------------
 * Cloud attribute push ( ThingsCloud "attributes/push" -> ESP +TCPUSH:<json> )
 * -------------------------------------------------------------------------- */
/* 注册属性下发回调：App 面板"开关控制"组件拨动时，云端下发属性，驱动解析出
 * key/value 后逐个调用此回调（value 是原始 JSON 文本，如 "true"/"123"/"\"x\""）。
 * 典型用法：if key=="door_ctrl" && value=="true" -> 远程开门。 */
typedef void (*ESP8266_AttrSetHandler)(const char *key, const char *json_value);
void ESP8266_SetAttrSetHandler(ESP8266_AttrSetHandler handler);

#endif /* __ESP8266_H */
