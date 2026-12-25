/**
 * as608.c —— AS608 指纹模块驱动（软件串口 57600，非阻塞状态机）
 *
 * 协议帧：EF 01 | 地址 FF FF FF FF | 包标识(01命令/07应答) | 长度(2)
 *         | 指令 + 参数 | 校验和(2，从包标识累加到参数末尾)
 *
 * 设计核心：状态 s_state 直接表示"当前在等哪条命令的应答"。
 *   发命令只管发 + 打时间戳 + 切到对应等待状态；
 *   收到应答由 handle_ack() 按当前状态分派下一步；超时由 handle_timeout() 兜底。
 *   录入 / 自动识别 / 删除 三条流程各占一组状态，互不干扰，全程不阻塞主循环。
 */
#include "stm32f10x.h"
#include "as608.h"
#include "as608_uart.h"

/* ---- 指令码 ---- */
#define CMD_GENIMG      0x01U
#define CMD_IMG2TZ      0x02U
#define CMD_SEARCH      0x04U
#define CMD_REGMODEL    0x05U
#define CMD_STORE       0x06U
#define CMD_EMPTY       0x0AU
#define CMD_TEMPLCNT    0x1DU   /* PS_ValidTempleteNum 读有效模板个数 */
#define CMD_VERIFYPWD   0x13U   /* PS_VfyPwd，必须带 4 字节口令参数 */
#define AS608_CAPACITY  300U   /* 指纹库容量 300，PageID 0~299 */

#define PKT_CMD         0x01U

#define ANS_TIMEOUT_MS  2500UL        /* 普通命令应答超时 */
#define FINGER_WAIT_MS  15000UL       /* 等待放手指的最长时间 */
#define POLL_IDLE_MS    600UL         /* 自动识别轮询间隔 */

#define CONF_OK         0x00U
#define CONF_NOFINGER   0x02U
#define CONF_NOMATCH    0x09U

#define ACK_BUF_MAX     16U

/* ---- 状态：每个状态 = 正在等某条命令的应答 ---- */
typedef enum
{
    ST_IDLE = 0,
    ST_INIT_PWD,          /* 等握手应答 */
    ST_INIT_CNT,          /* 等读模板数应答 */
    ST_ENROLL_IMG1,       /* 录入：等第一次按手指(GENIMG) */
    ST_ENROLL_TZ1,        /* 等 buf1 特征(IMG2TZ) */
    ST_ENROLL_RELEASE,    /* 等手指松开(GENIMG 探测到无手指) */
    ST_ENROLL_IMG2,       /* 等第二次按手指(GENIMG) */
    ST_ENROLL_TZ2,        /* 等 buf2 特征(IMG2TZ) */
    ST_ENROLL_REG,        /* 等合并模板(REGMODEL) */
    ST_ENROLL_STORE,      /* 等存储(STORE) */
    ST_SEARCH_IMG,        /* 自动识别：等采集图像(GENIMG) */
    ST_SEARCH_TZ,         /* 等特征(IMG2TZ) */
    ST_SEARCH_FIND,       /* 等搜索结果(SEARCH) */
    ST_ERASE              /* 等清空(EMPTY) */
} FpState;

static FpState s_state = ST_IDLE;
static uint8_t  s_ack[ACK_BUF_MAX];
static uint16_t s_ack_len = 0U;
static uint8_t  s_ack_ready = 0U;

static uint32_t s_cmd_time = 0U;        /* 本条命令发出时刻（单条超时）*/
static uint32_t s_step_time = 0U;       /* 等待手指这一步的开始时刻（总超时）*/
static uint32_t s_next_poll = 0U;

static uint16_t s_enroll_id = 1U;
static uint16_t s_template_count = 0U;
static uint8_t  s_online = 0U;
static uint8_t  s_wired = 0U;
static uint8_t  s_busy_op = 0U;
static AS608_EventHandler s_handler = 0;

/* PS_VfyPwd 必须带 4 字节 PassWord；默认口令为 0，否则模块回 01H「收包有错」，
 * 握手永远失败（按 AS60x SOC 通讯手册 19 节修正）。 */
static const uint8_t s_pwd_zero[4] = {0U, 0U, 0U, 0U};

static void emit(AS608_Event e, uint16_t p)
{
    if (s_handler != 0) s_handler(e, p);
}

