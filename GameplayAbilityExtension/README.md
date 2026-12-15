# GameplayAbilityExtension

为 Unreal Engine 5.7 的 Gameplay Ability System 提供可视化技能状态机。技能蓝图编译后由 UGAEGameplayAbility 执行，可使用事件、条件和动作控制状态切换。

## 安装

1. 在 C++ 项目的 Plugins 下放入 GameplayAbilityExtension 和另行取得的 GameplayMessageRouter。后者需提供 GameplayMessageRuntime 模块。
2. 启用 GameplayAbilities、GameplayMessageRouter 和 GameplayAbilityExtension，重新生成工程文件，构建 Development Editor。
3. 在内容浏览器中新建 **Gameplay Ability (State Machine)**，选择 UGAEGameplayAbility 或其子类。配置入口状态和动作，编译后通过项目的 Ability System Component 授予并激活技能。

[蒙太奇、目标效果和属性变化](Docs/CombatActions.md) 介绍了如何配置动画事件和连招窗口。

## 测试

在编辑器的 Session Frontend → Automation 搜索 GameplayAbilityExtension，运行 Runtime 和 Editor 分组。涉及窗口布局的测试需要 Slate 窗口支持，请避免使用 NullRHI。Network 分组需要单独验证多人环境。
