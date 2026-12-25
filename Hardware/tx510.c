/**
 * tx510.c —— HLK-TX510 3D 人脸识别模块驱动（USART1, 115200 8N1）
 *
 * 通信格式（官方手册《HLK-TX510 用户手册 V1.7》5.1）：
 *   下发：EF AA | MsgID(1) | Size(4,高字节在前) | Data(N) | Checksum(1)
 *   返回：EF AA | Reply_MsgID(1) | Size(4) | MsgID(1) | Result(1) | [User_id(2)] | Checksum(1)
 *   校验 = 除 SyncWord(EF AA) 外所有字节相加，取低 8 位。
 *
 * 关键帧（已对照手册与 blakadder 实测）：
 *   识别   EF AA 12 00 00 00 00 12
 *   注册   EF AA 13 00 00 00 00 13
 *   删全部 EF AA 21 00 00 00 00 21
 *   删单个 EF AA 20 00 00 00 02 idH idL chk  (chk = 20+00+00+00+02+idH+idL)
 *   识别成功返回(例 ID=0)：EF AA 00 00 00 00 04 12 00 00 00 16
 *   识别失败返回(无人脸)：EF AA 00 00 00 00 02 12 01 15
 *     -> 注意 Size 可以是 04(带 User_id) 或 02(不带)，要按 Size 判断。
 *
 * 工作模式（两个机制共存，缺一不可）：
 *   ① auto_enable=1（手册 5.22）：模块自己定时检测人脸并在屏幕显示识别结果
 *      —— 这是"看得见识别"的来源，关掉它屏幕就不识别了。
 *   ② 0x12 识别问答（手册 5.2）：主机发 0x12，模块回 0x12 结果帧(带 user_id)。
 *      auto 模式下模块不主动把结果吐到串口，所以 STM32 必须自己轮询 0x12
 *      才能拿到结果去开锁。
 * 本驱动做法：上电 1.2s 发一次 D1 打开 auto(屏幕识别) + 画框 + 背光（只发一次，
 *   别反复写它的配置 flash）；之后主循环每 TX510_POLL_MS 主动发一次 0x12 轮询，
 *   收到成功帧再回调开锁。D1 掉电保存，每次上电都发一遍，确保 flash 里残留的
 *   错误配置被覆盖回来。
 *
 * 接收用中断逐字节进环形缓冲，主循环 TX510_Task() 里做帧同步+校验+派发，
 * 避免在中断里做耗时解析。
 *
 * 【重要修正】帧解析状态必须跨调用保持：
 *   一帧 11 字节在 115200 下要 ~0.95ms 才收完，而主循环 TX510_Task() 大约每
 *   0.1~0.2ms 就转一圈。如果每次 rx_parse() 都从“等 EF AA”重新开始、半帧就被
 *   丢弃，那么这一帧剩下的字节再也凑不成帧 —— 结果就是“模块屏幕识别成功，
 *   但开门时好时坏”。所以下面的解析器改成 s_p_* 静态状态机，半帧留在状态里
 *   等后续字节，绝不丢字节。
 */
#include "stm32f10x.h"
#include "tx510.h"

#define TX510_RX_BUF          128U
#define TX510_PAYLOAD_MAX      32U   /* 返回帧 Data 段最多缓存多少字节（0xC4 查人脸 ID 列表最多 10 个=24 字节）*/
#define TX510_CMD_TIMEOUT    8000UL  /* 注册/删除命令等待超时(ms) */
#define TX510_POLL_MS         700UL  /* 主机轮询识别间隔(ms)，刷脸即开 */
#define TX510_VERIFY_TIMEOUT 2000UL  /* 识别/配置命令超时(ms)：没回就重发，别死等 3 秒 */
#define TX510_CFG_DELAY_MS   1200UL  /* 上电后多久发 D1（模块启动 <1s，但要避开自检） */
#define TX510_AUTO_INTERVAL_MS 1000U /* 模块 auto 识别间隔：保持 1000，和屏幕刷新节奏一致 */
#define TX510_FRAMES_PER_CALL   3U   /* 一次 Task 最多处理几帧，防止刷屏 */

/* ---- 接收环形缓冲（中断写，主循环读） ---- */
static volatile uint8_t  s_rx_buf[TX510_RX_BUF];
static volatile uint16_t s_rx_head = 0U;
static volatile uint16_t s_rx_tail = 0U;

