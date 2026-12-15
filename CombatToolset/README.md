# CombatToolset

基于 Unreal Engine 5.7 和 Gameplay Ability System 的近战战斗源码插件。提供技能集、武器切换、连招、闪避、防御、命中检测、锁定和 AI 决策。编辑器模块包含连招表校验器和武器姿态动画节点。

## 接入

1. 将 CombatToolset、GameplayAbilityExtension 和 GameplayMessageRouter 分别放在 C++ 项目的 Plugins 目录下。后两者需单独安装。引擎插件依赖见 [插件描述文件](CombatToolset.uplugin)。
2. 启用插件，重新生成工程文件并编译 Development Editor。
3. 为角色或 PlayerState 添加 UCTAbilitySystemComponent，配置 StartupAbilitySet 指向 UCTAbilitySet。按项目的 GAS 初始化流程调用 InitAbilityActorInfo，设置 Owner 和 Avatar。
4. 按需接入输入、动画、命中检测与装备组件。连招使用 FCTAttackRow 数据表，可在编辑器中执行资产验证。

## 资源约定

仓库只含源码。角色、动画、蓝图与数据表需要项目自行提供。使用下列功能时，请在资源根目录下创建对应资产，并确保打包时包含动态加载的资源。可在 Config/DefaultGame.ini 覆盖默认根目录，修改后重启编辑器。

```ini
[CombatToolset]
AssetRoot=/Game/CombatToolset
```

| 功能 | 相对资源路径 |
| --- | --- |
| 武器状态与动画 | DT_WeaponState、Data/AnimationSets/DA_CombatAnimSet_Mannequin |
| 处决 | DT_Executions（默认行 Execution01）、UI/WBP_FinishTip |
| 防御与镜头 | DT_ParryCounters、Cameras/CameraRig_CTParryCounter、Cameras/M_ExecutionOccluder |
| Gameplay Effects | Effects/ 下的 GE_ParryCounterDamage、GE_StaggerDamageTaken、GE_PostureDamage、GE_PostureRestore、GE_PostureRegenDelay |

发布版省略了原项目专用的资产生成命令、校验规则和场景测试。空白工程可用于检查编译及模块加载，完整战斗流程需要配套资源。
