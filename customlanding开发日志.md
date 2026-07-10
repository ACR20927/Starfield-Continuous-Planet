# Custom Landing Mod — 技术参考框架

> 本文档基于 Starfield.exe (v1.16.244.0) 反汇编验证和运行时游戏日志，按主题系统整理着陆系统的技术结构。
> **最后修订**: 2026-07-11 (Session 11) — 完成 12 个关键函数的完整反编译 (285KB/5640行), 修正了编排器签名等错误, 发现已有降落点的实际机制 (TileCacheLookup 决定路径而非 PlayerFastTravel)
> 所有结论均已通过运行时日志验证，未验证的假设会明确标注 [未验证]。

---

## 1. 着陆编排器 (Orchestrator)

### 1.1 函数签名

| 字段 | 值 |
|------|-----|
| RVA | 0x017DEC70 |
| 大小 | 1438 字节, 361 条指令 |
| 序言 | `48 89 5C 24 10` (mov [rsp+0x10], rbx, 5 字节) |
| 功能 | 队列化着陆参数到 landing manager |

**参数布局** (已通过反汇编验证):

```
rcx  = 输出缓冲指针 (调用者分配)
edx  = landing_target_id (PNDT Planet Form ID, 32位)
r8   = 位置数据指针 (16字节, 两个 double) — **当前版本不再从这级 hook**
r9d  = 标志 (32位, 传给监听器通知)
```

**关键反汇编证据** (调用点 0x01689400-0x01689434, 调用者 0x01689370):

```asm
0x01689400: C5 FB 10 4B 40     vmovsd xmm1, [rbx+0x40]
0x01689405: C5 FB 10 43 48     vmovsd xmm0, [rbx+0x48]
0x0168940A: C5 FB 11 45 80     vmovsd [rbp-0x80], xmm0   ; [rbp-0x80] = [rbx+0x48]
0x0168940F: C5 FB 11 4D 88     vmovsd [rbp-0x78], xmm1   ; [rbp-0x78] = [rbx+0x40]
0x0168942A: 4C 8D 45 80        lea r8, [rbp-0x80]        ; r8 = &struct
0x0168942E: 8B 96 90 0C 00 00  mov edx, [rsi+0xC90]      ; edx = landing_target_id
0x01689434: E8 37 58 15 00     call 0x017DEC70           ; orchestrator
```

### 1.2 内部流程 (13 步, 通过完整反编译验证)

| 步骤 | RVA | 调用 | 功能 |
|------|-----|------|------|
| 1 | 0x017DECA5 | `call 0x017E0490` | setup / lock |
| 2 | 0x017DECB7 | `call 0x01A6BD50` | landing_manager method |
| 3 | 0x017DECF4 | `call 0x028CCC40` | LISTENER_NOTIFY (第1次) |
| 4 | 0x017DED1D, 0x017DED40 | `call 0x0050A840, 0x00517D60` | setup |
| 5 | 0x017DED85 | `call 0x02116840` | landing_manager method |
| 6 | 0x017DEDF9 | `call 0x017DEC00` | helper |
| 7 | **0x017DEE5B** | **`call 0x078B030`** | **BuildLandData — r9=[rsp+0x50] (从 r8 拷贝)** |
| 8 | 0x017DEE6B, 0x017DEE7A | `call 0x003C6980, 0x00B20C00` | setup |
| 9 | 0x017DEF9B | `call 0x00789850` | computation |
| 10 | 0x017DF07A, 0x017DF0DE, 0x017DF131 | `call 0x028CCC40 x3` | LISTENER_NOTIFY (3次) |
| 11 | **0x017DF168** | **`call 0x01A67830`** | **SWAP — [rsp+0x50] → landing_manager+0xa08** |
| 12 | 0x017DF174 | `call 0x01A5F240` | cleanup |
| 13 | 0x017DF1BB, 0x017DF1D7, 0x017DF1E8 | `call 0x00384600 x3` | cleanup |

orchestrator hook 在第 7 步 (LAT/LON CORE) 之前替换 r8, 理论上有效。但实际方案改为在更高层级 hook。

### 1.3 直接调用者 (7 个)

通过 E8 rel32 调用指令搜索找到:

| # | 调用点 | 函数起点 | 功能 | 大小 |
|---|-------|---------|------|------|
| 1 | 0x00C68FD9 | 0x00C68B60 | 着陆参数设置 | 2456字节, 42个调用 |
| 2 | 0x00C7BEE1 | 0x00C7BBE0 | awpb handler 内部 | 154字节 |
| 3 | 0x0155ED0A | 0x0155EC60 | 循环处理 (x2 调用) | - |
| 4 | 0x0155EE45 | 0x0155EC60 | 同上 | - |
| 5 | 0x01689434 | 0x01689370 | StarMapMenu 数据模型着陆点处理 | 1935字节, 33个调用 |
| 6 | 0x016BC5A6 | **0x016BBDE0** | **主着陆流程** | 2309字节, 57个调用 |
| 7 | 0x017C6BCA | 0x017C6880 | 直接着陆路径 | 1194字节, 14个调用 |