/* 发命令：只发 + 打时间戳，调用者随后设置 s_state */
static void send_cmd(uint8_t cmd, const uint8_t *params, uint8_t nparams)
{
    uint8_t frame[32];
    uint16_t sum;
    uint8_t i, idx = 0U;
    uint16_t len;

    frame[idx++] = 0xEFU;
    frame[idx++] = 0x01U;
    frame[idx++] = 0xFFU; frame[idx++] = 0xFFU;
    frame[idx++] = 0xFFU; frame[idx++] = 0xFFU;
    frame[idx++] = PKT_CMD;

    len = (uint16_t)(1U + nparams + 2U);
    frame[idx++] = (uint8_t)(len >> 8);
    frame[idx++] = (uint8_t)len;
    frame[idx++] = cmd;
    if (params != 0)
    {
        for (i = 0U; i < nparams; i++) frame[idx++] = params[i];
    }

    sum = (uint16_t)PKT_CMD + (uint8_t)(len >> 8) + (uint8_t)len + cmd;
    if (params != 0)
    {
        for (i = 0U; i < nparams; i++) sum += params[i];
    }
    frame[idx++] = (uint8_t)(sum >> 8);
    frame[idx++] = (uint8_t)(sum);

    AS608_UART_Flush();
    AS608_UART_SendBuf(frame, idx);
    s_cmd_time = 0U;                    /* 由 Task 首帧打点（见下）*/
}

/* 发命令并进入指定状态（带首帧时间戳修正）*/
static void go(FpState st, uint8_t cmd, const uint8_t *params, uint8_t nparams, uint32_t now)
{
    send_cmd(cmd, params, nparams);
    s_state = st;
    s_cmd_time = now;
}

/* 从环形缓冲拼一帧应答 */
static void poll_ack(void)
{
    static uint8_t f[64];
    static uint16_t flen = 0U;

    while (AS608_UART_Available() > 0U)
    {
        uint8_t b = AS608_UART_ReadByte();

        if (flen == 0U)
        {
            if (b == 0xEFU) f[flen++] = b;
            continue;
        }
        if (flen == 1U)
        {
            if (b == 0x01U) f[flen++] = b; else flen = 0U;
            continue;
        }
        if (flen < 9U) { f[flen++] = b; continue; }

        {
            uint16_t len = (uint16_t)(((uint16_t)f[7] << 8) | f[8]);
            uint16_t total = (uint16_t)(9U + len);
            uint16_t sum = 0U;
            uint16_t k;
            if ((total > sizeof(f)) || (total < 11U)) { flen = 0U; continue; }
            f[flen++] = b;
            if (flen < total) continue;

            for (k = 6U; k < (uint16_t)(total - 2U); k++) sum += f[k];
            if ((uint8_t)(sum >> 8) == f[total - 2U] && (uint8_t)sum == f[total - 1U])
            {
                s_ack_len = (uint16_t)(len - 2U);
                for (k = 0U; (k < s_ack_len) && (k < ACK_BUF_MAX); k++)
                    s_ack[k] = f[9U + k];
                s_ack_ready = 1U;
            }
            flen = 0U;
            return;
        }
    }
}

static uint8_t conf(void) { return (s_ack_len > 0U) ? s_ack[0] : 0xFFU; }
static uint16_t ack_u16(uint8_t hi, uint8_t lo)
{
    if (s_ack_len > lo) return (uint16_t)(((uint16_t)s_ack[hi] << 8) | s_ack[lo]);
    return 0U;
}

