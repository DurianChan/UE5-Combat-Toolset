#pragma once

#include "AIController.h"
#include "BehaviorTree/BTTaskNode.h"
#include "Engine/DataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "CTBossDecision.h"
#include "CTCombatAI.generated.h"

class UCTAbilitySystemComponent;
class UCTCombatAIComponent;
struct FAbilityEndedData;
class UGameplayAbility;
struct FGameplayEventData;

UENUM(BlueprintType)
enum class ECTAIRole : uint8 { Grunt, Companion, Boss };
UENUM(BlueprintType)
enum class ECTAIMode : uint8 { Normal, Passive, BlockOnly, ParryOnly, AttackOnly, SingleAction };
UENUM(BlueprintType)
enum class ECTAIAction : uint8 { Light, Heavy, Block, Parry, Dodge };
UENUM()
enum class ECTAIBranch : uint8 { Control, Debug, Return, Reaction, Engage, Search };

USTRUCT(BlueprintType)
struct COMBATTOOLSET_API FCTAttackTiming
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ToolTip="首击前摇播放倍率，越小准备时间越长。", ClampMin="0.1", ClampMax="3.0"))
    float WindupRate = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ToolTip="连段前摇播放倍率，仅对推进到下一段生效。", ClampMin="0.1", ClampMax="3.0"))
    float ChainWindupRate = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Timing", meta=(ToolTip="后摇播放倍率，不改变动作结束后的等待时间。", ClampMin="0.1", ClampMax="3.0"))
    float RecoveryRate = 1.f;
};

UCLASS(BlueprintType)
class COMBATTOOLSET_API UCTCombatAIProfile : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ToolTip="角色默认行为，同伴跟随队长，旧版首领启用半血阶段和反击。")) ECTAIRole Role = ECTAIRole::Grunt;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ToolTip="绑定后使用自定义阶段、战术和招式池，留空沿用旧版逻辑。"))
    TObjectPtr<UCTBossDecisionSet> DecisionSet;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Decision", meta=(ClampMin="0", ToolTip="普通模式成功闪避后等待的秒数。"))
    float DodgeRecovery=1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Attack Timing", meta=(ToolTip="未单独覆盖的招式使用这组三段播放倍率。", ShowOnlyInnerProperties))
    FCTAttackTiming AttackTiming;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Attack Timing", meta=(ToolTip="按连招表行名整组替换三项倍率，填一表示原速。"))
    TMap<FName, FCTAttackTiming> AttackTimingOverrides;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="发现及保持目标的最大距离，单位厘米。")) float Sight = 1600;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="超出出生点或队长多少厘米后强制返回。")) float Leash = 2200;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="起手和续击的最大距离，单位厘米，策略招式也受此限制。")) float Reach = 190;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Posture", meta=(ToolTip="敌人自然架势回复相对玩家的倍率，同伴忽略。", ClampMin="0", ClampMax="1"))
    float PostureRegenScale = .5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="攻击或弹反结束到下一次主动行动的秒数。")) float Recovery = 1.5;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="观察到目标攻击后延迟多少秒尝试弹反。")) float ReactionDelay = .04;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="每次观察到目标起手时尝试弹反的概率，零到一。")) float ParryChance = .25;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="未选择弹反时额外举刀的条件概率，零到一。")) float GuardChance = .35;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="未绑定决策资产时主动攻击选择重击的概率。")) float HeavyChance = .25;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="近身主动进攻前定期尝试后撤闪避的概率。")) float DodgeChance = .1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="旧版首领进入第二阶段的剩余生命比例。")) float PhaseHealthRatio = .5;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="旧版每轮最多提交的攻击段数，后续固定重击。")) int32 MaxStrikes = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="同一目标连续被格挡多少次后尝试反击。")) int32 BlocksToCounter = 2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="攻击和弹反前申请遭遇名额，关闭后不占额度。")) bool bUseTokens = true;
};