/* ---- 命令状态 ---- */
static TX510_ResultHandler s_handler = 0;
static uint8_t  s_busy_cmd = TX510_CMD_NONE;
static uint32_t s_cmd_time = 0U;
static uint8_t  s_stamp_pending = 0U;   /* 有命令刚发出，下一轮 Task 打时间戳 */
static uint8_t  s_cfg_pending   = 0U;   /* 上电后还要发 D1 配置 */
static uint32_t s_cfg_at        = 0U;
static uint32_t s_last_poll_ms  = 0U;   /* 上次轮询识别的时间 */
static uint8_t  s_t0            = 0U;   /* Task 首次调用初始化时基 */

/* ---- 帧解析状态（跨调用保持，半帧不丢） ---- */
static uint8_t  s_p_state     = 0U;   /* 0=等EF 1=等AA 2=等ReplyID 3=等Size 4=等Data 5=等校验 */
static uint8_t  s_p_reply_id  = 0U;
static uint8_t  s_p_sum       = 0U;
static uint32_t s_p_size      = 0U;
static uint8_t  s_p_size_cnt  = 0U;
static uint32_t s_p_idx       = 0U;
static uint8_t  s_p_data[TX510_PAYLOAD_MAX];

/* ---- 0xC4 查询已注册人脸的缓存结果 ---- */
static uint8_t  s_user_count = 0U;
static uint16_t s_user_ids[TX510_MAX_IDS];

/* ---- 待派发结果队列（最多 4 条，防止刷屏淹没） ---- */
#define TX510_EVT_MAX       4U
static uint8_t  s_evt_cmd[TX510_EVT_MAX];
static uint8_t  s_evt_result[TX510_EVT_MAX];
static uint16_t s_evt_uid[TX510_EVT_MAX];
static volatile uint8_t s_evt_head = 0U;
static volatile uint8_t s_evt_tail = 0U;

static void tx510_send_bytes(const uint8_t *buf, uint16_t len)
{
	uint16_t i;
	for (i = 0U; i < len; i++)
	{
		while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET);
		USART_SendData(USART1, buf[i]);
	}
	while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET);
}

/* 组一帧：EF AA + MsgID + Size(4) + Data + Checksum */
static void tx510_make_frame(uint8_t *out, uint8_t msgid,
                             const uint8_t *data, uint32_t size)
{
	uint32_t i;
	uint8_t sum;

	out[0] = 0xEFU;
	out[1] = 0xAAU;
	out[2] = msgid;
	out[3] = (uint8_t)(size >> 24);
	out[4] = (uint8_t)(size >> 16);
	out[5] = (uint8_t)(size >> 8);
	out[6] = (uint8_t)(size);
	for (i = 0U; i < size; i++)
	{
		out[7U + i] = data[i];
	}
	sum = msgid;
	sum += out[3] + out[4] + out[5] + out[6];
	for (i = 0U; i < size; i++)
	{
		sum += data[i];
	}
	out[7U + size] = sum;
}

/* 发送一条命令（data 可为 0 表示无参数） */
static void tx510_cmd(uint8_t msgid, const uint8_t *data, uint32_t size)
{
	uint8_t frame[24];

	if (size > 16U)
	{
		return;   /* 本驱动用到的命令参数都 <= 16 字节（D1 自动配置 11 字节） */
	}
	tx510_make_frame(frame, msgid, data, size);
	tx510_send_bytes(frame, (uint16_t)(8U + size));

	s_busy_cmd = msgid;
	s_stamp_pending = 1U;   /* 时间戳在 Task 里用 millis 打，避免此处依赖时钟 */
}

void TX510_SendVerify(void)
{
	tx510_cmd(TX510_CMD_VERIFY, 0, 0U);
}

void TX510_SendEnroll(void)
{
	tx510_cmd(TX510_CMD_ENROLL, 0, 0U);
}

void TX510_SendDelAll(void)
{
	tx510_cmd(TX510_CMD_DELALL, 0, 0U);
}

void TX510_SendDelUser(uint16_t user_id)
{
	uint8_t d[2];
	d[0] = (uint8_t)(user_id >> 8);
	d[1] = (uint8_t)(user_id);
	tx510_cmd(TX510_CMD_DELUSER, d, 2U);
}

/* 0xC4：读取已注册用户数量（手册 5.12），无参数 */
void TX510_SendQueryUsers(void)
{
	tx510_cmd(TX510_CMD_QUERY, 0, 0U);
}

uint8_t TX510_GetUserCount(void) { return s_user_count; }

