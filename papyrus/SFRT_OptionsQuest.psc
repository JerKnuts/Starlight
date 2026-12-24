ScriptName SFRT_OptionsQuest extends Quest
{Starlight: copies the Gameplay Options choices into globals that the SFSE plugin reads every 30 frames.
0.5.92: Ray Tracing On / Off. 0.5.94: + Ray Tracing Quality (Low / Medium / High / Ultra).
0.6.42: + On / Off per effect. 0.6.67: quality choice removed (Ultra only). 0.6.123: quality choice back.}

GameplayOption Property SFRT_GPO_RayTracing Auto Const Mandatory
{Ray Tracing: 0 off, 1 on}
GlobalVariable Property SFRT_RayTracing Auto Const Mandatory
GameplayOption Property SFRT_GPO_RTQuality Auto Const Mandatory
{Ray Tracing Quality: 1 low, 2 medium, 3 high, 4 ultra, 5 insane}
GlobalVariable Property SFRT_RTQuality Auto Const Mandatory
{0.6.42: one Off / On option per effect: 0 off, 1 on}
GameplayOption Property SFRT_GPO_Reflections Auto Const Mandatory
GlobalVariable Property SFRT_Reflections Auto Const Mandatory
GameplayOption Property SFRT_GPO_BounceLight Auto Const Mandatory
GlobalVariable Property SFRT_BounceLight Auto Const Mandatory
GameplayOption Property SFRT_GPO_LampShadows Auto Const Mandatory
GlobalVariable Property SFRT_LampShadows Auto Const Mandatory
GameplayOption Property SFRT_GPO_SunShadows Auto Const Mandatory
GlobalVariable Property SFRT_SunShadows Auto Const Mandatory
GameplayOption Property SFRT_GPO_GlassReflections Auto Const Mandatory
GlobalVariable Property SFRT_GlassReflections Auto Const Mandatory
GameplayOption Property SFRT_GPO_RayReconstruction Auto Const Mandatory
GlobalVariable Property SFRT_RayReconstruction Auto Const Mandatory
{0.31.0: Water Reflections}
GameplayOption Property SFRT_GPO_WaterReflections Auto Const Mandatory
GlobalVariable Property SFRT_WaterReflections Auto Const Mandatory
{0.62.0: RT Ambient Occlusion}
GameplayOption Property SFRT_GPO_AmbientOcclusion Auto Const Mandatory
GlobalVariable Property SFRT_AmbientOcclusion Auto Const Mandatory
{0.6.58: Reflection Amount. 0.6.63: 0 less, 1 medium, 2 maximum (default)}
GameplayOption Property SFRT_GPO_ReflectionAmount Auto Const Mandatory
GlobalVariable Property SFRT_ReflectionAmount Auto Const Mandatory

Event OnQuestInit()
    Setup()
EndEvent

Event Actor.OnPlayerLoadGame(Actor akSender)
    Setup()
EndEvent

Event OnGameplayOptionChanged(GameplayOption[] aChangedOptions)
    Sync()
    GameplayOption.NotifyGameplayOptionUpdateFinished()
EndEvent

Function Setup()
    RegisterForGameplayOptionChangedEvent()
    RegisterForRemoteEvent(Game.GetPlayer(), "OnPlayerLoadGame")
    Sync()
EndFunction

Function Sync()
    SFRT_RayTracing.SetValue(SFRT_GPO_RayTracing.GetValue())
    SFRT_RTQuality.SetValue(SFRT_GPO_RTQuality.GetValue())
    SFRT_Reflections.SetValue(SFRT_GPO_Reflections.GetValue())
    SFRT_BounceLight.SetValue(SFRT_GPO_BounceLight.GetValue())
    SFRT_LampShadows.SetValue(SFRT_GPO_LampShadows.GetValue())
    SFRT_SunShadows.SetValue(SFRT_GPO_SunShadows.GetValue())
    SFRT_GlassReflections.SetValue(SFRT_GPO_GlassReflections.GetValue())
    SFRT_RayReconstruction.SetValue(SFRT_GPO_RayReconstruction.GetValue())
    SFRT_WaterReflections.SetValue(SFRT_GPO_WaterReflections.GetValue())
    SFRT_AmbientOcclusion.SetValue(SFRT_GPO_AmbientOcclusion.GetValue())
    SFRT_ReflectionAmount.SetValue(SFRT_GPO_ReflectionAmount.GetValue())
EndFunction