**awpb handler (0x00C7B880)** 有 0 个直接调用者 — 通过间接/虚函数调用。

### 1.4 直接着陆路径的 Branch A/B

`0x017C6880` (直接着陆路径) 有两分支结构:

```
0x017C6880 (1194字节)
├── Branch A (有行星索引):
│   ├── 0x017C6BCA: call ORCH (0x017DEC70)
│   └── 0x017C6BDx: call 0x01897ED0 (POST_ORCH_TRIGGER)
│
└── Branch B (无行星索引, body_index==0):
    ├── 手动构建 swap struct (默认值 → 坐标系统数据覆盖)
    ├── 0x017C6CCE: call SWAP (0x01A67830)  ← 直接交换, 绕过 orchestrator
    └── 使用 landing_manager+0xa08
```

**验证**: Branch B 判断条件为 `test ebx, ebx` (ebx = [landing_manager+0x80], body_index)
- body_index == 0 → Branch B (无数据路径)
- body_index != 0 → Branch A (正常路径)

**注意**: 当前主着陆流程 hook (0x016BBDE0) 不覆盖直接着陆路径 (0x017C6880)。若游戏通过直接着陆路径执行着陆，hook 不会触发。已预留 orchestrator hook 作为兜底。

---

## 2. 位置数据与 Swap 函数

### 2.1 r8 位置数据格式 [已验证]

r8 指向 16 字节位置数据 (两个 double)。

通过运行时验证确认 **顺序为 [lon, lat]**:
- `r8[0]` (偏移 +0x00) = **经度** (弧度表示, 详见 §12.4)
- `r8[8]` (偏移 +0x08) = **纬度** (弧度表示)

### 2.2 Swap 函数 (0x01A67830)

| 字段 | 值 |
|------|-----|
| RVA | 0x01A67830 |
| 大小 | 752 字节 |
| 序言 | `48 89 5C 24 08` (mov [rsp+8], rbx, 5 字节) |
| 功能 | 原子交换 0x96 字节着陆参数到 landing_manager+0xa08 |

### 2.3 Swap 结构字段 (0x96 字节)

| 偏移 | 类型 | 字段 |
|------|------|------|
| +0x00 | double | 经度 (弧度) |
| +0x08 | double | 纬度 (弧度) |
| +0x28 | double | lat_metadata |
| +0x30 | dword | lat_type |
| +0x34 | double | lon_metadata |
| +0x3c | dword | lon_type |

**已验证**: 只覆盖 +0x28/+0x34 (metadata) 不改变实际着陆位置; 必须修改 +0x00/+0x08 (位置数据)。

### 2.4 Landing Manager

| 字段 | 值 |
|------|-----|
| 全局对象 RVA | 0x05F43230 |
| 队列参数偏移 | +0xa08 (swap 目标) |
| 其他偏移 | +0x80 (传给 POST_ORCH_TRIGGER) |

---

## 3. Tile 生成链

### 3.1 调用链概览 (已通过反汇编 + 交叉引用验证)

```
Orchestrator (0x017DEC70) step 7  [call site 0x017DEE5B, 在 orchestrator 1438字节范围内]
    └── BuildLandData (0x078B030)  [4个直接调用者, 见下表]
         └── GenerateTileData (0x00789CE0)  [2个调用者: 自递归 + BuildLandData]
              ├── CreateNewTile (0x0078A120)  [2个调用者, 都在 GenerateTileData 内]
              │    └── PlanetWorldCreator (0x007B6360)
              └── TileBuildHelper (0x0078A5B0)  [2个调用者, 都在 GenerateTileData 内]
                   ├── PlanetWorldCreator (0x007B6360)  ← 第一个操作
                   └── BuildLandData (0x078B030)  ← 递归回 BuildLandData!
```

**重要发现**: BuildLandData 是递归的! 调用链形成循环:
`BuildLandData → GenerateTileData → TileBuildHelper(0x0078A5B0) → BuildLandData`

这说明 tile 生成是递归的 — 可能是处理子区域或 LOD 层级。

(验证方法、BuildLandData 调用者表等详见 Session 1-8 原日志)

### 3.2 BuildLandData (0x078B030)

| 字段 | 值 |
|------|-----|
| 大小 | 2906 字节, 679 条指令, 38 个调用 |
| 功能 | tile 数据构建主入口, 协调所有 tile 数据生成 |
| 调用者 | 4 个直接调用者 (见 3.1) |

**签名** (已验证):

```
rcx  = global_ptr
rdx  = output_buf
r8d  = landing_target_id (PNDT Planet Form ID)
r9   = latlon_struct_ptr (16字节位置数据)
```

(详细结构分析、复合键构造、TileCacheLookup 等详见 Session 1-8 原日志)

### 3.3 landing_target_id

**本质**: PNDT (Planet) Form ID (form type 0xBA=186)

- 不是坐标派生的 ID
- 不是 POI ID
- POI 数组元素 +0x48 存储的是 Planet Form ID 引用 (POI 所在行星)