/* ---- 收到应答后的分派 ---- */
static void handle_ack(uint32_t now)
{
    uint8_t c = conf();

    switch (s_state)
    {
    case ST_INIT_PWD:
        s_online = (c == CONF_OK) ? 1U : 0U;
        if (s_online)
        {
            emit(AS608_EVT_READY, 0U);
            go(ST_INIT_CNT, CMD_TEMPLCNT, 0, 0U, now);
        }
        else
        {
            emit(AS608_EVT_NOTFOUND, 0U);
            s_state = ST_IDLE;
        }
        break;

    case ST_INIT_CNT:
        s_template_count = ack_u16(1U, 2U);   /* 应答数据：确认码 + 模板数(2) */
        s_state = ST_IDLE;
        break;

    /* ---- 录入 ---- */
    case ST_ENROLL_IMG1:
        if (c == CONF_OK)
        {
            emit(AS608_EVT_ENROLL_STEP2, 0U);   /* 采到第一次 */
            go(ST_ENROLL_TZ1, CMD_IMG2TZ, (const uint8_t[]){1U}, 1U, now);
        }
        else if (c == CONF_NOFINGER)
        {
            go(ST_ENROLL_IMG1, CMD_GENIMG, 0, 0U, now);   /* 继续等手指 */
        }
        else
        {
            emit(AS608_EVT_ENROLL_FAIL, 0U);
            s_busy_op = 0U; s_state = ST_IDLE;
        }
        break;

    case ST_ENROLL_TZ1:
        if (c == CONF_OK)
        {
            emit(AS608_EVT_ENROLL_STEP2, 0U);   /* 提示：松开后再按一次 */
            s_step_time = now;
            go(ST_ENROLL_RELEASE, CMD_GENIMG, 0, 0U, now);
        }
        else
        {
            emit(AS608_EVT_ENROLL_FAIL, 0U);
            s_busy_op = 0U; s_state = ST_IDLE;
        }
        break;

    case ST_ENROLL_RELEASE:
        if (c == CONF_NOFINGER)
        {
            s_step_time = now;
            emit(AS608_EVT_ENROLL_STEP1, 0U);   /* 已松开，请第二次按 */
            go(ST_ENROLL_IMG2, CMD_GENIMG, 0, 0U, now);
        }
        else
        {
            if ((now - s_step_time) > FINGER_WAIT_MS)
            {
                emit(AS608_EVT_ENROLL_FAIL, 0U);
                s_busy_op = 0U; s_state = ST_IDLE;
            }
            else
            {
                go(ST_ENROLL_RELEASE, CMD_GENIMG, 0, 0U, now);  /* 还没松，继续探 */
            }
        }
        break;

    case ST_ENROLL_IMG2:
        if (c == CONF_OK)
        {
            go(ST_ENROLL_TZ2, CMD_IMG2TZ, (const uint8_t[]){2U}, 1U, now);
        }
        else if (c == CONF_NOFINGER)
        {
            if ((now - s_step_time) > FINGER_WAIT_MS)
            {
                emit(AS608_EVT_ENROLL_FAIL, 0U);
                s_busy_op = 0U; s_state = ST_IDLE;
            }
            else
            {
                go(ST_ENROLL_IMG2, CMD_GENIMG, 0, 0U, now);
            }
        }
        else
        {
            emit(AS608_EVT_ENROLL_FAIL, 0U);
            s_busy_op = 0U; s_state = ST_IDLE;
        }
        break;

    case ST_ENROLL_TZ2:
        if (c == CONF_OK) go(ST_ENROLL_REG, CMD_REGMODEL, 0, 0U, now);
        else { emit(AS608_EVT_ENROLL_FAIL, 0U); s_busy_op = 0U; s_state = ST_IDLE; }
        break;

    case ST_ENROLL_REG:
        if (c == CONF_OK)
        {
            /* STORE 参数：BufferID(1) + PageID(2)，用 buf1 合成后的模板 */
            uint8_t sp[3] = {1U, (uint8_t)(s_enroll_id >> 8), (uint8_t)s_enroll_id};
            go(ST_ENROLL_STORE, CMD_STORE, sp, 3U, now);
        }
        else { emit(AS608_EVT_ENROLL_FAIL, 0U); s_busy_op = 0U; s_state = ST_IDLE; }
        break;

    case ST_ENROLL_STORE:
        if (c == CONF_OK)
        {
            s_template_count++;
            emit(AS608_EVT_ENROLL_OK, s_enroll_id);
        }
        else
        {
            emit(AS608_EVT_ENROLL_FAIL, 0U);
        }
        s_busy_op = 0U; s_state = ST_IDLE;
        break;

    /* ---- 自动识别 ---- */
    case ST_SEARCH_IMG:
        if (c == CONF_OK)
        {
            go(ST_SEARCH_TZ, CMD_IMG2TZ, (const uint8_t[]){1U}, 1U, now);
        }
        else
        {
            s_state = ST_IDLE;   /* 没手指/采集失败：静默回待机 */
        }
        break;

    case ST_SEARCH_TZ:
        if (c == CONF_OK)
        {
            /* SEARCH 参数：BufferID(1) + StartPage(2) + PageNum(2)。
             * PageNum 是 2 字节，300=0x012C；旧代码只写低字节会截断成 44，
             * 导致 44 号以后的模板搜不到。全库搜索固定填容量 300。 */
            uint8_t sp[5] = {1U, 0U, 0U,
                             (uint8_t)(AS608_CAPACITY >> 8), (uint8_t)AS608_CAPACITY};
            go(ST_SEARCH_FIND, CMD_SEARCH, sp, 5U, now);
        }
        else s_state = ST_IDLE;
        break;

    case ST_SEARCH_FIND:
        if (c == CONF_OK)
        {
            /* 应答数据区：确认码(0) + PageID(1,2) + Score(3,4) */
            uint16_t id = ack_u16(1U, 2U);
            if (id == 0U) id = 1U;            /* AS608 页码从 0 起，显示时用 1 起，便于阅读 */
            emit(AS608_EVT_MATCH_OK, id);
        }
        s_state = ST_IDLE;
        break;

    case ST_ERASE:
        if (c == CONF_OK)
        {
            s_template_count = 0U;
            emit(AS608_EVT_ERASE_OK, 0U);
        }
        else emit(AS608_EVT_ERASE_FAIL, 0U);
        s_busy_op = 0U; s_state = ST_IDLE;
        break;

    default:
        s_state = ST_IDLE;
        break;
    }
}

