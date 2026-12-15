#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "CTBossDecision.generated.h"

UENUM(BlueprintType)
enum class ECTBossTactic : uint8
{
    Default UMETA(ToolTip="按招式池正常进攻"),
    Guard UMETA(ToolTip="保持格挡，允许优先反击"),
    Retreat UMETA(ToolTip="尝试一次后撤闪避")
};

UENUM(BlueprintType)
enum class ECTBossInput : uint8
{
    Light UMETA(ToolTip="提交轻击输入"),
    Heavy UMETA(ToolTip="提交重击输入"),
    Stop UMETA(ToolTip="结束续击，不取消当前动作")
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTBossPattern
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="招式唯一标识，冷却和重复惩罚按此标识记录。"))
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="依次提交的轻重击，第一项为起手，后续需要连招窗口及合法连线。"))
    TArray<ECTBossInput> Inputs;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="从第几阶段开始可选，第一阶段填一。", ClampMin="1"))
    int32 MinPhase=1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="最后可用阶段，零表示无上限。", ClampMin="0"))
    int32 MaxPhase=0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="仅在连续格挡达到反击次数时选用，普通攻击不选此项。"))
    bool bCounter=false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="最近起手距离，单位厘米。", ClampMin="0"))
    float MinRange=0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="最远起手距离，仍受角色攻击范围限制，单位厘米。", ClampMin="0"))
    float MaxRange=190;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="同池相对权重，零表示禁用。", ClampMin="0"))
    float Weight=1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="确认起手后冷却多少秒，换目标仍保留。", ClampMin="0"))
    float Cooldown=0;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTBossPhase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="剩余生命比例小于等于此值时进入，按从高到低排列，首项填一。", ClampMin="0", ClampMax="1"))
    float HealthRatio=1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="本阶段攻击结束后的等待倍率。", ClampMin="0"))
    float RecoveryScale=1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="对多段方案的额外权重倍率。", ClampMin="0"))
    float ChainWeight=1;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTDecisionContext
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="当前阶段，从一开始。"))
    int32 Phase=1;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="自身剩余生命比例。"))
    float HealthRatio=1;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="自身剩余架势比例。"))
    float PostureRatio=1;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="当前对手剩余架势比例，无目标时为一。"))
    float TargetPostureRatio=1;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="目标距离，单位厘米，无目标时为负一。"))
    float Distance=-1;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="有效期内自己挡住当前目标的次数。"))
    int32 Blocks=0;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="自己连续被当前目标精准格挡的次数。"))
    int32 PerfectBlocksAgainstMe=0;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="上一次成功启动的招式标识。"))
    FName PreviousAction;
    UPROPERTY(BlueprintReadOnly, Category="Decision", meta=(ToolTip="当前战术。"))
    ECTBossTactic Tactic=ECTBossTactic::Default;
};

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTActionPreference
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Decision", meta=(ToolTip="要调整的候选标识，只能选择本轮已通过筛选的招式。"))
    FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Decision", meta=(ToolTip="候选权重倍率，零表示排除。", ClampMin="0"))
    float Multiplier=1;
};

UCLASS(Blueprintable, BlueprintType)
class COMBATTOOLSET_API UCTCombatDecisionPolicy : public UObject
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintNativeEvent, Category="Decision", meta=(ToolTip="在当前阶段和已满足血量条件的阶段之间选择，返回当前值可暂缓转阶段。"))
    int32 SelectPhase(const FCTDecisionContext& Context, int32 HighestPhase) const;

    UFUNCTION(BlueprintNativeEvent, Category="Decision", meta=(ToolTip="合法目标的额外偏好值，正数提高优先级，数值相当于缩短的距离厘米数。"))
    float ModifyTargetPreference(APawn* Candidate, float Distance, bool CurrentTarget) const;

    UFUNCTION(BlueprintNativeEvent, Category="Decision", meta=(ToolTip="观察到对手起手时选择默认反应、格挡或后撤，仍受距离、朝向与能力状态限制。"))
    ECTBossTactic ResolveReaction(const FCTDecisionContext& Context) const;

    UFUNCTION(BlueprintNativeEvent, Category="Decision", meta=(ToolTip="在战术到期后选择下一种战术，返回默认表示按招式池行动。"))
    ECTBossTactic ChooseTactic(const FCTDecisionContext& Context) const;

    UFUNCTION(BlueprintNativeEvent, Category="Decision", meta=(ToolTip="批量调整合法候选的权重，未返回的候选保持原权重。"))
    TArray<FCTActionPreference> ModifyActionPreferences(const FCTDecisionContext& Context, const TArray<FName>& Candidates) const;

    UFUNCTION(BlueprintNativeEvent, Category="Decision", meta=(ToolTip="每段输入窗口仅询问一次，可改用其他合法输入或提前收招。"))
    ECTBossInput ChooseFollowUp(const FCTDecisionContext& Context, ECTBossInput Planned, bool LightAllowed, bool HeavyAllowed) const;
};

UCLASS(BlueprintType)
class COMBATTOOLSET_API UCTBossDecisionSet : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="每个角色独立创建的蓝图策略类，留空使用原生决策。"))
    TSubclassOf<UCTCombatDecisionPolicy> PolicyClass;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="按生命阈值降序配置，阶段只前进，空数组按单阶段处理。"))
    TArray<FCTBossPhase> Phases;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="主动攻击与反击候选池，空池不主动攻击。", TitleProperty="Id"))
    TArray<FCTBossPattern> Patterns;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="重复上一招时的权重倍率，零禁止连续使用。", ClampMin="0"))
    float RepeatScale=.35f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="同目标两次交锋之间允许的最长秒数，超时重新计数。", ClampMin="0"))
    float MemorySeconds=3;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="连续被精准格挡多少次后尝试后撤，零关闭。", ClampMin="0"))
    int32 RetreatAfter=2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="战术保持秒数，到期重新询问蓝图。", ClampMin="0.05"))
    float TacticSeconds=.8f;

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
    int32 ResolvePhase(int32 Current, float Health) const;
    float Score(const FCTBossPattern& Pattern, const FCTDecisionContext& Context, bool Counter, double CooldownLeft, FString& Reason) const;
};
