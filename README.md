# GTOCutCorners

[GTOCore](https://github.com/GregTech-Odyssey/GTOCore) 的附属模组，用于按可配置倍率缩短 GT 配方与 GT 机器的处理时长，默认 **20 倍速**。当前版本 **1.5.3-beta**，适用于 **GTO 0.6.0-dev38**（gtocore `26.12.11` / gtceu `26.12.10`）。

> 代码由 AI 生成并持续维护，未经完整人工审核。请在任意游戏阶段自行评估坏档风险。

## 功能

| 功能 | 说明 |
|---|---|
| 配方时长缩短 | 非发电机类 GT 配方的处理时长变为 `max(1, floor(原时长 / speedDivisor))`，默认缩短为 1/20 |
| 硬编码时长机器 | 原本固定写在机器逻辑里的处理时长也按 `speedDivisor` 缩短，不再固定为某个倍数 |
| 原版烹饪加速 | 可选地同时缩短原版熔炉、烟熏炉等烹饪类配方的时长 |
| 多平台支持 | Windows x64 与 Android arm64（Linux/OpenJDK 手机服务端）使用对应的原生加速库 |
| 数据层回退 | 原生加速不可用时，GT 数据配方与原版烹饪配方仍可通过纯 Java 路径加速；硬编码机器时长需要原生加速 |
| 运行时配方修正 | 兼容 GTOCore 的原生配方缓存：如果机器运行时仍拿到未缩短的旧时长副本，会在开始处理时同步修正，保证实际处理耗时与配方显示一致 |
| EMI 配方显示同步 | 服务端把当前实际启用的倍率同步给已安装同版本的客户端；EMI 显示的配方耗时按服务端倍率缩短，单机模式也正常显示。客户端未安装本模组时无法修改其 EMI 显示，但不影响服务端的实际处理速度 |
| 启动时生效 | 在服务端启动或进入存档时同步应用一次；修改配置后需重新进入存档或重启游戏 |
| 防止重复缩短 | 记录配方的原始时长，重试或重复加载不会让同一配方被反复除算 |
| ME 网络扫描器 | 右键 ME 网络方块查看网络内存储的物品与流体 |
| 配方时长探针 | 右键 GT 机器查看当前配方的时长信息 |
| 装饰方块 | 添加青铜框架装饰方块 `integral_bronze_framework` |

## 下载与安装

1. 打开 [Releases](https://github.com/Boogiepop-39/GTOCutCorners/releases) 页面，下载最新版本的 `gtocutcorners-<版本>.jar`（当前为 [v1.5.3-beta](https://github.com/Boogiepop-39/GTOCutCorners/releases/tag/v1.5.3-beta)）。
2. 把下载到的 jar 原样放入实例的 `minecraft\mods\` 目录。
3. 启动游戏或服务端即可，不需要额外安装器或手动改配置。

首次启动会在 `config\gtocutcorners.json` 生成默认配置：`speedDivisor = 20`、`oneTickMode = false`。

## 环境要求

- Minecraft **1.20.1**
- Forge **47.4+**
- GTOCore **0.6.0-dev38**：`gtocore-forge-1.20.1-26.12.11.jar` 与 `gtceu-1.20.1-forge-1.20.1-26.12.10.jar`
- Java **25**
- 原生加速支持 **Windows x64** 与 **Android arm64**；其他平台仍可使用纯 Java 数据配方回退，但硬编码机器时长不会被改写
- 在多人服务器上查看**缩短后的 EMI 配方时间**：客户端与服务端都需要安装 **1.5.3-beta 或更新版本**。服务端会在登录时发送实际倍率；只在客户端安装不会改变服务器耗时，只在服务端安装不会改变其他客户端 EMI 的显示时间（实际处理仍会加速）

## 配置

配置文件为 `config\gtocutcorners.json`：

```json
{
  "oneTickMode": false,
  "speedDivisor": 20,
  "patchVanilla": true,
  "patchGT": true,
  "patchGTMass": true,
  "registerMachines": true,
  "dumpContent": false,
  "superPatternBuffer": {
    "patternsPerRow": 9,
    "rowsPerPage": 6,
    "maxPages": 255
  }
}
```

| 字段 | 作用 |
|---|---|
| `speedDivisor` | 倍速除数，默认 `20`。数值 20 表示处理时长变为原来的 1/20；`1` 表示不加速；小于 1 按 1 处理 |
| `oneTickMode` | 设为 `true` 时忽略 `speedDivisor`，可修改的配方统一压缩到 1 tick；默认 `false` |
| `patchVanilla` | 是否同时加速原版烹饪类配方，默认 `true` |
| `patchGT` | 是否处理 GT 配方，默认 `true` |
| `patchGTMass` | 是否执行 GT 配方的批量改写（原生加速或 Java 回退），默认 `true`；关闭后不再改写 GT 数据配方 |
| `registerMachines` / `dumpContent` / `superPatternBuffer` | 仅为兼容旧配置文件保留，在当前版本中不产生效果 |

> `clearConditions` 自 v1.3.0 起已移除：配方条件不会被替换，机器仍须满足原有条件。

## 加速规则

### 保持原时长的配方

以下类型的配方不会加速：

- 发电与涡轮：`combustion_generator`、`gas_turbine`、`steam_turbine`、`plasma_generator`、`thermal_generator`、`semi_fluid_generator`、`supercritical_steam_turbine`、`rocket_engine`
- 锅炉：`large_boiler`、`steam_boiler`
- 反应堆：各类 `naquadah_reactor`、`hyper_reactor`、`advanced_hyper_reactor`、`large_naquadah_reactor`、`annihilate_generator`
- 能量单元：`fuel_cell_energy_absorption`、`fuel_cell_energy_transfer`、`fuel_cell_energy_release`
- 特殊机制：`mana_garden`、`space_elevator`、`scanner`、`world_data_scanner`、`radiation_hatch`、`space_probe_surface_reception`
- 用户指定豁免：`rock_breaker`、`heat_exchanger`
- 任何输出为正 EU 的发电配方

### 硬编码时长机器

这些机器的时长直接写在机器逻辑中，同样跟随 `speedDivisor`。默认 20 倍速时的效果：

| 机器 | 原时长 → 加速后 |
|---|---|
| 无尽流体钻机、进阶无尽钻机、gtceu 流体钻机、凿子机、渔场、虚拟挖币机、星核钻机、戴森球接收站 | 20 tick → 1 tick |
| 方块转换室 | 400 tick → 20 tick |
| 卫星控制中心 | 6000 tick → 300 tick |
| 工业屠宰场 | `max(60, 600 - attackDamage)` → `max(max(1, 60 / 除数), (600 - attackDamage) / 除数)`；除数 20 时为 `max(3, (600 - attackDamage) / 20)` |

只修改与配方时长相关的常量：例如虚拟挖币机的冷却液输入量、卫星控制中心的燃料消耗量、方块转换室每 20 tick 的检查间隔都保持原值。进阶无尽钻机的待机 mB/s 显示在 20 倍速下也会与加速后的产出速率保持一致。

## 版本兼容性

| GTOCutCorners | 适用 GTO | 说明 |
|---|---|---|
| **1.5.3-beta** | GTO 0.6.0-dev38 | 默认 20 倍速；支持 Windows x64 与 Android arm64；机器实际运行时正确采用缩短后的时长，并通过服务端同步让同版本客户端的 EMI 显示服务端实际倍率下的配方时间 |
| 1.5.2-beta | GTO 0.6.0-dev38 | 修复机器实际运行时仍使用旧时长的问题，支持 Windows x64 与 Android arm64；未同步客户端 EMI 显示，纯远程客户端的 EMI 可能仍显示原时长，请升级到 1.5.3-beta |
| 1.5.1-beta | GTO 0.6.0-dev38 | 支持 Windows x64 与 Android arm64；部分走 GTOCore 原生缓存的配方可能在运行时仍使用旧时长，请升级到 1.5.3-beta |
| 1.5.0-beta | GTO 0.6.0-dev38 | 默认 20 倍速，仅支持 Windows x64；Android arm64 上不会生效，请使用 1.5.3-beta |
| 1.4.x | GTO 0.5.6-beta 及更早 | 旧版倍速与扩展内容，不适用于 0.6.0 |

> 硬编码机器加速依赖于 GTO 0.6.0-dev38 的具体机器实现。GTOCore 更新构建后，机器类或内部逻辑可能变化，需要对应版本适配。

## 0.6.0 起不再包含的旧内容

由于 GTO 0.6.0 对内部实现进行了重构与保护，下列旧扩展不再随 1.5.x 提供：

- 超级 ME 样板总成（`me_super_pattern_buffer`）及其界面、模型和配方
- 简单之盒、不难之盒、原始石炉等自定义多方块，以及旧版注入的配方
- Botania 魔力池联动与旧版 Mixin 修复
- 扫描器解锁、内容导出、旧配方辅助与自定义配方类型

## 协议

[LGPL-3.0](LICENSE)，与上游 GTOCore 保持一致。
