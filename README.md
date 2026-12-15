# UE5 Combat Toolset

**Unreal Engine 5.7 · C++ · Gameplay Ability System**

一次轻击后，玩家按下重击。什么时候允许接招？下一招播哪段动画？如果对手在命中前弹反，又该怎样中断攻击？这个项目把这些问题分成两层来处理。

- **[GameplayAbilityExtension](GameplayAbilityExtension)** 用可视化状态机描述技能在什么条件下切换状态，以及进入、退出状态时执行哪些动作。可以独立用于其他 GAS 项目。
- **[CombatToolset](CombatToolset)** 在此基础上实现近战玩法，把招式数据、动画窗口、命中检测、防御和 AI 决策接到同一套技能系统中。

[查看实机演示](#demo) · [安装与接入](#setup) · [动画事件配置示例](GameplayAbilityExtension/Docs/CombatActions.md)

[![锁定对手后近身交锋的实机画面](Docs/parry.jpg)](https://github.com/DurianChan/UE5-Combat-Toolset/releases/tag/demo-ue5.7)

## 插件关系

箭头从使用方指向依赖项。只需要技能编辑器时，安装GameplayAbilityExtension 及其依赖即可。

```mermaid
flowchart LR
    Game["项目角色与 AI"] --> CT["CombatToolset"]
    CT --> GAE["GameplayAbilityExtension"]
    CT --> GAS["Gameplay Abilities"]
    GAE --> GAS
    CT --> Msg["GameplayMessageRouter"]
    GAE --> Msg
    CT --> Anim["Motion Warping / Gameplay Cameras / Niagara"]
    style CT fill:#164e63,color:#fff,stroke:#22d3ee
    style GAE fill:#4338ca,color:#fff,stroke:#a5b4fc
```

## 从技能蓝图到运行时

在 **Gameplay Ability (State Machine)** 蓝图里编排状态、动作、触发器和条件。编译后，技能实例使用生成的定义处理事件。比如播放蒙太奇期间收到动画通知，可以让动作切换播放段落，也可以由状态机判断是否进入下一状态。

```mermaid
flowchart TD
    A["编辑状态图并编译"] --> B["激活技能，进入初始状态"]
    B --> C["执行进入动作，例如播放蒙太奇"]
    C --> D["接收事件、计时器或 Tick"]
    D --> E["通知订阅事件的动作"]
    E --> F{"是否有满足触发器与条件的转移？"}
    F -->|否| D
    F -->|是| G["退出当前状态，清理动作"]
    G --> H{"目标是结束状态？"}
    H -->|否| C
    H -->|是| I["结束技能"]
```

[状态机执行代码](GameplayAbilityExtension/Source/GameplayAbilityExtension/Private/Core/GAEStateMachineInstance.cpp) · [技能基类](GameplayAbilityExtension/Source/GameplayAbilityExtension/Public/Ability/GAEGameplayAbility.h)

## 近战系统

| 玩法 | 可配置内容 | 源码入口 |
| --- | --- | --- |
| 技能与装备 | 启动技能集、属性集、装备动作、武器切换 | [Abilities](CombatToolset/Source/CombatToolset/Public/Abilities) |
| 连招 | 起手招式、轻重击分支、输入窗口、招式表校验 | [Combo](CombatToolset/Source/CombatToolset/Public/Combo) |
| 命中与反馈 | 判定窗口、投射物、范围效果、受击反应 | [Hitbox](CombatToolset/Source/CombatToolset/Public/Hitbox) · [HitReact](CombatToolset/Source/CombatToolset/Public/HitReact) |
| 防御与移动 | 格挡、弹反、架势、方向闪避、目标锁定 | [Defense](CombatToolset/Source/CombatToolset/Public/Defense) · [Dodge](CombatToolset/Source/CombatToolset/Public/Dodge) · [LockOn](CombatToolset/Source/CombatToolset/Public/LockOn) |
| AI 与 Boss | 按生命比例分阶段，依据距离、冷却、权重和连续格挡次数选择招式 | [AI](CombatToolset/Source/CombatToolset/Public/AI) |

### 以轻击接重击为例

下面是接招判定的简化示例。连招窗口决定何时能接下一招，命中窗口决定何时检测目标。调节这两个窗口可以分别改变操作手感和攻击生效时间。

```mermaid
sequenceDiagram
    actor P as 玩家
    participant C as 连招技能
    participant M as 动画蒙太奇
    participant T as 招式表
    P->>C: 轻击起手
    C->>M: 播放起手动画
    M-->>C: 连招窗口开启
    P->>C: 输入重击
    C->>T: 查询当前招式的重击分支
    alt 有合法后继招式
        T-->>C: 返回下一招
        C->>M: 播放后继动画
    else 无合法分支
        C->>C: 保持当前招式
    end
```

<a id="setup"></a>
## 安装与接入

1. 准备 UE 5.7 C++ 项目，另行安装提供 **GameplayMessageRuntime** 模块的 **GameplayMessageRouter**。本仓库不分发该依赖。
2. 将所需插件目录直接复制到项目的 Plugins 目录。使用完整战斗系统时，目录应如下所示。

```text
YourProject/
└── Plugins/
    ├── CombatToolset/CombatToolset.uplugin
    ├── GameplayAbilityExtension/GameplayAbilityExtension.uplugin
    └── GameplayMessageRouter/GameplayMessageRouter.uplugin
```

3. 启用相关插件，重新生成工程文件并构建 **Development Editor**。在内容浏览器创建状态机技能蓝图，配置入口状态并编译。
4. 使用战斗组件时，在角色或 PlayerState 上配置 UCTAbilitySystemComponent，指定 StartupAbilitySet，并初始化 Owner 和 Avatar。按[资源约定](CombatToolset/README.md#资源约定)接入动画、数据表和 Gameplay Effects。

**验证范围**　UE 5.7 / Win64 空白工程通过编辑器构建。GameplayAbilityExtension 的 Runtime 和 Editor 分组共 15 项自动化测试通过。联网预测和完整战斗场景未在空白工程中验证。

<a id="demo"></a>
## 作品 Demo

以下录屏来自使用两个插件制作的演示工程。点击动图或下方链接下载 1080p 原视频，也可以[查看全部视频](https://github.com/DurianChan/UE5-Combat-Toolset/releases/tag/demo-ue5.7)。仓库不包含录屏中的角色、动画、场景和项目蓝图。

| 基础操作 · 00:34 | 弹反与锁定 · 00:29 | AI 对战 · 00:59 |
| :---: | :---: | :---: |
| [![基础操作预览](Docs/basics.gif)][basics] | [![弹反与锁定预览](Docs/parry.gif)][parry] | [![多角色 AI 对战预览](Docs/ai.gif)][ai] |
| [基础操作演示 · MP4][basics] | [弹反锁定演示 · MP4][parry] | [AI 演示 · MP4][ai] |

[basics]: https://github.com/DurianChan/UE5-Combat-Toolset/releases/download/demo-ue5.7/basics.mp4
[parry]: https://github.com/DurianChan/UE5-Combat-Toolset/releases/download/demo-ue5.7/parry.mp4
[ai]: https://github.com/DurianChan/UE5-Combat-Toolset/releases/download/demo-ue5.7/ai.mp4