**数据流链**:

```
POI array +0x48
    → [rcx+0x6e8]
        → [rdi+0xa14]
            → [rsi+0x6f0]
                → [rsi+0xc90]  ← orchestrator 在此读取 edx
```

**赋值点**: 0x01680A6B (`mov [rsi+0xc90], r15d`, 源 `[r15+0x6f0]`) — 在 starmap/POI 选择流程中, orchestrator 执行之前。

**landing_target_id=0** 是有效值, 表示 "无 POI / 默认" (当 POI 元素标志 `[+0x64]==1` 时)。

---

## 4. 控制台命令系统

### 4.1 命令表

| 字段 | 值 |
|------|-----|
| RVA | 0x05EB1050 |
| 条目数 | 584 (0x248+1) |
| stride | 0x58 字节 |

### 4.2 SCRIPT_FUNCTION 结构 (0x58 字节)

| 偏移 | 类型 | 字段 |
|------|------|------|
| +0x22 | uint16 | numParams |
| +0x28 | ptr | params (指向 SCRIPT_PARAMETER 数组, 可为 NULL) |
| +0x30 | ptr | executeFunction |
| +0x38 | ptr | compileFunction |

### 4.3 SCRIPT_PARAMETER 结构 (0x10 字节)

| 偏移 | 类型 | 字段 |
|------|------|------|
| +0x00 | char* | paramName |
| +0x08 | uint32 | paramType (0=string, 1=int, 2=float) |
| +0x0C | uint32 | optional |

### 4.4 executeFunction 双调用路径

**Dispatch 函数**: 0x0C8BD7D
- `r12 = [rdx+0x58]` = ScriptData (→ a_args)
- `rbx = rdx` = a_script
- `rsi = r9` = a_obj1
- `rdi = rcx` = context

**路径选择** (dispatch 0x0C8C531): 由 `compileFunction` 低字节决定。

| 路径 | 条件 | 调用约定 | ReturnAddress | 状态 |
|------|------|---------|--------------|------|
| **Path A** | compile != 0 | 仅 rcx=&struct[rbp-0x50], handler 读垃圾 rdx/r8/r9 | 0x0C8C53E | 不可用 |
| **Path B** | compile == 0 | 标准 x64 8参数, 匹配 handler 签名 | 0x0C8C568 | **已验证** |

### 4.5 命令查找函数 (0x0C16380)

- opcode = 0x100 + slot_index
- 使用命令表 @ 0x5EB1050
- 584 条目 (0x248+1), stride 0x58 字节

### 4.6 注册新命令 (当前实现)

**slot 选择条件** (已验证):
- `used[i] == false`
- `functionName` 非空
- `executeFunction` 非空
- `compileFunction == nullptr` (确保 Path B)
- `numParams == 2`

**注册时** (已验证):
- 保留原 `compileFunction` (必须为 0/null 才能走 Path B)
- 设置 `cmd.params = cpm_set_params` (SCRIPT_PARAMETER 数组, type=2=float)
- 设置 `cmd.numParams = 2`
- 设置 `cmd.executeFunction = CpmSet_Handler`

### 4.7 ScriptData 格式 (已验证)

通过运行时诊断 dump 确认 `a_args` 在 `cpm_set 40 130` 时的格式:

```
a_args[0:16] = 03 01 0C 00 02 00 7A 00 00 20 42 7A 00 00 02 43

[0-1]  opcode (uint16): 0x0103 (slot 3)
[2-3]  length (uint16): 0x000C = 12
[4-5]  numParams (uint16): 0x0002 = 2
[6]    type/info byte: 0x7A
[7-10] 第一个 float: 00 00 20 42 = 40.0f (纬度)
[11]   padding/separator: 0x7A
[12-15] 第二个 float: 00 00 02 43 = 130.0f (经度)
```

**解析代码**:
```cpp
const auto* raw = reinterpret_cast<const uint8_t*>(a_args);
lat_deg = *reinterpret_cast<const float*>(raw + 7);
lon_deg = *reinterpret_cast<const float*>(raw + 12);
```

---

## 5. Hook 实现 (当前方案)

### 5.1 策略对比

| 方案 | Hook 点 | 优点 | 缺点 | 状态 |
|------|---------|------|------|------|
| A: Python Mod | swap call site 0x017DF168 | 改动最小 | SFSE 已占用该位置 | 不可行 |
| B1: swap hook | swap 入口 0x01A67830 | 叶子函数 | tile 在 swap 之前创建 | 已废弃 |
| B2: orchestrator hook | orchestrator 0x017DEC70 | 在 lat/lon core 之前 | Branch B 绕过, 层级不够高 | 兜底保留 |
| **B3: 主着陆流程 hook** | **0x016BBDE0** | **最高层级, 覆盖 tile + 着陆** | 暂无 | **当前方案** |

### 5.2 当前实现 (Main Landing Flow Hook)