UCLASS(BlueprintType)
class COMBATTOOLSET_API UCTEncounterRules : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="整个遭遇同时进攻的最大人数，零表示禁止。", ClampMin="0")) int32 Total = 2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="每名玩家同时承受的进攻人数上限。", ClampMin="0")) int32 PerPlayer = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="每名非玩家目标同时承受的进攻人数上限。", ClampMin="0")) int32 PerCompanion = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="同组两次发放攻击许可的最短间隔，单位秒。")) float StartGap = .25;
};

UCLASS()
class COMBATTOOLSET_API UCTCombatEncounterSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
    struct FTicket
    {
        TWeakObjectPtr<UCTCombatAIComponent> Agent;
        TWeakObjectPtr<AActor> Target;
        FName Group;
        uint64 Id;
        double Seen;
    };
    TArray<FTicket> Tickets;
    uint64 Serial = 0;
    TMap<FName,double> NextStart;
    TMap<FName,float> StartGaps;
public:
    bool HasCapacity(const UCTCombatAIComponent* Agent, const AActor* Target) const;
    uint64 Acquire(UCTCombatAIComponent* Agent, AActor* Target);
    void Remove(UCTCombatAIComponent* Agent, uint64 Id);
    int32 Count(FName Group, const AActor* Target=nullptr) const;
    TMap<TWeakObjectPtr<UCTCombatAIComponent>,FVector> Positions;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, meta=(ToolTip="覆盖本遭遇攻击人数上限，已经开始的轮次保留至结束。"))
    void SetLimits(FName Group, int32 Total, int32 Players, int32 Companions);
    TMap<FName,FIntVector> Limits;
};