uint16_t TX510_GetUserId(uint8_t idx)
{
	return (idx < TX510_MAX_IDS) ? s_user_ids[idx] : 0U;
}

/* 发送配置（手册 5.22，11 字节参数）：
 * 打开模块自动识别(auto=1，屏幕能看见识别结果) + 画框 + 背光。
 * 串口结果帧仍由 STM32 轮询 0x12 获取，两者互不冲突。 */
static void tx510_set_auto_mode(void)
{
	uint8_t d[11];
	uint16_t iv = TX510_AUTO_INTERVAL_MS;  /* auto 识别间隔，别和主机轮询抢太狠 */

	d[0]  = 0x01U;             /* Detect_enable   = 1 开人脸检测（必须先开才生效） */
	d[1]  = 0x01U;             /* Draw_frame      = 1 检测到人脸画框 */
	d[2]  = 0x01U;             /* Auto_enable     = 1 开自动识别（关键：屏幕识别） */
	d[3]  = (uint8_t)(iv >> 8);/* Auto_interval 高字节 */
	d[4]  = (uint8_t)(iv);     /* Auto_interval 低字节 */
	d[5]  = 0x00U;             /* Uart_enable     = 0 (auto 下此项无效，结果靠主机轮询) */
	d[6]  = 0x00U;             /* Uart_interval */
	d[7]  = 0x00U;
	d[8]  = 0x01U;             /* Backlight_enable = 1 检测到人脸亮背光 */
	d[9]  = 0x0BU;             /* Backlight_delay 3000ms (高字节在前) */
	d[10] = 0xB8U;

	tx510_cmd(TX510_CMD_CFG, d, 11U);
}

void TX510_Init(void)
{
	GPIO_InitTypeDef  gpio;
	USART_InitTypeDef usart;
	NVIC_InitTypeDef  nvic;

	RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1 |
	                       RCC_APB2Periph_AFIO, ENABLE);

	/* PA9 = USART1_TX 复用推挽 */
	gpio.GPIO_Pin   = GPIO_Pin_9;
	gpio.GPIO_Mode  = GPIO_Mode_AF_PP;
	gpio.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_Init(GPIOA, &gpio);

	/* PA10 = USART1_RX 浮空/上拉输入 */
	gpio.GPIO_Pin   = GPIO_Pin_10;
	gpio.GPIO_Mode  = GPIO_Mode_IPU;
	GPIO_Init(GPIOA, &gpio);

	usart.USART_BaudRate            = 115200U;
	usart.USART_WordLength          = USART_WordLength_8b;
	usart.USART_StopBits            = USART_StopBits_1;
	usart.USART_Parity              = USART_Parity_No;
	usart.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
	usart.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
	USART_Init(USART1, &usart);

	USART_ClearFlag(USART1, USART_FLAG_RXNE);
	USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);
	USART_Cmd(USART1, ENABLE);

	nvic.NVIC_IRQChannel                   = USART1_IRQn;
	nvic.NVIC_IRQChannelPreemptionPriority = 1U;
	nvic.NVIC_IRQChannelSubPriority        = 1U;
	nvic.NVIC_IRQChannelCmd                = ENABLE;
	NVIC_Init(&nvic);

	s_rx_head = 0U;
	s_rx_tail = 0U;
	s_evt_head = 0U;
	s_evt_tail = 0U;
	s_busy_cmd = TX510_CMD_NONE;

	/* 帧解析状态清零 */
	s_p_state = 0U;
	s_p_size = 0U;
	s_p_size_cnt = 0U;
	s_p_idx = 0U;
	s_p_sum = 0U;

	/* 模块启动约 1~2s，上电后延时发 D1 打开 auto 模式（覆盖 flash 残留配置），
	 * 让屏幕能正常识别显示。时间戳用主循环 millis()，Task 首次调用时打点。 */
	s_cfg_pending = 1U;    /* 还要发 D1 */
	s_cmd_time = 0U;
}

void TX510_SetResultHandler(TX510_ResultHandler handler)
{
	s_handler = handler;
}

uint8_t TX510_IsBusy(void)
{
	return (s_busy_cmd != TX510_CMD_NONE) ? 1U : 0U;
}