**Hook 函数**: `HookLandingFlow(rcx)`
- `rcx` = context 对象指针
- 在 context 对象中直接修改 `[rcx+0x12a8]` (16字节位置数据)
- 将位置数据改为自定义经纬度 (弧度缩放值)
- 原始函数后续所有处理 (包括 tile 生成、swap、着陆传送) 都使用修改后的坐标

**Trampoline 布局**:

```
内存布局:
  fn entry (0x016BBDE0):
    原始: 40 55 53 56 57           (push rbp; push rbx; push rsi; push rdi)
    hook: E9 rel32 (5字节JMP)  →  HookLandingFlow

  trampoline (手动, 32字节):
    偏移 0-4:   复制原始 5 字节序言 (40 55 53 56 57)
    偏移 5-10:  FF 25 00 00 00 00  (jmp qword [rip+0])
    偏移 11-18: fn+5 的绝对地址
```

**Hook 流程**:
1. `SFSE::AllocTrampoline(8192)` — 请求 trampoline 空间
2. `trampoline.allocate(64)` — 分配两份 32 字节
3. 两份 trampoline (主着陆流程 + orchestrator 兜底)
4. `trampoline.write_branch<5>(fn_addr, hook_addr)` — 安装 hook

### 5.3 位置数据写入

```cpp
// 当前实现 (已验证):
constexpr double DEG_TO_RAD = PI / 180.0;
pos[0] = target_lon_deg * DEG_TO_RAD;  // [rcx+0x12a8] 经度
pos[1] = target_lat_deg * DEG_TO_RAD;  // [rcx+0x12a8] 纬度
```

这个 `× π/180` 是将用户输入的"度"转换为游戏坐标系的**缩放因子**。原始值 (如 New Atlantis: 44.709901, 30.476723) 是游戏坐标系单位。

### 5.4 第二层拦截 (Orchestrator Hook) — 已启用

Orchestrator hook (0x017DEC70) 已启用，用于拦截直接着陆路径 (0x017C6880) 的 orchestrator 调用。

**工作原理**: 当通过 `cpm_go` 直接调用 0x017C6880 时，主着陆流程 hook (0x016BBDE0) 不会触发（0x017C6880 不经过主着陆流程）。orchestrator hook 在此拦截 r8 参数（16字节 lon/lat doubles），替换为自定义坐标。

**签名** (通过完整反编译验证):
```cpp
using OrchestratorFn = void* (*)(void* rcx, uint32_t edx, void* r8, uint32_t r9d);
```
签名只有 4 个寄存器参数 (rcx, edx, r8, r9d)，**没有栈参数**。此前文档所述的 6 参数签名是错误的 [已修正]。

**双重 hook 安全性**: 当通过星图正常降落时，主着陆流程 hook 先修改 [rcx+0x12a8]，数据拷贝到栈上传给 orchestrator 的 r8，orchestrator hook 再次替换 r8（幂等操作，值相同）。

### 5.5 TriggerLanding 工作线程方案（v2 修复死锁）

**根因**: 0x017C6880 内部有两个无条件 spin-wait 循环（RVA 0x017C6A30, 0x017C6B10），在 Branch A/B 判断**之前**排空任务队列。使用纯 `pause` 忙等，无 Sleep/Yield/超时。从主线程（控制台命令）调用时，主线程被 spin-wait 阻塞 → 无法处理异步任务 → 任务状态永远保持 1 → **死锁**。

**0x017C6880 关键结构**:
- 两个 spin-wait 循环在 Branch A/B 之前执行（无条件）
- Branch A/B 判断点: RVA 0x017C6B8F (`body_index != 0` → Branch A 调用 orchestrator)
- Orchestrator 调用: RVA 0x017C6BCA
- SWAP 调用: RVA 0x017C6CCE
- 无静态调用者——仅通过运行时任务调度系统调用

**解决方案**: 从独立工作线程调用 0x017C6880，主线程保持空闲处理任务队列：
- `TriggerLanding()` 使用 `CreateThread()` 创建工作线程
- 工作线程用 `__try/__except` SEH 保护，防止访问违规崩溃进程
- 重入保护: `g_landing_in_progress` 原子标志防止并发调用
- 工作线程完成后自动清除标志

### 5.6 Branch B 覆盖分析

当前主着陆流程 hook 只覆盖 `0x016BBDE0` 路径。直接着陆路径 `0x017C6880` 的 Branch B:
- 绕过 orchestrator
- 不走主着陆流程
- **当前不被 hook 覆盖**

若钓鱼出现的此路径着陆, 需启用 orchestrator hook (覆盖 Branch A) 或额外 hook swap (覆盖 Branch B)。

---

## 6. 事件系统

### 6.1 UI 层事件源

| 函数 RVA | 字符串引用 | 功能 |
|---------|-----------|------|
| 0x0168D370 | `StarMapMenu_SelectedLandingSite` | BSTGlobalEvent 事件源 (459字节, 8个调用) |
| 0x0168DD70 | `StarMapMenu_LandingInputInProgress` | BSTGlobalEvent 事件源 (459字节, 8个调用) |

