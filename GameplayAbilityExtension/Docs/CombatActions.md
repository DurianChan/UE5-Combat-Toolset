# GAE：蒙太奇、目标效果和属性变化

## 蒙太奇与连招窗口

1. 在状态里放置 **Play Montage**。默认在 `Completed` 报告成功；改为 `Blend Out` 时，正常混出一开始就报告成功。混出前被打断或播放失败时报告失败。`Start Section` 优先于 `Start Time Seconds`，可另设 `Anim Root Motion Translation Scale`。
2. 在动画上添加 **GAE Send Gameplay Event**（单点）或 **GAE Gameplay Event Window**（分别配置开始、结束 Tag）。它们向骨骼网格拥有者的 ASC 发送本地 GameplayEvent：单点的 `EventMagnitude` 由配置提供，窗口开始时是窗口时长，窗口结束时是 `0`。这两种 Notify 只发事件，不做目标检测，也不复制事件。
3. 要切换同一蒙太奇的段落，在播放状态内添加 **Control Montage**，设 `Timing = On Event`，并在 Action 的 `Events` 中订阅对应 GameplayEvent。可选择 `Jump To Section`、`Set Next Section` 或 `Set Play Rate`。`Set Next Section` 的目标留空表示移除后继段落。也支持 `On Enter`，此时要把 Control 排在播放 Action 之后。Control 只操作本技能正播放的蒙太奇；离开状态时 Play Montage 会停止自己启动、仍在播放的实例。

若只想改段落，使用 Control，不要同时把同一事件设为离开播放状态的 Transition。`Completed` 模式总是让引擎报告混出后的打断，防止 Action 卡在未完成；`Blend Out` 模式可以关闭引擎的混出后打断回调。Action 一旦报告完成，其结果不会被后续回调改写。

## 对事件目标施加效果

**Apply Gameplay Effects To Event Targets** 只在权威端施加效果。命中检测提供方负责在服务器上发出 GameplayEvent，并把目标写进 `FGameplayEventData::TargetData`。

- `Timing = On Enter`：使用触发进入状态的 GameplayEvent。`Timing = On Event`：在当前状态通过 Action 的 `Events` 监听命中事件。
- `Effects` 可配置多条 GE。`Set By Caller` 用 Tag 指定参数，值可绑定到常量、技能变量、属性或事件字段，例如 `EventMagnitude`。
- 无 TargetData 或没有任何效果施加成功时报告失败，不会回退到 Avatar。多个目标或效果允许部分成功。效果由 GE 自己的持续时间控制，不会在离开状态时撤销。
- 远程状态同步不携带原始 GameplayEvent。不要依赖客户端预测跳转替服务器提供 TargetData。若由动画通知驱动服务器逻辑，服务器也必须更新对应骨骼网格的动画并触发 Notify。

## 属性变化触发器

Transition 可用 **On Attribute Changed** 监听当前 ASC 上指定属性的实际数值变化。比如在防御状态配置 `Stamina`，再加 **Compare Values**，让 `Event Payload.NewValue <= 0` 时退出防御。也可绑定 `OldValue` 来检查是否跨过阈值。触发器本身不做初始值检查；如果进入状态前就要判断体力，另配进入条件。

监听按需绑定，不使用 Tick。普通 Transition 随状态注销，Any State 随技能结束注销。若只有服务器上的变化应驱动跳转，把 Transition 设为 `ServerAuthority`。