/* ---- USART1 接收中断：只把字节塞进环形缓冲 ---- */
void USART1_IRQHandler(void)
{
	uint8_t d;

	if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
	{
		d = (uint8_t)USART_ReceiveData(USART1);
		USART_ClearITPendingBit(USART1, USART_IT_RXNE);

		if (((s_rx_head + 1U) & (TX510_RX_BUF - 1U)) != s_rx_tail)
		{
			s_rx_buf[s_rx_head] = d;
			s_rx_head = (s_rx_head + 1U) & (TX510_RX_BUF - 1U);
		}
	}
	if (USART_GetFlagStatus(USART1, USART_FLAG_ORE) != RESET)
	{
		/* 清 ORE：先读 SR，再读 DR（F1 标准库规定的顺序） */
		(void)USART1->SR;
		(void)USART1->DR;
	}
}

/* 取一个字节 */
static uint8_t rx_pop(uint8_t *b)
{
	if (s_rx_tail == s_rx_head)
	{
		return 0U;
	}
	*b = s_rx_buf[s_rx_tail];
	s_rx_tail = (s_rx_tail + 1U) & (TX510_RX_BUF - 1U);
	return 1U;
}

/* 入队一个事件 */
static void evt_push(uint8_t cmd, uint8_t result, uint16_t uid)
{
	uint8_t next = (uint8_t)((s_evt_head + 1U) & (TX510_EVT_MAX - 1U));
	if (next == s_evt_tail)
	{
		return;   /* 队列满，丢弃 */
	}
	s_evt_cmd[s_evt_head]    = cmd;
	s_evt_result[s_evt_head] = result;
	s_evt_uid[s_evt_head]    = uid;
	s_evt_head = next;
}

/**
 * 从环形缓冲里找完整且校验正确的返回帧。
 * 逐步状态机：等 EF AA -> ReplyID -> Size(4) -> Data -> Checksum
 * 状态保存在 s_p_* 里跨调用保持：本次没收完的半个帧留到下次继续，
 * 绝不像旧版那样一返回就把半帧扔掉（那正是"识别成功却不开锁"的元凶）。
 * 返回本次解析出的完整帧数。
 */
static uint8_t rx_parse(void)
{
	uint8_t b;
	uint8_t frames = 0U;

	while (rx_pop(&b) != 0U)
	{
		switch (s_p_state)
		{
		case 0U:                                   /* 等帧头 EF */
			if (b == 0xEFU) s_p_state = 1U;
			break;
		case 1U:                                   /* 等帧头 AA */
			if (b == 0xAAU)      s_p_state = 2U;
			else if (b == 0xEFU) s_p_state = 1U;   /* EF EF AA... 还能救回来 */
			else                 s_p_state = 0U;
			break;
		case 2U:                                   /* Reply_MsgID（固定 0x00） */
			s_p_reply_id = b;
			s_p_sum      = b;
			s_p_size     = 0U;
			s_p_size_cnt = 0U;
			s_p_state    = 3U;
			break;
		case 3U:                                   /* Size：4 字节，高字节在前 */
			s_p_size = (s_p_size << 8) | b;
			s_p_sum  = (uint8_t)(s_p_sum + b);
			s_p_size_cnt++;
			if (s_p_size_cnt >= 4U)
			{
				s_p_idx = 0U;
				if (s_p_size == 0U)
				{
					s_p_state = 5U;
				}
				else if (s_p_size > TX510_PAYLOAD_MAX)
				{
					/* 长度离谱 = 帧已经乱了，直接回帧头重新同步 */
					s_p_state = 0U;
				}
				else
				{
					s_p_state = 4U;
				}
			}
			break;
		case 4U:                                   /* Data */
			s_p_data[s_p_idx] = b;
			s_p_idx++;
			s_p_sum = (uint8_t)(s_p_sum + b);
			if (s_p_idx >= s_p_size)
			{
				s_p_state = 5U;
			}
			break;
		case 5U:                                   /* Checksum */
		default:
			if ((b == s_p_sum) && (s_p_size >= 2U))
			{
				uint8_t  cmd    = s_p_data[0];
				uint8_t  result = s_p_data[1];
				uint16_t uid    = 0U;

				if (s_p_size >= 4U)
				{
					uid = (uint16_t)(((uint16_t)s_p_data[2] << 8) | s_p_data[3]);
				}
				(void)s_p_reply_id;

				/* 0xC4 应答：Data(2B)=已注册数量，后面每 2B 一个 Face_id。
				 * 手册里 Size 字段只算 MsgID+Result+Data(=4)，未把 Face_id 计入，
				 * 所以 ID 列表有没有取决于固件；这里尽力解析，读不到就留 0。 */
				if ((cmd == TX510_CMD_QUERY) && (result == 0U) && (s_p_size >= 4U))
				{
					uint8_t i;
					uint8_t n = (uint8_t)uid;   /* 用户数量（人脸不会超过 255） */
					if (n > TX510_MAX_IDS) n = TX510_MAX_IDS;
					s_user_count = (uint8_t)uid;
					for (i = 0U; i < n; i++)
					{
						uint32_t off = 4U + (uint32_t)i * 2U;
						if ((off + 1U) < s_p_size)
						{
							s_user_ids[i] = (uint16_t)(((uint16_t)s_p_data[off] << 8) |
							                          s_p_data[off + 1U]);
						}
						else
						{
							s_user_ids[i] = 0U;   /* 固件没回 ID 列表 */
						}
					}
				}

				evt_push(cmd, result, uid);
			}
			/* 校验错或长度非法：丢弃这一帧，下面统一回到帧头重新同步 */
			s_p_state = 0U;                  /* 一帧结束，重新找帧头 */
			frames++;
			if (frames >= TX510_FRAMES_PER_CALL)
			{
				return frames;               /* 剩下的字节留到下次 Task */
			}
			break;
		}
	}
	return frames;
}