这些是事件源 (event source), 不是处理函数。它们调用:
- `0x028CBA80` — 注册事件名
- `0x0038C8E0` — 获取事件源管理器
- `0x002D2640` — 派发事件到订阅者

### 6.2 LISTENER_NOTIFY (0x028CCC40)

| 字段 | 值 |
|------|-----|
| 大小 | 157 字节 |
| 功能 | 纯事件分发器 |
| 机制 | 遍历 `[rcx+0x50]` 数组, 调用虚方法 `[rax+0x10]` |

**不是 tile 创建函数** — 只遍历 manager 的 listener 数组, 调用 data object 的虚方法。但 tile 创建可能在 listener 通知期间发生 (在 swap 之前), 使 swap hook 无效。

### 6.3 POST_ORCH_TRIGGER (0x01897ED0)

| 字段 | 值 |
|------|-----|
| 大小 | 434 字节 |
| 调用数 | 4 个 |
| 位置 | awpb 和 direct landing 两条路径中, orchestrator 之后调用 |

**内部调用**:
- `0x00D681E0` (edx = landing_manager+0x80) → `0x00D683E0` (相机/天气/边界更新, **非 tile 生成**)
- 虚方法 `[rax+0x248]` 和 `[rax+0x2e8]`

### 6.4 完整事件链

```
玩家操作: 星图选点 → 按 X 降落
       │
       ▼
1. UI 层 (BSTGlobalEvent 事件源):
   0x0168D370 (StarMapMenu_SelectedLandingSite) ──派发事件──┐
   0x0168DD70 (StarMapMenu_LandingInputInProgress) ────────┤
                                                             │
       ▼ ←─────────────────────────────────────────────────┘
2. 事件接收者 (sink):
   0x01689370 — StarMapMenu 数据模型着陆点处理
       │
       ▼
3. 着陆流程:
   ├── 0x016BBDE0 (主着陆流程, 2309字节) ← **HOOK 点**
   │   ├── 0x023FF640 (BOUNDARY_HELPER)
   │   ├── 0x028CCC40 (LISTENER_NOTIFY)
   │   └── 0x017DEC70 (ORCH)
   │
   └── 0x017C6880 (直接着陆路径, 1194字节)
       ├── Branch A: ORCH → POST_ORCH_TRIGGER
       └── Branch B: 手动 swap (绕过 ORCH)
```

---

## 7. 当前状态与已验证结论

### 7.1 已实现且已验证

- ✅ **主着陆流程 hook (0x016BBDE0)** — 在 context 对象 `[rcx+0x12a8]` 层修改坐标，覆盖 tile 生成 + 着陆传送
- ✅ **Orchestrator hook (0x017DEC70)** — 已启用，拦截 r8 位置数据，支持 `cpm_go` 自动触发降落
- ✅ **直接着陆路径调用 (0x017C6880)** — 无参数函数，从全局状态获取数据，`cpm_go` 直接调用触发完整降落流程
- ✅ **控制台命令系统**: `cpm_set`, `cpm_go`, `cpm_on`, `cpm_off`, `cpm_status`
- ✅ **Path B 调用路径验证**: `compile==0`, `ReturnAddress=0x0C8C568`
- ✅ **ScriptData 格式**: `numParams=2`, `float[+7/+12]`
- ✅ **坐标系统验证**: `[rcx+0x12a8]` 格式为 `[lon, lat]`, 写入时需 `× π/180`
- ✅ **着陆位置修改**: 自定义经纬度降落正常工作
- ✅ **BOUNDARY_HELPER / 主着陆流程** 反汇编完成

### 7.2 待实现/待验证

| 项目 | 说明 | 状态 |
|------|------|------|
| `cpm_explore` 飞船传送 | 着陆后飞船送回原始坐标, 需要 lat/lon→世界坐标转换 | 🔲 |
| Branch B 覆盖 | 直接着陆路径绕过当前 hook, 需启用 orchestrator hook 或 swap hook | 🔲 |
| 坐标单位精确含义 | `×π/180` 是缩放因子, 但原始坐标 (44.7, 30.5) 的实际含义未完全确定 | 🔲 |
| CreateNewTile 缓存分支 | 是否有时跳过 PlanetWorldCreator | 🔲 |
| global1/global2 常量值 | 复合键计算中的两个全局常量 | 🔲 |
| r15+0x30 派生关系 | 坐标系统指针是否由入口 r8 派生 | 🔲 |

### 7.3 已验证的游戏日志证据

**Path B 验证**:
```
ReturnAddress = 0x7FF7A380C568 (Path B confirmed)
```

**MainLandingFlow hook 验证**:
```
MainFlowHook #1: ctx[0x12a8] 44.709901,30.476723 -> 0.698,2.269
```

**坐标修改验证** (cpm_set 40 130):
```
cpm_set: lat=40 lon=130
MainFlowHook: ctx[0x12a8] -> (lon=40×π/180=0.698, lat=130×π/180=2.269)
着陆在 (40°N, 130°E) 附近 ✓
```

---

## 8. 关键地址速查