UCLASS(ClassGroup=Combat, meta=(BlueprintSpawnableComponent))
class COMBATTOOLSET_API UCTCombatAIComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI", meta=(ToolTip="共享角色配置，指定感知、战斗参数和可选决策资产。")) TObjectPtr<UCTCombatAIProfile> Profile;
    UPROPERTY(EditAnywhere, Category="AI", meta=(ToolTip="控制器接管后运行的行为树，保留控制分支在首位。")) TObjectPtr<UBehaviorTree> Tree;
    UPROPERTY(EditAnywhere, Category="AI", meta=(ToolTip="相同标识共享攻击名额和起手间隔。")) FName EncounterId = TEXT("Arena");
    UPROPERTY(EditAnywhere, Category="AI", meta=(ToolTip="同组应指定同一遭遇规则，未指定时使用默认值。")) TObjectPtr<UCTEncounterRules> Rules;
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="AI", meta=(ToolTip="同伴跟随的队长，留空时寻找同队玩家。")) TObjectPtr<APawn> Leader;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="调试时覆盖正常决策，发布版本强制普通模式。")) ECTAIMode DebugMode = ECTAIMode::Normal;
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="指定调试目标，仍校验敌我、视线和距离。")) TObjectPtr<APawn> FixedTarget;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="单步或仅攻击测试所请求的动作。")) ECTAIAction Action = ECTAIAction::Light;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="仅攻击或单步测试时允许自动靠近目标。")) bool bApproach = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="调试动作结束后的等待秒数，不影响普通模式。")) float Interval = 1.5;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="仅弹反模式观察到起手后的等待秒数。")) float ParryDelay = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="AI|Debug", meta=(ToolTip="在角色头顶显示当前状态、阶段和攻击名额。")) bool bShowDebug = false;
    UPROPERTY(EditAnywhere, Category="AI", meta=(ToolTip="与角色名共同决定随机序列，复测时保持两者一致。")) int32 Seed = 1;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI", meta=(ToolTip="最近一次行为树决策的执行状态。")) FString Status;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI", meta=(ToolTip="最近一次攻击或弹反请求的序号。")) int32 RequestId = 0;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI", meta=(ToolTip="最近一次能力请求结束或拒绝的原因。")) FString LastResult;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI", meta=(ToolTip="最近收到的战斗事件标签。")) FGameplayTag LastEvent;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="AI", meta=(ToolTip="旧版半血阶段或策略资产已进入第二阶段及以上。")) bool bPhaseTwo = false;
    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Decision", meta=(ToolTip="最近一次选招的候选权重和淘汰原因。"))
    FString DecisionTrace;
    UFUNCTION(BlueprintPure, Category="Decision", meta=(ToolTip="读取当前决策快照，不消耗随机数。"))
    FCTDecisionContext GetDecisionSnapshot() const;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, meta=(ToolTip="完整切换身份，重新接管并设置阵营及回归点。")) void SetRoleProfile(UCTCombatAIProfile* NewProfile, APawn* NewLeader);
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, meta=(ToolTip="单步模式请求一次动作，仍需通过能力与名额检查。")) void Step();
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, meta=(ToolTip="在主机切换调试模式，发布版本固定普通模式。")) void SetMode(ECTAIMode Mode);
    UFUNCTION(BlueprintPure, meta=(ToolTip="当前选定的感知目标，可能为空。")) AActor* GetTarget() const { return Target.Get(); }
    UFUNCTION(BlueprintPure, meta=(ToolTip="已提交攻击或弹反时锁定的目标，完成后清空。")) AActor* GetAttackTarget() const { return Committed.Get(); }
    bool CanCounter(const AActor* Other) const;
    void Start(AAIController* Controller);
    void Stop();
    bool Evaluate(ECTAIBranch Branch);
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UPROPERTY(Transient) TObjectPtr<UCTCombatDecisionPolicy> Policy;
    int32 PhaseIndex=0, PerfectCount=0, PatternIndex=INDEX_NONE, InputIndex=0;
    double PerfectUntil=0, TacticUntil=0;
    ECTBossTactic Tactic=ECTBossTactic::Default;
    FName LastPattern;
    TMap<FName,double> Cooldowns;
    void UpdateStrategy(double Now);
    bool PickPattern(bool CounterAttack);
    double RecoverySeconds() const;
    TWeakObjectPtr<AAIController> Brain;
    TWeakObjectPtr<UCTAbilitySystemComponent> ASC;
    TWeakObjectPtr<APawn> Target;
    TWeakObjectPtr<AActor> Committed;
    TWeakObjectPtr<AActor> Threat;
    double NextTargetChange=0;
    double LastGuardAttempt=-1;
    uint32 LastComboStep=0;
    FVector Home, LastSeen, Goal;
    double NextScan=0, NextMove=0, Ready=0, InvestigateUntil=0, GuardUntil=0, ReactAt=0, BlockExpiry=0, ThreatUntil=0, NextRoll=0;
    bool bGuard=false, bSawSwing=false, bReact=false, bReturning=false, bStep=false, bRetreat=false;
    int32 Blocks=0, Remaining=0;
    uint64 Lease=0;
    FRandomStream Random;
    ECTAIMode Previous=ECTAIMode::Normal;
    TWeakObjectPtr<UGameplayAbility> ActiveRequest;
    void Activated(UGameplayAbility* Ability);
    void Ended(const FAbilityEndedData& Data);
    void Event(const FGameplayEventData* Payload);
    void Guard(bool Hold);
    void Release();
    void Scan(double Now);
    bool Move(FVector Location, float Radius);
    bool EvaluateBranch(ECTAIBranch Branch);
    bool bCircleRequested=false;
    void Circle();
    bool Execute(ECTAIAction Choice);
    bool Report(const FString& Message);
};

UCLASS()
class COMBATTOOLSET_API ACTCombatAIController : public AAIController
{
    GENERATED_BODY()
protected:
    virtual void OnPossess(APawn* Pawn) override;
    virtual void OnUnPossess() override;
};

UCLASS()
class COMBATTOOLSET_API UCTBTTask_Combat : public UBTTaskNode
{
    GENERATED_BODY()
public:
    UCTBTTask_Combat();
    UPROPERTY(EditAnywhere, Category="AI", meta=(ToolTip="此任务执行的决策分支，控制分支必须先执行。")) ECTAIBranch Branch;
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& Owner, uint8* Memory) override;
    virtual void TickTask(UBehaviorTreeComponent& Owner, uint8* Memory, float Delta) override;
};