void TX510_Task(uint32_t now)
{
	/* 第一次进入时的时基初始化（Init 里拿不到 millis） */
	if (s_t0 == 0U)
	{
		s_cmd_time = now;
		s_cfg_at = now;             /* 起点，下面按差值判断，避免溢出问题 */
		s_last_poll_ms = now;
		s_t0 = 1U;
	}

	/* 刚发出的命令打时间戳 */
	if (s_stamp_pending != 0U)
	{
		s_stamp_pending = 0U;
		s_cmd_time = now;
	}

	/* 上电延时到点后发一次 D1 打开 auto 模式（覆盖 flash 里可能残留的错误配置），
	 * 恢复模块的屏幕自动识别能力。
	 * 【只发一次】—— D1 是"掉电保存"的配置，模块收到后要写自己的 flash；
	 * 上电阶段重复发、或发得过于频繁，等于反复打断它的启动/写 flash，
	 * 反而可能让摄像头初始化或检测功能异常（屏幕一直显示"未检测到人脸"）。 */
	if ((s_cfg_pending != 0U) && ((now - s_cfg_at) >= TX510_CFG_DELAY_MS))
	{
		s_cfg_pending = 0U;
		tx510_set_auto_mode();
		s_cmd_time = now;
		s_last_poll_ms = now;
	}

	rx_parse();

	/* 命令超时：识别/配置用短超时（无人脸也会立刻回结果，超时说明线/波特率有问题
	 * 或模块没收到命令），注册/删除用长超时（采集要几秒）。超时清 busy 允许重发。 */
	if (s_busy_cmd != TX510_CMD_NONE)
	{
		uint32_t timeout = ((s_busy_cmd == TX510_CMD_VERIFY) ||
		                    (s_busy_cmd == TX510_CMD_CFG) ||
		                    (s_busy_cmd == TX510_CMD_QUERY))
		                   ? TX510_VERIFY_TIMEOUT : TX510_CMD_TIMEOUT;
		if ((now - s_cmd_time) > timeout)
		{
			s_busy_cmd = TX510_CMD_NONE;
		}
	}

	/* 主机轮询识别（刷脸即开的核心）：
	 * 配置已发完、没有命令在等待、距上次轮询已到间隔 -> 发一条 0x12 识别指令。
	 * 模块收到后会回 0x12 结果帧（成功带 ID / 失败 result=01），由下面的派发给回调。 */
	if ((s_cfg_pending == 0U) &&
	    (s_busy_cmd == TX510_CMD_NONE) &&
	    ((now - s_last_poll_ms) >= TX510_POLL_MS))
	{
		s_last_poll_ms = now;
		TX510_SendVerify();
	}

	/* 派发事件到回调 */
	while (s_evt_tail != s_evt_head)
	{
		uint8_t cmd    = s_evt_cmd[s_evt_tail];
		uint8_t result = s_evt_result[s_evt_tail];
		uint16_t uid   = s_evt_uid[s_evt_tail];
		s_evt_tail = (uint8_t)((s_evt_tail + 1U) & (TX510_EVT_MAX - 1U));

		/* 收到对应命令的返回 -> 清 busy；自动识别的返回(cmd=VERIFY)也清 */
		if (cmd == s_busy_cmd || cmd == TX510_CMD_VERIFY)
		{
			s_busy_cmd = TX510_CMD_NONE;
		}
		if (s_handler != 0)
		{
			s_handler(cmd, result, uid);
		}
	}
}