| 名称 | RVA | 说明 |
|------|-----|------|
| **主着陆流程** | **0x016BBDE0** | **hook 点 (星图降落路径)** |
| **直接着陆路径** | **0x017C6880** | **cpm_go 调用目标 (无参数)** |
| Landing Orchestrator | 0x017DEC70 | hook 点 (拦截 r8 位置数据) |
| Swap Function | 0x01A67830 | 原子交换 0x96 字节 |
| Direct Landing Path | 0x017C6880 | Branch B 绕过 |
| Hook Call Site (废弃) | 0x017DF168 | 已被 SFSE 改写, 不可用 |
| Global Landing Manager | 0x05F43230 | 队列参数在 +0xa08 |
| BuildLandData | 0x078B030 | tile 数据构建主入口 |
| GenerateTileData | 0x00789CE0 | 递归生成 tile |
| CreateNewTile | 0x078A120 | 创建新 tile |
| TileBuildHelper | 0x0078A5B0 | GenerateTileData 第二路径 |
| PlanetWorldCreator | 0x007B6360 | 创建/命名 PlanetWorld |
| BiomeSelector | 0x0077FC20 | 用坐标选择 biome |
| ResourceSelector | 0x0077F900 | 查找 resource/marker |
| CoordConverter | 0x0078D370 | 坐标转换 |
| TileCacheLookup | 0x00AD30A0 | 用网格索引查找 tile 缓存 |
| Command Table | 0x05EB1050 | 584 条目, stride 0x58 |
| dispatch | 0x0C8BD7D | Path A/B 选择 |
| Path Selection | 0x0C8C531 | compileFunction 低字节决定 |
| LISTENER_NOTIFY | 0x028CCC40 | 事件分发器 |
| POST_ORCH_TRIGGER | 0x01897ED0 | orchestrator 后触发 |
| POI Selection | 0x016E7000 | 最近 POI 选择 |
| ConsoleLog Ptr | 0x061DF7A0 | ConsoleLog** |
| ConsoleLog::VPrint | 0x01EAA980 | 控制台输出 |
| Boundary Detection | 0x013FE730 | 玩家 4D 位置检测 |

---

## 9. 构建与部署

### 9.1 项目结构

```
customlanding/
├── CMakeLists.txt              # CMake 配置
├── vcpkg.json                  # vcpkg 依赖
├── vcpkg-configuration.json
├── build.bat                   # 构建+部署脚本
├── .gitignore                  # 忽略 build/, .dll, .obj 等
├── customlanding开发日志.md     # 本文档
├── src/
│   ├── main.cpp                # SFSE 插件入口
│   ├── Addresses.h             # RVA 地址常量
│   ├── LandingHook.h           # Hook 声明 + LandingState 结构
│   ├── LandingHook.cpp         # 主着陆流程 hook + orchestrator 兜底
│   ├── ConsoleCommands.h       # 命令声明
│   └── ConsoleCommands.cpp     # cpm_set/on/off/status 命令
├── external/
│   ├── CommonLibSF/            # junction → continuousplanet/external/CommonLibSF
│   └── spdlog/                 # spdlog 源码 (v1.14.1)
└── build/                      # 编译输出 (gitignore)
```

### 9.2 构建命令

```bat
call "D:\Visual Studio\VC\Auxiliary\Build\vcvars64.bat"
cmake -B build -S . -G "Ninja Multi-Config"
cmake --build build --config Release
copy build\Release\customlanding.dll Data\SFSE\Plugins\
```

### 9.3 部署

- 目标: `Data\SFSE\Plugins\customlanding.dll`
- 需游戏重启加载
- 通过 `sfse_loader.exe` 启动游戏

### 9.4 控制台命令

| 命令 | 功能 | 示例 |
|------|------|------|
| `cpm_set <lat> <lon>` | 设置目标经纬度 (度) 并启用 | `cpm_set 40 130` |
| `cpm_go <lat> <lon>` | 设置坐标并立即触发降落 | `cpm_go 40 130` |
| `cpm_on` | 启用覆盖 | |
| `cpm_off` | 禁用覆盖 | |
| `cpm_status` | 显示当前状态 (经纬度, 调用次数) | |



### 9.5 版本管理

```bash
cd D:\steam\steamapps\common\Starfield\customlanding
git add src/ customlanding开发日志.md CMakeLists.txt
git commit -m "描述改动"
git log --oneline
```

### 9.6 构建注意事项

1. **编译器**: 必须用 MSVC (vcvars64.bat), MinGW 有兼容问题
2. **环境变量**: vcvars64.bat 设置后在同一命令行继续构建
3. **CMake**: 需 3.30+ (VS2026 内置 4.2.3)
4. **INCLUDE/LIB**: VS2026 的 vcvars64.bat 可能有 bug (不设置环境变量), 需手动设置:
   ```bat
   set INCLUDE=D:\Visual Studio\VC\Tools\MSVC\14.50.35717\include;C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\ucrt;...
   ```
5. **PCH**: 不用 `/FI`, 在源文件中直接 `#include "SFSE/Impl/PCH.h"`
6. **中文编码**: 添加 `/utf-8` 编译选项

