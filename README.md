# GTOCutCorners

[GTOCore](https://github.com/GregTech-Odyssey/GTOCore) 附属模组。当前版本 **1.5.0-beta** 面向 **GTO 0.6.0-dev38**（gtocore `26.12.11` / gtceu `26.12.10`），把非发电机配方的处理时长按可配置倍率缩短，默认 **20 倍速**，并同时处理过去硬编码在机器里的配方时长。

> 代码由 AI 生成并持续维护，未经完整人工审核。请在任意游戏阶段自行评估坏档风险。

## 下载安装（Release）

已构建好的 jar 直接从 GitHub Releases 下载，**不需要自己构建**：

- Release 页面：[v1.5.0-beta](https://github.com/Boogiepop-39/GTOCutCorners/releases/tag/v1.5.0-beta)
- 直接下载：[gtocutcorners-1.5.0-beta.jar](https://github.com/Boogiepop-39/GTOCutCorners/releases/download/v1.5.0-beta/gtocutcorners-1.5.0-beta.jar)

把下载到的 `gtocutcorners-1.5.0-beta.jar` 原样放进实例的 `minecraft\mods\` 后启动游戏即可。

- 文件大小：121,703 字节
- SHA-256：`2120A1DFB6330114D7DE60D238FAA6CBCD724986D53387E0377AA894B10AE1DC`
- 该附件就是开发机上构建并部署到 dev38 的原始 jar（本机文件名为 `!0000_gtocutcorners-1.5.0-beta.jar`），发布时只改了下载文件名，字节未变，也没有重新构建。

## 版本对应

| GTOCutCorners | 适用 GTO | 说明 |
|---|---|---|
| **1.5.0-beta** | **GTO 0.6.0-dev38**（gtocore 26.12.11 / gtceu 26.12.10） | 当前分支。20 倍速默认值，适配新版配方系统与保护后的机器类；部分旧扩展已移除（见下） |
| 1.4.x | GTO 0.5.6-beta 及更早 | 旧版 ÷4 / oneTick、超级样板总成、自定义多方块等；不适用于 0.6.0 |

## 功能（1.5.0-beta）

| 功能 | 说明 |
|---|---|
| 配方时长缩短 | `duration = max(1, floor(原时长 / speedDivisor))`，默认 `speedDivisor = 20`，即 20 倍速 |
| 硬编码时长机器 | 钻机、渔场、凿子机等 11 个目标类中的固定时长同样除以 `speedDivisor`（默认 20），不再固定为 ÷4 |
| 原版配方缩短 | 可选的 MC 原版烹饪类配方加速（`patchVanilla`，默认开） |
| 服务器启动时补丁 | 在服务端启动/进存档时同步执行一次，改配置后需重进存档或重启游戏 |
| 防二次除法 | 按配方对象身份保存原时长快照，重试路径不会重复缩短 |
| ME 网络扫描器 | 右键 ME 网络方块查看网络内存储的物品/流体 |
| 配方时长探针 | 右键 GT 机器查看当前配方的时长信息 |
| 装饰方块 | `integral_bronze_framework` 青铜框架方块 |
| 动态语言条目 | 为自带物品和方块注入中文本地化文本 |

### 不被加速的配方

发电、涡轮、锅炉、反应堆、能量单元及部分特殊机制配方保持原样，例如 `combustion_generator`、`gas_turbine`、`steam_turbine`、`plasma_generator`、`thermal_generator`、`semi_fluid_generator`、`supercritical_steam_turbine`、`rocket_engine`、`large_boiler`、`steam_boiler`、各类 `naquadah/hyper/annihilate` 反应堆、`fuel_cell_energy_*`、`mana_garden`、`space_elevator`、`scanner`、`world_data_scanner`、`radiation_hatch`、`space_probe_surface_reception`、`rock_breaker`、`heat_exchanger`，以及任何 `getOutputEUt() > 0` 的发电配方。

### 硬编码机器（20 倍速下的实际改动）

| 机器 | 原时长 → 加速后 |
|---|---|
| 无尽流体钻机、进阶无尽钻机、gtceu 流体钻机、凿子机、渔场、虚拟挖币机、星核钻机、戴森球接收站 | 20 tick → 1 tick |
| 方块转换室 | 400 tick → 20 tick |
| 工业屠宰场 | `max(60, 600 - attackDamage)` → `max(max(1, 60 / 除数), (600 - attackDamage) / 除数)`，除数 20 时为 `max(3, (600 - attackDamage) / 20)` |
| 卫星控制中心 | 6000 tick → 300 tick |

只改配方时长相关的常量：虚拟挖币机的冷却液输入量、卫星控制中心的燃料量、方块转换室每 20 tick 的检查间隔都保持原值。进阶无尽钻机的待机 mB/s 回退显示在除数 20 时一并校正为与实际产出速率一致。

> 以上针对 gtocore `26.12.11` 的发行 jar。GTO 发行版对内部类做了改名保护，映射写死在 native 层；换 GTO 构建后需要重新适配，不能直接套用。

## 0.6.0 上已移除的功能

GTO 0.6.0 的发行 jar 对内部类和 GTOLib 实现做了混淆与 native 保护，gtceu 也重构了配方/多方块 API。以下旧扩展依赖已不存在或不可引用的内部实现，**1.5.0-beta 中不再包含**：

- 超级 ME 样板总成（原 `me_super_pattern_buffer`）及其界面、模型、配方；
- 自定义多方块：简单之盒、不难之盒、原始石炉等，以及旧 coremod 注入的配方；
- Botania 魔力池联动与全部 Mixin（包括旧版针对超级样板总成内嵌电路搜索的修复）；
- 扫描器解锁、内容导出（`dumpContent`）、旧配方辅助与自定义配方类型。

这些源码仍保留在 git 历史（`89125b3` 及更早）中。配置里的 `registerMachines`、`dumpContent`、`superPatternBuffer` 字段仅为兼容旧配置保留，在 0.6.0 上不产生作用。

## 环境要求

- Minecraft **1.20.1**
- Forge **47.4+**（实测运行 47.4.29）
- GTOCore **0.6.0-dev38**：`gtocore-forge-1.20.1-26.12.11.jar` + `gtceu-1.20.1-forge-1.20.1-26.12.10.jar`
- 实例运行 Java **25**（实测 `jdk-25.0.4.1`）
- 依赖 GTOCore 自带的数据同步库、FastCollection、RecipeSearch、AE2、LDLib 等运行环境

## 配置

配置文件位于 `config/gtocutcorners.json`，新实例默认生成如下内容：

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

- `oneTickMode`：`true` 时忽略 `speedDivisor`，所有可改配方强制 1 tick；默认 `false`
- `speedDivisor`：倍速除数，默认 `20`；`1` 为不加速，小于 1 会按 1 处理；数据层配方和硬编码时长机器都跟随该值（进阶无尽钻机待机显示校正仅在除数 20 时应用）
- `patchVanilla`：是否同时缩短原版烹饪类配方，默认 `true`
- `patchGT`：是否处理 GT 配方，默认 `true`
- `patchGTMass`：是否使用原生批量补丁（native DLL），默认 `true`
- `registerMachines` / `dumpContent` / `superPatternBuffer`：兼容旧配置保留，0.6.0 上无效果

> 自 v1.3.0 起已移除 `clearConditions`：配方条件不会被替换，机器仍须满足原有配方条件。

## 日志与验证

进存档后在实例 `minecraft\` 根目录查看：

- `gtocutcorners_java.log`：配置值、`nativeMassPatch(divisor=20)` 结果、`DONE MassPatch=... Vanilla=...`
- `gtocutcorners_native.log`：配方来源、总数、实际改写数、跳过数、快照数
- `gtocutcorners_jvmti.log`：每个硬编码机器的匹配/改写结果；未命中会有 `WARN ... expected ... found ...`
- `gtocutcorners_watchdog.log`：`JNI_OnLoad` 与 JVMTI 初始化结果

2026-12-26 在 dev38 的实测启动记录：GT 配方 52,369 条，实际缩短 51,291 条，按发电/豁免规则跳过 878 条；原版配方改写 1,024 条；服务端启动时已加载的 10 个硬编码目标全部命中，无崩溃。该次测试验证了补丁安装与字节码/字段改写；无尽流体钻机那一类在启动时尚未加载，由 ClassFileLoadHook 在首次使用时改写，未逐台机器做人工计时。

## 构建

构建需要 GTOCore 0.6.0 的本地实例提供编译期依赖，路径通过 `-P` 传入，不写进仓库：

```powershell
$env:JAVA_HOME = '<JDK 21>'
$instance = '<PrismLauncher 实例目录，例如 ...\instances\GregTech.Odyssey-0.6.0-dev38>'
$gtocore = "$instance\minecraft\mods\gtocore-forge-1.20.1-26.12.11.jar"
# Gradle 自身跑在 JDK 21；新版依赖触发 ForgeGradle 内部编译还需要 JDK 17 toolchain
.\gradlew.bat build "-Pgtocore_jar=$gtocore" "-Pgto_instance_dir=$instance" "-Porg.gradle.java.installations.paths=<JDK17>,<JDK21>"
```

- `extractGtoDeps` 会从实例 `minecraft\mods` 暂存 gtceu、datasynclib、gtoutils、gtorenders、fastrecipesearch（含内嵌 RecipeSearch）、AE2、LDLib、Architectury、Botania、KotlinForForge、LeanObject（含内嵌 FastCollection）到 `build\gtodeps`，再编译打包；请保证实例里已有这些 jar。
- 版本号在 `gradle.properties` 的 `mod_version`（当前 `1.5.0-beta`），产物为 `build\libs\!0000_gtocutcorners-<版本>.jar`。
- native DLL **不由 Gradle 自动编译**。Gradle 的 `jar` 任务只是把 `build\generated\native\native\` 里的 `libgtocutcorners_native.dll/.exp/.lib` 打进 jar 的 `native/`；`clean` 会删掉该目录，清理后重打包前要重新编译或拷回 DLL。
- 重新编译 native（Windows x64，MSVC，`patcher.c` 末尾已 `#include "jvmti_patch.c"`，只需编译 `patcher.c`）：

```bat
call "<Visual Studio BuildTools>\VC\Auxiliary\Build\vcvars64.bat"
cl /LD /Fe:libgtocutcorners_native.dll patcher.c /I"%JAVA_HOME%\include" /I"%JAVA_HOME%\include\win32" /nologo /O2 /utf-8
```

把产物放进 `build\generated\native\native\` 后再运行 Gradle 打包。C 源文件只含 ASCII，混淆类名以 UTF-8 `\x` 转义书写；`src\main\native\build.bat` 是旧脚本，不推荐使用。

## 协议

[LGPL-3.0](LICENSE)，与上游 GTOCore 保持一致。
