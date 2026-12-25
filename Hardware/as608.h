#ifndef __AS608_H
#define __AS608_H

#include "stm32f10x.h"

/* --------------------------------------------------------------------------
 * AS608 指纹模块驱动（软件串口，57600）
 * --------------------------------------------------------------------------
 * 工作方式：
 *   - 自动识别：上电后主循环周期调用 AS608_Task()，模块 detects 手指即识别，
 *     成功通过回调通知上层开锁（类似人脸的"刷脸即开"）。
 *   - 录入/删除：上层调用 AS608_StartEnroll()/AS608_EraseAll() 启动，
 *     内部是分步状态机，进度/结果通过回调通知上层显示提示。
 *
 * 录入流程（标准两步注册）：
 *   GetImage(按手指) -> GenChar(buf1) -> GetImage(再按一次) -> GenChar(buf2)
 *   -> RegModel(合成模板) -> StoreChar(存到指定 ID)
 * -------------------------------------------------------------------------- */

/* 回调事件类型 */
typedef enum
{
	AS608_EVT_NONE = 0,
	AS608_EVT_READY,         /* 握手成功，模块在线 */
	AS608_EVT_MATCH_OK,      /* 自动识别成功，参数=指纹 ID */
	AS608_EVT_ENROLL_STEP1,  /* 请按手指（第一次）*/
	AS608_EVT_ENROLL_STEP2,  /* 请松开后再按一次（第二次）*/
	AS608_EVT_ENROLL_OK,     /* 录入成功，参数=指纹 ID */
	AS608_EVT_ENROLL_FAIL,   /* 录入失败（两次不一致/采集失败）*/
	AS608_EVT_ERASE_OK,      /* 清空成功 */
	AS608_EVT_ERASE_FAIL,    /* 清空失败 */
	AS608_EVT_TIMEOUT,       /* 操作超时（模块无应答，检查接线/波特率）*/
	AS608_EVT_NOTFOUND       /* 握手失败，模块未连接 */
} AS608_Event;

/* 事件回调：event=事件类型，param=附加快照（指纹ID），上层别做耗时操作 */
typedef void (*AS608_EventHandler)(AS608_Event event, uint16_t param);

#define AS608_ERR_OK             0x00U   /* 确认码：成功 */
#define AS608_NO_FINGER          0x02U   /* 没有手指 */

void AS608_Init(void);
void AS608_SetHandler(AS608_EventHandler handler);

/* 主循环周期调用（非阻塞，内部驱动状态机 + 自动识别）*/
void AS608_Task(uint32_t now);

/* 录入一枚指纹：id 范围 1~127（0 一般保留），返回 1=已启动 */
uint8_t AS608_StartEnroll(uint16_t id);

/* 清空所有指纹，返回 1=已启动 */
uint8_t AS608_EraseAll(void);

/* 查询已存指纹数量（上电握手后有效）*/
uint16_t AS608_GetTemplateCount(void);

/* 是否处于录入/删除操作中（上层可据此暂停自动识别）*/
uint8_t AS608_IsBusy(void);

#endif /* __AS608_H */