---

## 10. 坐标系统详解 (本 Session 验证)

### 10.1 `[rcx+0x12a8]` 格式

通过运行时日志确认:

| 测试 | pos[0] (经度) | pos[1] (纬度) | 说明 |
|------|-------------|-------------|------|
| 原始值 (New Atlantis) | 44.709901 | 30.476723 | 游戏坐标系单位 |
| `cpm_set 40 130` 写入 | 0.698 | 2.269 | `40×π/180`, `130×π/180` |
| 实际着陆效果 | ~40°N | ~130°E | 用户确认位置正确 |

**关键发现**:
- `[rcx+0x12a8]` 存储的是 **游戏坐标系单位**, 不是度也不是弧度
- 用户的"度"通过 `× π/180` 缩放后匹配游戏坐标系
- 原始值 44.709901 经缩放 `× 180/π ≈ 2561°` — 但这不是真实经纬度, 而是投影坐标
- 格式顺序为 **`[经度, 纬度]`** (与 continuousplanet 的 `[lat, lon]` 假设相反)

### 10.2 写入方式

```cpp
// 已验证:
constexpr double DEG_TO_RAD = 3.14159265358979323846 / 180.0;
pos[0] = target_lon_deg * DEG_TO_RAD;  // 经度 → 游戏单位
pos[1] = target_lat_deg * DEG_TO_RAD;  // 纬度 → 游戏单位
```

### 10.3 主着陆流程 (0x016BBDE0) 数据流

```
rcx = context 对象
  │
  ├── [rcx+0x1290] flags1
  ├── [rcx+0x1294] landing_target_id
  ├── [rcx+0x12a8] pos16 = [经度, 纬度]  ← HOOK 修改这里
  ├── [rcx+0x12b8] flags
  │
  ├── vmovups [rbp-0x78], [r14+0x12a8]    ; 拷贝到栈
  ├── lea r8, [rbp-0x78]                   ; 传给 orchestrator
  ├── call ORCHESTRATOR                    ; tile 生成 + swap
  │
  └── 着陆后处理:
        ├── [rbp+0xc8]==0 → 正常事件分发
        └── [rbp+0xc8]!=0 → 替代路径 (0x14215f4d0)
```

---

## 11. 着陆动画研究与限制

### 11.1 着陆动画触发点（未找到）

`cpm_set` 触发的着陆流程包含:
1. **加载画面** (`LoadingMenu`) — tile 生成期间显示, 由 C++ 层 `0x022C9300` 事件分发触发
2. **着陆动画** — 飞船从太空下降的镜头, 在加载完成后播放
3. **玩家出现在驾驶座上**

着陆动画的触发点经过以下途径搜索均未找到:
- 主着陆流程 `0x016BBDE0` (2309字节, 57个子调用) — 后编排器代码仅为事件分发, 无动画控制
- 编排器 `0x017DEC70` — 纯 tile 生成 + swap
- StarMapMenu sink `0x01689370` — 直接调编排器 + 事件分发
- 事件分发 `0x022C9300` — 仅分发 LandingEvent, 由订阅者处理动画
- Papyrus 脚本 (`OnShipLanding` 事件, `BELandingQuestScript`) — 仅响应状态变化, 不控制镜头
- 外网搜索 — 所有请求均被网络封锁, 无法访问 mod 论坛

**结论**: 着陆动画很可能由引擎渲染层的相机系统或 Scaleform SWF 控制, 不在 C++ hook 可拦截的路径上 [未验证]。

### 11.2 两种降落方式

星空中存在两种降落行为:

| 方式 | 触发条件 | 表现 | tile 状态 |
|------|---------|------|----------|
| 降落到新地点 | 选择未探索的坐标点 | 完整着陆动画, 玩家在驾驶座上 | 需要新生成 |
| 快速移动到已有降落点 | 选择已发现的坐标点 | 无动画, 玩家在飞船旁 | 已存在 |

**关键差异**: 两种方式走不同的事件路径:
- **新着陆点**: `StarMapMenu_SelectedLandingSite` → 编排器/主着陆流程 → tile 生成 → `Spaceship::LandingEvent` → 着陆动画 → 玩家在驾驶座
- **已有降落点**: `PlayerFastTravel::Event` → `BGSPlanet::Manager::MoveToNode` → 直接放置玩家到地面, 无动画

`BGSPlanet::Manager::MoveToNode` (RTTI ID: 794880) 可能是跳过动画的关键函数 — 它将玩家直接移动到行星表面的指定节点, 不经过编排器, 不触发着陆动画 [未验证]。

**对 cpm_set 的影响**: `cpm_set` 每次降落到不同的自定义坐标, tile 需要新生成, 必然走 `StarMapMenu_SelectedLandingSite` 路径触发完整着陆动画。要跳过动画, 需要先确保 tile 已存在 (通过编排器生成), 然后调用 `PlayerFastTravel::Event` 或 `BGSPlanet::Manager::MoveToNode` 将玩家直接放置到坐标 [未验证]。