/* ---- 超时兜底 ---- */
static void handle_timeout(uint32_t now)
{
    switch (s_state)
    {
    case ST_ENROLL_IMG1:
    case ST_ENROLL_IMG2:
        if ((now - s_step_time) > FINGER_WAIT_MS)
        {
            emit(AS608_EVT_TIMEOUT, 0U);
            s_busy_op = 0U; s_state = ST_IDLE;
        }
        else
        {
            /* 等待手指期间 GENIMG 没应答，重发一次 */
            go(s_state, CMD_GENIMG, 0, 0U, now);
        }
        break;

    case ST_INIT_PWD:
    case ST_INIT_CNT:
        emit(AS608_EVT_NOTFOUND, 0U);
        s_online = 0U; s_state = ST_IDLE; s_step_time = now;
        break;

    default:
        if (s_busy_op != 0U)
        {
            emit(AS608_EVT_TIMEOUT, 0U);
            s_busy_op = 0U;
        }
        s_state = ST_IDLE;
        break;
    }
}

/* ---- 对外接口 ---- */
void AS608_Init(void)
{
    AS608_UART_Init();
    s_state = ST_IDLE;
    s_wired = 0U; s_online = 0U; s_busy_op = 0U;
    s_template_count = 0U; s_ack_ready = 0U;
    s_next_poll = 0U; s_step_time = 0U;
}

void AS608_SetHandler(AS608_EventHandler h) { s_handler = h; }
uint16_t AS608_GetTemplateCount(void) { return s_template_count; }
uint8_t  AS608_IsBusy(void) { return s_busy_op; }

uint8_t AS608_StartEnroll(uint16_t id)
{
    if (id == 0U || id >= AS608_CAPACITY || s_busy_op != 0U) return 0U;
    s_enroll_id = id;
    s_busy_op = 1U;
    s_step_time = 0U;
    go(ST_ENROLL_IMG1, CMD_GENIMG, 0, 0U, 0U);   /* 时间戳在 Task 首帧修正 */
    return 1U;
}

uint8_t AS608_EraseAll(void)
{
    if (s_busy_op != 0U) return 0U;
    s_busy_op = 1U;
    go(ST_ERASE, CMD_EMPTY, 0, 0U, 0U);
    return 1U;
}

void AS608_Task(uint32_t now)
{
    static uint8_t t0 = 0U;

    /* 首帧时基修正：StartEnroll/Erase 里拿不到 millis，在这里补时间戳 */
    if (t0 == 0U) { t0 = 1U; }
    if (s_cmd_time == 0U) s_cmd_time = now;
    if (s_step_time == 0U && s_busy_op != 0U) s_step_time = now;

    poll_ack();

    if (s_ack_ready != 0U)
    {
        s_ack_ready = 0U;
        handle_ack(now);
        return;
    }

    if (s_state == ST_IDLE)
    {
        /* 上电握手：手册标注模块上电后需约 0.1s 初始化，开机 200ms 内不发命令 */
        if (s_wired == 0U)
        {
            if (now < 200UL) return;
            s_wired = 1U;
            s_step_time = now;
            go(ST_INIT_PWD, CMD_VERIFYPWD, s_pwd_zero, 4U, now);
            return;
        }
        if ((s_online == 0U) && ((now - s_step_time) > 1500UL))
        {
            s_step_time = now;
            go(ST_INIT_PWD, CMD_VERIFYPWD, s_pwd_zero, 4U, now);
            return;
        }
        /* 自动识别轮询 */
        if ((s_busy_op == 0U) && (s_online != 0U) &&
            ((now - s_next_poll) >= POLL_IDLE_MS))
        {
            s_next_poll = now;
            go(ST_SEARCH_IMG, CMD_GENIMG, 0, 0U, now);
        }
        return;
    }

    /* 等待应答超时 */
    if ((now - s_cmd_time) > ANS_TIMEOUT_MS)
    {
        handle_timeout(now);
    }
}
