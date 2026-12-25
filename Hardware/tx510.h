#ifndef __TX510_H
#define __TX510_H

#include "stm32f10x.h"

/* --------------------------------------------------------------------------
 * HLK-TX510 3D 人脸识别模块驱动（USART1：PA9=TX, PA10=RX, 115200 8N1）
 * --------------------------------------------------------------------------
 * 帧格式：EF AA | MsgID(1) | Size(4,高字节在前) | Data(N) | Checksum(1)
 *   校验 = 除 EF AA 外所有字节累加，取低 8 位
 *   下发命令：识别 0x12 / 注册 0x13 / 删除单个 0x20 / 删除全部 0x21
 *   模块返回：Reply_MsgID(0x00) + Size + [MsgID,Result,User_id] + Checksum
 *   Result：0x00 成功；0x01 无人脸；0x03 姿态过大；0x06/0x07 活体未过；0x08 匹配失败
 *
 * 接线（KIT 板 P2 排针）：
 *   TX510 CMD_TX (= SD0 / USI1_SD0)   -> PA10 (USART1_RX)  模块发 -> 单片机收
 *   TX510 CMD_RX (= SCLK / USI1_SCLK) -> PA9  (USART1_TX)  单片机发 -> 模块收
 *   V1.2 KIT 板左下 P2 排针印的就是 CMD_TX / CMD_RX（另需 +5V、GND）
 *   TX510 GND   -> GND（共地）
 *   TX510 5V    -> 独立 5V/1A（Type-C 口），别用单片机板的电源
 *   串口电平 3.3V TTL，可直接接 STM32 IO。
 *
 * 用法：TX510_Init() 后注册回调 TX510_SetResultHandler()；
 *       A/B/C 键分别调 TX510_SendEnroll()/SendVerify()/SendDelAll()；
 *       结果在 TX510_Task() 里回调（不要在回调里做耗时操作）。
 *       TX510_Init() 上电发 D1 打开模块 auto 模式（屏幕识别显示），同时主循环
 *       每 0.7s 轮询 0x12 取结果帧用于开锁 —— auto 不吐串口，必须自己轮询。
 * -------------------------------------------------------------------------- */

/* 命令类型（回调第 1 个参数） */
#define TX510_CMD_VERIFY     0x12U   /* 识别 */
#define TX510_CMD_ENROLL     0x13U   /* 注册 */
#define TX510_CMD_DELUSER    0x20U   /* 删除单个 */
#define TX510_CMD_DELALL     0x21U   /* 删除全部 */
#define TX510_CMD_QUERY      0xC4U   /* 查询已注册用户数量/ID 列表 */
#define TX510_CMD_CFG        0xD1U   /* 自动识别配置 */
#define TX510_CMD_NONE       0x00U

/* Result 值 */
#define TX510_OK             0x00U
#define TX510_NO_FACE        0x01U

/* 回调：cmd=命令类型, result=结果码, user_id=人脸ID(成功时有效) */
typedef void (*TX510_ResultHandler)(uint8_t cmd, uint8_t result, uint16_t user_id);

void TX510_Init(void);
void TX510_SetResultHandler(TX510_ResultHandler handler);

void TX510_SendVerify(void);
void TX510_SendEnroll(void);
void TX510_SendDelAll(void);
void TX510_SendDelUser(uint16_t user_id);
void TX510_SendQueryUsers(void);        /* 查询已注册人脸数量+ID（0xC4，手册5.12）*/

/* 0xC4 查询结果：应答到达后由驱动缓存，主循环读即可
 * count=已注册人脸数；ids[i]=第 i 个 ID（i<count，且 < TX510_MAX_IDS）*/
#define TX510_MAX_IDS   10U
uint8_t  TX510_GetUserCount(void);
uint16_t TX510_GetUserId(uint8_t idx);

/* 主循环调用：把中断收到的结果派发给回调，并做命令超时管理 */
void TX510_Task(uint32_t now);

/* 是否正在等某条命令的返回（用于 OLED 提示，可选） */
uint8_t TX510_IsBusy(void);

#endif /* __TX510_H */