**Fast Travel 路径关键函数 (从 CommonLibSF VTABLE ID 定位)**:
- `PlayerFastTravel::Event::GetEventSource` — REL::ID(153668), 触发快速旅行事件
- `BGSPlanet::Manager::MoveToNode` — REL::ID(380696), 直接移动玩家到行星表面节点
- `BGSPlanet::Manager::ShiftToTask` — REL::ID(380698)

**FastTravel Handler 追踪失败**: 通过 RTTI 找到了 `BSTEventSink<PlayerFastTravel::Event>` 的 TypeDescriptor (RVA `0x05B7B038`) 和 3 个 Complete Object Locator，但这些 COL 没有对应的 vtable 引用，说明该 sink 的 `ProcessEvent` 实现是运行时动态生成的，不在静态二进制中。无法通过静态反汇编定位 FastTravel 处理函数 [已验证]。

**实际"已有降落点"机制**: StarMapMenu sink (0x01689370) 反汇编显示，TileCacheLookup (0x00AD30A0) 在编排器之后被调用：
```
0x01689536: call TileCacheLookup   ← 查 tile 缓存
0x0168953B: test rax, rax
0x0168953E: je 跳过                ← 未命中 → 正常路径
0x01689540: mov rdi, [rax]        ← 缓存命中 → 取缓存数据
...
0x0168957C: mov rax, [rdi+0x2b0]  ← 检查缓存 tile 数据
0x01689583: test rax, rax
0x01689586: je 0x01689593          ← 无数据 → 正常路径
0x01689588: mov edi, [rax+0x28]
0x0168958B: test edi, edi
0x0168958D: jne → 0x0168966D      ← 有标志 → 跳转到"已探索"路径
```

"已探索"路径 (0x0168966D) 使用不同事件源调用 `0x022C9300` 事件分发，该事件源上没有着陆动画订阅者 [未验证]。

**这与日志 §11.2 中"已有降落点走 PlayerFastTravel::Event"的说法矛盾**。目前的反汇编证据指向 TileCacheLookup 结果控制路径，而非 PlayerFastTravel 事件。后者缺乏任何可验证的代码路径 [需运行时验证]。

**其他有关事件**:
- `ShipHud_Land` — 从飞船驾驶舱触发的着陆 UI 事件
- `ExtraForcedLandingMarker` (kForcedLandingMarker, 0xA0) — 标记强制着陆点的附加数据
- `HighProcessData::FADE_STATE::kTeleportIn/Out` — 传送时的淡入/淡出状态
- `FlightLandingHandler`, `SpaceshipLandingFinishedHandler` — 着陆阶段处理函数 (仅 RTTI ID, 无实现)

### 11.3 本地存在的动画相关资源

- `landinganimationreloadedplus.esm` (7KB) + `.ba2` (49KB) — 修改着陆动画的 mod, 包含 GLOB/QUST/MESG 等记录 [未解析]
- `TestLandingPlatformAnimation.psc` — 测试脚本, 监听 `OnAnimationEvent`
- `LandingZoneTriggerScript.psc` — 监听 `OnShipLanding` 事件
- `sq_shiptechlanding_playerscript.psc` — 监听 `OnHomeShipSet`

---

## 12. 已废弃的命令与方案

### 12.1 无效的控制台命令 (零售版本)

以下命令在零售版本中无效, 是开发版本 stub:

| 命令 | 说明 |
|------|------|
| `lop` | 无效果 |
| `LandOnPlanetMarker` | 无效果 |
| `lopb` | 无效果 |
| `settestplanetandbiome` | 无效果 |
| `poc 0 0` | 导致崩溃 (无效 cell 坐标) |

### 12.2 awpb 命令的限制

`awpb` (AddWorldSpaceToPlanetBiome, handler 0x00C7B880, 5参数: planet, worldspace, biome, lat, lon):
- 只关联 overlay template 与 planet biome
- 不创建新 tile worldspace
- lat/lon 参数决定 biome lookup, 不是着陆位置
- 不能用于边界穿越 tile 加载

### 12.3 星图限制

- Starfield 每次着陆只生成一个行星表面 tile (≈3km×3km)
- 相邻 tile 在着陆触发前不存在
- 星图不允许选择离当前位置过近的着陆点, 阻止直接 tile 邻接测试

---

## 附录 A: continuousplanet 参考实现

continuousplanet 项目是用户已有的 SFSE 插件骨架, 作为 customlanding 的参考。

**已验证差异**:
- `OrchestratorFn` 第二参数标注 `body_index` 是错误的 — 实际是 `landing_target_id`
- `double lat_lon[2] = { DegToRad(lat), DegToRad(lon) }` 的 **[lat, lon] 顺序是错的** — 实际为 `[lon, lat]`
- continuousplanet hook 在 orchestrator 层级, 不够覆盖完整着陆流程

**可用资产**:
- CommonLibSF 框架: `continuousplanet/external/CommonLibSF/`
- spdlog 日志库: `continuousplanet/external/spdlog/`
- SFSE 源码参考: `src/sfse_source/sfse-0.2.21/`
